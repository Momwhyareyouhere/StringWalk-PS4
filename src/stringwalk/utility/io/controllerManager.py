"""
Gamepad support via SDL's GameController API (PySDL2).

SDL maps Xbox, PlayStation, Switch Pro and most generic controllers to one
standard layout, so buttons are referred to by position-based names:

    a / b / x / y          face buttons (A = bottom, B = right, X = left, Y = top)
    start / back / guide   menu buttons
    lb / rb                shoulder buttons
    lt / rt                triggers (pressed past half-way)
    ls / rs                stick clicks
    dpad_up / dpad_down / dpad_left / dpad_right
    stick_up / stick_down / stick_left / stick_right   left stick past the dead zone
"""
import ctypes
import warnings

from PyQt6.QtCore import QObject, QTimer, pyqtSignal

try:
    # PySDL2 uses the SDL2 bundled by pysdl2-dll if installed, else the system's SDL2
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")  # pysdl2-dll announces itself with a UserWarning
        import sdl2
    _SDL_IMPORT_ERROR = None
except Exception as err:  # ImportError, or SDL2 library missing on the system
    sdl2 = None
    _SDL_IMPORT_ERROR = err


POLL_INTERVAL_MS = 8

# Stick/trigger thresholds as a fraction of full range; the lower release
# threshold (hysteresis) stops a resting stick from flickering on and off.
PRESS_THRESHOLD = 0.5
RELEASE_THRESHOLD = 0.35
AXIS_MAX = 32767


def _button_names():
    if sdl2 is None:
        return {}
    return {
        sdl2.SDL_CONTROLLER_BUTTON_A: "a",
        sdl2.SDL_CONTROLLER_BUTTON_B: "b",
        sdl2.SDL_CONTROLLER_BUTTON_X: "x",
        sdl2.SDL_CONTROLLER_BUTTON_Y: "y",
        sdl2.SDL_CONTROLLER_BUTTON_BACK: "back",
        sdl2.SDL_CONTROLLER_BUTTON_GUIDE: "guide",
        sdl2.SDL_CONTROLLER_BUTTON_START: "start",
        sdl2.SDL_CONTROLLER_BUTTON_LEFTSTICK: "ls",
        sdl2.SDL_CONTROLLER_BUTTON_RIGHTSTICK: "rs",
        sdl2.SDL_CONTROLLER_BUTTON_LEFTSHOULDER: "lb",
        sdl2.SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: "rb",
        sdl2.SDL_CONTROLLER_BUTTON_DPAD_UP: "dpad_up",
        sdl2.SDL_CONTROLLER_BUTTON_DPAD_DOWN: "dpad_down",
        sdl2.SDL_CONTROLLER_BUTTON_DPAD_LEFT: "dpad_left",
        sdl2.SDL_CONTROLLER_BUTTON_DPAD_RIGHT: "dpad_right",
    }


def _axis_names():
    """SDL axis -> (name when negative, name when positive)."""
    if sdl2 is None:
        return {}
    return {
        sdl2.SDL_CONTROLLER_AXIS_LEFTX: ("stick_left", "stick_right"),
        sdl2.SDL_CONTROLLER_AXIS_LEFTY: ("stick_up", "stick_down"),
        sdl2.SDL_CONTROLLER_AXIS_TRIGGERLEFT: (None, "lt"),
        sdl2.SDL_CONTROLLER_AXIS_TRIGGERRIGHT: (None, "rt"),
    }


def _guid_string(guid) -> str:
    buffer = ctypes.create_string_buffer(33)
    sdl2.SDL_JoystickGetGUIDString(guid, buffer, len(buffer))
    return buffer.value.decode()


