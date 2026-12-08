"""Drive the menus with a controller: move focus between widgets, press, go back."""
from PyQt6.QtCore import Qt, QEvent
from PyQt6.QtGui import QKeyEvent
from PyQt6.QtWidgets import QApplication, QComboBox, QPushButton, QWidget

UP = {"dpad_up", "stick_up"}
DOWN = {"dpad_down", "stick_down"}
CONFIRM = {"a"}
BACK = {"b", "start"}


def _send_key(widget: QWidget, key: Qt.Key):
    for event_type in (QEvent.Type.KeyPress, QEvent.Type.KeyRelease):
        QApplication.sendEvent(widget, QKeyEvent(event_type, key, Qt.KeyboardModifier.NoModifier))


def _focusables(menu: QWidget) -> list[QWidget]:
    """Visible, enabled buttons and dropdowns of the menu, top to bottom."""
    widgets = [
        w for w in menu.findChildren(QWidget)
        if isinstance(w, (QPushButton, QComboBox)) and w.isVisible() and w.isEnabled()
    ]
    widgets.sort(key=lambda w: (w.mapTo(menu, w.rect().topLeft()).y(), w.mapTo(menu, w.rect().topLeft()).x()))
    return widgets


def autofocus(menu: QWidget):
    """Pre-select the first item of a freshly built menu when a controller is in use."""
    from ..io.controllerManager import controller_manager
    if not controller_manager.connected or menu is None or not menu.isVisible():
        return
    widgets = _focusables(menu)
    if widgets and menu.focusWidget() not in widgets:
        widgets[0].setFocus(Qt.FocusReason.TabFocusReason)


def _handle_popup(popup: QWidget, name: str) -> bool:
    """An open dropdown list: translate the button into the matching key."""
    key = (Qt.Key.Key_Up if name in UP else Qt.Key.Key_Down if name in DOWN
           else Qt.Key.Key_Return if name in CONFIRM else Qt.Key.Key_Escape if name in BACK else None)
    if key is None:
        return False
    _send_key(popup.focusWidget() or popup, key)
    return True


def _move_focus(widgets: list[QWidget], index: int, step: int) -> bool:
    if not widgets:
        return False
    target = widgets[0] if index == -1 else widgets[(index + step) % len(widgets)]
    target.setFocus(Qt.FocusReason.TabFocusReason)
    return True


def _activate(widgets: list[QWidget], index: int) -> bool:
    if index == -1:
        # Nothing selected yet: select the first item instead
        return _move_focus(widgets, index, 0)
    widget = widgets[index]
    if isinstance(widget, QPushButton):
        widget.click()
    elif isinstance(widget, QComboBox):
        widget.showPopup()
    return True


def handle_menu_button(menu: QWidget, name: str) -> bool:
    """Handle a controller button in a menu. Returns True if it was used."""
    # An open dropdown list takes the input first
    popup = QApplication.activePopupWidget()
    if popup is not None:
        return _handle_popup(popup, name)

    if menu is None:
        return False

    widgets = _focusables(menu)
    # The menu's own focus child: unlike QApplication.focusWidget() this is still
    # known when the window isn't active (SDL delivers controller input regardless)
    focused = menu.focusWidget()
    index = widgets.index(focused) if focused in widgets else -1

    used = False
    if name in UP:
        used = _move_focus(widgets, index, -1)
    elif name in DOWN:
        used = _move_focus(widgets, index, 1)
    elif name in CONFIRM:
        used = _activate(widgets, index)
    elif name in BACK:
        # Menus treat Escape as "back" (and the pause menu as "resume")
        _send_key(menu, Qt.Key.Key_Escape)
        used = True
    return used
