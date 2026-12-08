from PyQt6.QtWidgets import QComboBox, QPushButton
from PyQt6.QtCore import Qt
import asyncio
from ..backgroundWidget import BackgroundWidget
from ...utility.ui.menuHandler import makeMenuLayout, addMenuWidget, finalizeMenuLayout
from ...utility.configHandler import readConfigItem, writeConfigItem
from ...utility.data.textHandler import getText
from ...utility.data.projectNameHandler import getProjectNameLower


def createfpsSelect(navigate, parent=None, background=None) -> BackgroundWidget:
    class fpsSelect(BackgroundWidget):
        def __init__(self, navigate, parent=None, background=None):
            super().__init__(parent)
            self.navigate = navigate
            self.parent_window = parent
            self.background = background
            self.valid_fps = True
            self.framerates = []
            self.current_fps = "60"
            self.display_map = {}
            self.reverse_map = {}
            self.fps_dropdown = None

            # Layout
            outer, inner = makeMenuLayout()
            self.layout_ref = inner
            self.setLayout(outer)

            self.run_task(self._load_framerates(), self._fps_loaded)

        async def _load_framerates(self):
            # Read all valid framerates from config
            try:
                framerates = await readConfigItem("framerates", default=[60])
            except Exception:
                framerates = [60]

            current_fps = await readConfigItem("current_fps", default=60)
            return framerates, current_fps

        def _fps_loaded(self, task):
            try:
                fps, current_fps = task.result()  # <-- unpack the tuple correctly
            except Exception:
                fps = [60]
                current_fps = 60

            # Convert framerates to strings if needed
            self.framerates = []
            for r in fps:
                self.framerates.append(str(r))

            # Save current framerate
            self.current_fps = str(current_fps) if current_fps else self.framerates[0]

            self._reload_texts()

        def _reload_texts(self):
            """Rebuild texts for back button and dropdown."""
            self.run_task(getText("back"), self._build_layout)

        def _build_layout(self, task):
            try:
                back_text = task.result()
            except Exception:
                back_text = "Back"

            # Preserve previous selection if dropdown exists
            if self.fps_dropdown is not None:
                selected_internal = self.reverse_map.get(
                    self.fps_dropdown.currentText(),
                    self.fps_dropdown.currentText()
                )
            else:
                selected_internal = self.current_fps

            # Clear layout
            for i in reversed(range(self.layout_ref.count())):
                item = self.layout_ref.itemAt(i)
                widget = item.widget()
                if widget:
                    widget.setParent(None)

            # Build internal/display maps
            self.display_map = {r: r for r in self.framerates}
            self.reverse_map = {v: k for k, v in self.display_map.items()}

            # Dropdown
            self.fps_dropdown = QComboBox()
            self.fps_dropdown.setProperty("variant", "setting")
            self.fps_dropdown.setEditable(True)
            self.fps_dropdown.lineEdit().setAlignment(Qt.AlignmentFlag.AlignCenter)
            self.fps_dropdown.lineEdit().textEdited.connect(self._validate_fps)

            for r in self.framerates:
                self.fps_dropdown.addItem(self.display_map.get(r, r))

            self.fps_dropdown.setCurrentText(self.display_map.get(selected_internal, selected_internal))

            self.fps_dropdown.currentTextChanged.connect(
                lambda val: asyncio.create_task(self.setFpsAndReload(val))
            )

            addMenuWidget(self.layout_ref, self.fps_dropdown)

            # Back button
            back_btn = QPushButton(back_text)
            self.back_button = back_btn
            back_btn.clicked.connect(
                lambda: self.navigate(
                    __import__(
                        f"{getProjectNameLower()}.gui.settingsMenu",
                        fromlist=["createSettingsMenu"]
                    ).createSettingsMenu,
                    parent=self.parent_window,
                    background=self.background
                )
            )
            addMenuWidget(self.layout_ref, back_btn)

            self.layout_ref.addStretch()
            finalizeMenuLayout(self)

        def _validate_fps(self, text):
            # Only accept whole-number FPS values
            try:
                fps = int(text.strip())
            except ValueError:
                self._set_invalid()
                return
            if fps < 5:
                self._set_invalid()
            else:
                self._set_valid()

        def _set_invalid(self):
            self.valid_fps = False
            line = self.fps_dropdown
            line.setStyleSheet("color: darkred;")

        def _set_valid(self):
            self.valid_fps = True
            line = self.fps_dropdown
            line.setStyleSheet("color: white;")

        async def setFpsAndReload(self, display_value):
            self._validate_fps(display_value)
            if not self.valid_fps:
                print("FPS invalid — not applying")
                return

            # Convert display - internal key
            fps = self.reverse_map.get(display_value, display_value)

            try:
                fps = int(str(fps).strip())
            except ValueError:
                print(f"Invalid fps: {fps}")
                return

            # Stored as a string, matching the "framerates" list in config.json
            await writeConfigItem("current_fps", str(fps))

    return fpsSelect(navigate, parent, background)