class ControllerManager(QObject):
    """Polls connected controllers and reports presses as named buttons."""

    buttonPressed = pyqtSignal(str)
    buttonReleased = pyqtSignal(str)
    connectionChanged = pyqtSignal(str, bool)  # controller name, connected

    def __init__(self, parent=None):
        super().__init__(parent)
        self.held = set()
        self.available = False
        self._controllers = {}  # SDL instance id -> SDL_GameController pointer
        self._buttons = _button_names()
        self._axes = _axis_names()
        self._timer = None  # created in start(), once the QApplication exists

    def start(self) -> bool:
        if sdl2 is None:
            print(f"Controller support unavailable: {_SDL_IMPORT_ERROR}")
            return False

        # No SDL window exists, so let SDL deliver input while it has no focus,
        # and leave Ctrl+C handling to Python.
        sdl2.SDL_SetHint(sdl2.SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, b"1")
        sdl2.SDL_SetHint(sdl2.SDL_HINT_NO_SIGNAL_HANDLERS, b"1")

        if sdl2.SDL_Init(sdl2.SDL_INIT_GAMECONTROLLER) != 0:
            print(f"Controller support unavailable: {sdl2.SDL_GetError().decode(errors='replace')}")
            return False

        self.available = True
        self._timer = QTimer(self)
        self._timer.timeout.connect(self.poll)
        self._timer.start(POLL_INTERVAL_MS)
        return True

    def stop(self):
        if self._timer is not None:
            self._timer.stop()
        if not self.available:
            return
        for controller in self._controllers.values():
            sdl2.SDL_GameControllerClose(controller)
        self._controllers.clear()
        self.held.clear()
        sdl2.SDL_QuitSubSystem(sdl2.SDL_INIT_GAMECONTROLLER)
        self.available = False

    @property
    def connected(self) -> bool:
        return bool(self._controllers)

    def is_held(self, *names) -> bool:
        return any(name in self.held for name in names)

    # ---- event handling -------------------------------------------------

    def poll(self):
        event = sdl2.SDL_Event()
        while sdl2.SDL_PollEvent(event):
            etype = event.type
            if etype == sdl2.SDL_JOYDEVICEADDED:
                self._check_mapping(event.jdevice.which)
            elif etype == sdl2.SDL_CONTROLLERDEVICEADDED:
                self._open(event.cdevice.which)
            elif etype == sdl2.SDL_CONTROLLERDEVICEREMOVED:
                self._close(event.cdevice.which)
            elif etype == sdl2.SDL_CONTROLLERBUTTONDOWN:
                self._set(self._buttons.get(event.cbutton.button), True)
            elif etype == sdl2.SDL_CONTROLLERBUTTONUP:
                self._set(self._buttons.get(event.cbutton.button), False)
            elif etype == sdl2.SDL_CONTROLLERAXISMOTION:
                self._on_axis(event.caxis.axis, event.caxis.value)

    @staticmethod
    def _check_mapping(device_index):
        """Joysticks without a gamepad mapping never become controllers: say so instead of staying silent."""
        if sdl2.SDL_IsGameController(device_index):
            return
        raw = sdl2.SDL_JoystickNameForIndex(device_index)
        name = raw.decode(errors="replace") if raw else "Unknown joystick"
        guid = sdl2.SDL_JoystickGetDeviceGUID(device_index)
        print(f"Controller '{name}' detected, but SDL has no button mapping for it, so it can't be used. "
              f"(GUID {_guid_string(guid)})")

    def _open(self, device_index):
        controller = sdl2.SDL_GameControllerOpen(device_index)
        if not controller:
            return
        joystick = sdl2.SDL_GameControllerGetJoystick(controller)
        instance_id = sdl2.SDL_JoystickInstanceID(joystick)
        if instance_id in self._controllers:
            sdl2.SDL_GameControllerClose(controller)  # already open
            return
        self._controllers[instance_id] = controller
        name = self._name(controller)
        print(f"Controller connected: {name}")
        self.connectionChanged.emit(name, True)

    def _close(self, instance_id):
        controller = self._controllers.pop(instance_id, None)
        if controller is None:
            return
        name = self._name(controller)
        sdl2.SDL_GameControllerClose(controller)
        print(f"Controller disconnected: {name}")
        # Release everything so the player doesn't keep running
        for button in list(self.held):
            self._set(button, False)
        self.connectionChanged.emit(name, False)

    @staticmethod
    def _name(controller) -> str:
        raw = sdl2.SDL_GameControllerName(controller)
        return raw.decode(errors="replace") if raw else "Controller"

    def _on_axis(self, axis, value):
        names = self._axes.get(axis)
        if names is None:
            return
        negative, positive = names
        amount = value / AXIS_MAX
        for name, magnitude in ((negative, -amount), (positive, amount)):
            if name is None:
                continue
            if name in self.held:
                if magnitude < RELEASE_THRESHOLD:
                    self._set(name, False)
            elif magnitude > PRESS_THRESHOLD:
                self._set(name, True)

    def _set(self, name, pressed):
        if name is None:
            return
        if pressed and name not in self.held:
            self.held.add(name)
            self.buttonPressed.emit(name)
        elif not pressed and name in self.held:
            self.held.discard(name)
            self.buttonReleased.emit(name)


controller_manager = ControllerManager()
