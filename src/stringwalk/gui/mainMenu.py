from PyQt6.QtWidgets import QApplication, QWidget, QPushButton, QSizePolicy
from PyQt6.QtGui import QPainter, QColor
from PyQt6.QtCore import Qt, QTimer
from ..utility.ui.asyncWidget import AsyncWidget
from ..utility.ui.menuHandler import makeMenuLayout, addMenuWidget, finalizeMenuLayout, clear_layout
from ..utility.data.textHandler import getText
from ..utility.audio.soundHandler import playSound, toggleSound
from ..utility.audio.audioManager import audio
from ..utility.graphics.screenHandler import blur_pixmap
from ..utility.data.projectNameHandler import getProjectNameLower
from ..utility.ui.buttonHandler import reloadButton
from .gameWidget import GameWidget
from .lobbyMenu import createLobbyMenu
from ..network.lobbyManager import lobby_manager


LOBBY_MUSIC = ("music", "lobby.mp3")


def createMainMenu(navigate, parent=None, background=None) -> QWidget:
    class MainMenu(AsyncWidget):
        def __init__(self, navigate, parent=None):
            super().__init__(parent)

            self.navigate = navigate
            self.parent_window = parent
            self.background = background

            self.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Expanding)
            self.setFocusPolicy(Qt.FocusPolicy.StrongFocus)

            # Main layout
            outer, inner = makeMenuLayout()
            self.layout_ref = inner

            self.parent_container = getattr(self.parent_window, "central_container", self.parent_window)

            self.pause_background = None

            self.sound_btn = None

            playSound(*LOBBY_MUSIC)

            self._reload_texts()

            self.setLayout(outer)

        def _is_paused(self):
            return bool(getattr(self.parent_window, "pause_background", None))

        def _menu_items(self):
            """(translation key, action) for each button, in display order."""
            if self._is_paused():
                items = [
                    ("resume", self.resume_game),
                    ("quit_to_menu", self.quit_to_menu),
                ]
            else:
                items = [
                    ("start", self.start_game),
                    ("start_multiplayer", self.start_game_multiplayer),
                ]

            return items + [
                ("settings", self.open_settings),
                ("exit", QApplication.quit),
                ("sound", self.toggle_mute),
            ]

        def _reload_texts(self):
            items = self._menu_items()
            keys = [key for key, _ in items]

            self.run_task(getText(keys), lambda task: self.__texts_loaded(task, items))

        def __texts_loaded(self, task, items):
            try:
                texts = dict(zip((key for key, _ in items), task.result()))
            except Exception as e:
                print("Text loading failed:", e)
                return

            # CLEAR UI (widgets and leftover stretches)
            clear_layout(self.layout_ref)

            # BUILD UI
            for key, action in items:
                btn = QPushButton(texts.get(key, key))
                btn.clicked.connect(action)
                addMenuWidget(self.layout_ref, btn)

                if key == "sound":
                    # Icon-only button: keep the label as a tooltip instead of drawing it over the icon
                    btn.setText("")
                    btn.setToolTip(texts.get(key, key))
                    self.sound_btn = btn
                    btn.setProperty("variant", "sound" if not audio.music_muted else "mute")
                    reloadButton(btn)

            self.layout_ref.addStretch()
            finalizeMenuLayout(self)

        def open_settings(self, _=None):
            self.navigate(
                __import__(
                    f"{getProjectNameLower()}.gui.settingsMenu",
                    fromlist=["createSettingsMenu"]
                ).createSettingsMenu,
                parent=self.parent_window,
                background=getattr(self.parent_window, "pause_background", None) or self.background
            )

        def toggle_mute(self, _=None):
            toggleSound(*LOBBY_MUSIC)
            if self.sound_btn:
                self.sound_btn.setProperty(
                    "variant",
                    "sound" if not audio.music_muted else "mute"
                )
                reloadButton(self.sound_btn)

        def start_game(self):
            self._start_game(
                GameWidget(
                    parent=self.parent_container,
                    on_exit=self.return_to_menu
                )
            )

        def start_multiplayer_game(self, seed):
            """Start a lobby game; both players use the same seed so their worlds match."""
            self._start_game(
                GameWidget(
                    parent=self.parent_container,
                    on_exit=self.return_to_menu,
                    seed=seed
                )
            )

        def start_game_multiplayer(self):
            self.navigate(
                createLobbyMenu,
                parent=self.parent_window,
                background=getattr(self.parent_window, "pause_background", None) or self.background
            )

        def _start_game(self, widget_obj):
            if not self.parent_window:
                print("Error: parent_window is None! Cannot start game.")
                return

            # A previous (paused) game would keep running its timer and network loop
            previous = getattr(self.parent_window, "game_widget", None)
            if isinstance(previous, GameWidget) and previous is not widget_obj:
                previous.shutdown()
            self.parent_window.pause_background = None

            # Stop background video
            if hasattr(self.parent_window, "video_manager"):
                try:
                    self.parent_window.video_manager.stop_video()
                except AttributeError:
                    print("Warning: video_manager.stop_video failed.")

            # Hide menu container
            if hasattr(self.parent_window, "menu_container"):
                self.parent_window.menu_container.hide()

            # Launch the game
            parent_container = getattr(self.parent_window, "central_container", self.parent_window)

            self.parent_window.mode = "game" if isinstance(widget_obj, GameWidget) else "lobby"

            self.parent_window.game_widget = widget_obj
            widget_obj.mode = "game" if isinstance(widget_obj, GameWidget) else "lobby"

            self.parent_window.game_widget.setGeometry(parent_container.rect())
            self.parent_window.game_widget.show()
            self.parent_window.game_widget.raise_()
            self.parent_window.game_widget.setFocus()

        def resume_game(self):
            game = getattr(self.parent_window, "game_widget", None)

            if not game:
                return

            self.parent_window.menu_container.hide()  # Hide menu when resuming

            game.show()
            game.raise_()

            parent_container = getattr(self.parent_window, "central_container", self.parent_window)
            game.setGeometry(parent_container.rect())

            if getattr(game, "mode", None) == "lobby":
                self.parent_window.pause_background = None  # Clear pause background when resuming lobby

            game.resume_game()

            QTimer.singleShot(0, game.setFocus)

        def quit_to_menu(self, _=None):
            """End the current game and go back to the regular main menu."""
            game = getattr(self.parent_window, "game_widget", None)
            if game is not None:
                game.shutdown()
                self.parent_window.game_widget = None

            self.parent_window.pause_background = None

            # Bring back the menu background video and music
            video_manager = getattr(self.parent_window, "video_manager", None)
            if video_manager is not None:
                video_manager.play_video("lobby.mp4")
            playSound(*LOBBY_MUSIC)

            self.update()
            self._reload_texts()
            QTimer.singleShot(0, self._force_focus)

            # Still connected to a lobby: go back there so another round can be started
            if lobby_manager.in_lobby:
                self.start_game_multiplayer()

        def return_to_menu(self, pixmap=None):
            # Show menu container again when exiting game, with this menu on top
            if self.parent_window:
                self.parent_window.menu_container.show()
                menu_layout = getattr(self.parent_window, "menu_layout", None)
                if menu_layout is not None:
                    menu_layout.setCurrentWidget(self)

            if pixmap:
                self.parent_window.pause_background = blur_pixmap(pixmap)
            else:
                self.parent_window.pause_background = None

            playSound(*LOBBY_MUSIC)  # resume_game stops it again

            self.update()
            self._reload_texts()

            QTimer.singleShot(0, self._force_focus)

        def _has_focus_inside(self):
            focused = self.focusWidget()
            return focused is not None and focused is not self

        def _force_focus(self):
            self.raise_()
            self.activateWindow()
            if not self._has_focus_inside():  # keep a controller-selected button
                self.setFocus()

        def keyPressEvent(self, event):
            if event.key() == Qt.Key.Key_Escape:
                self.resume_game()
                event.accept()
                return

            super().keyPressEvent(event)

        def showEvent(self, event):
            super().showEvent(event)
            if not self._has_focus_inside():
                self.setFocus()

        def paintEvent(self, _event):
            if not getattr(self.parent_window, "pause_background", None):
                return

            painter = QPainter(self)

            bg = getattr(self.parent_window, "pause_background", None)

            if bg:
                painter.drawPixmap(self.rect(), bg)
            else:
                painter.fillRect(self.rect(), QColor("#1e1e1e"))

            painter.end()

    return MainMenu(navigate, parent=parent)
