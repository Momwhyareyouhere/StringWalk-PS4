import asyncio
import html

from PyQt6.QtCore import Qt
from PyQt6.QtWidgets import QHBoxLayout, QLabel, QLineEdit, QPushButton, QWidget

from ..network.lobbyManager import LOBBY_PORT, MAX_NAME_LENGTH, clean_name, lobby_manager
from ..utility.configHandler import readConfigItem, writeConfigItem
from ..utility.data.projectNameHandler import getProjectNameLower
from ..utility.data.textHandler import getText
from ..utility.ui.buttonHandler import reloadButton
from ..utility.ui.menuHandler import (
    DEFAULT_BUTTON_WIDTH, DEFAULT_LAYOUT_SPACING, addMenuWidget, clear_layout, finalizeMenuLayout, makeMenuLayout
)
from .backgroundWidget import BackgroundWidget

TEXT_KEYS = [
    "create_lobby",
    "join_lobby",
    "back",
    "lobby_title",
    "lobby_ip",
    "player_two_waiting",
    "start",
    "username",
    "default_player_name",
    "lobby_players",
    "lobby_tag_host",
    "lobby_tag_you",
    "lobby_hint",
    # lobby status / error messages (see LobbyManager._set_status)
    "status_no_lobby",
    "status_lobby_open",
    "status_connected",
    "status_game_running",
    "status_player_left",
    "status_player_joined",
    "status_host_closed",
    "status_lobby_full",
    "status_connecting",
    "error_create_failed",
    "error_enter_ip",
    "error_join_refused",
    "error_join_timeout",
    "error_join_failed",
]

# Two buttons side by side
PANEL_WIDTH = DEFAULT_BUTTON_WIDTH * 2 + DEFAULT_LAYOUT_SPACING


def _styled(widget, variant, height=None, width=PANEL_WIDTH):
    widget.setProperty("variant", variant)
    widget.setFixedWidth(width)
    if height is not None:
        widget.setFixedHeight(height)
    return widget


def createLobbyMenu(navigate, parent=None, background=None) -> QWidget:
    class LobbyMenu(BackgroundWidget):
        def __init__(self, navigate, parent=None, background=None):
            super().__init__(parent)
            self.navigate = navigate
            self.parent_window = parent
            self.background = background

            self.texts = {}

            # Built once the translated texts have loaded (see _build_layout)
            self.ip_input = None
            self.name_input = None
            self.create_button = None
            self.join_button = None
            self.info_label = None
            self.start_button = None
            # Local message shown instead of the lobby status: (translation key, {placeholder values})
            self.error_text = None

            outer, inner = makeMenuLayout()
            self.layout_ref = inner
            self.setLayout(outer)

            lobby_manager.register_listener(self._on_lobby_update)
            self._reload_texts()
            self.run_task(readConfigItem("username", default=""), self._username_loaded)

        def _t(self, key, **args):
            """Translated text with its {placeholders} filled in."""
            template = self.texts.get(key, key)
            try:
                return template.format(**args)
            except (KeyError, IndexError, ValueError):
                return template

        def _entered_name(self):
            # Empty field: use the translated default ("Player", "Spieler", ...)
            return clean_name(self.name_input.text(), self._t("default_player_name"))

        def _username_loaded(self, task):
            saved = task.result() if not task.cancelled() and task.exception() is None else ""
            if saved:
                lobby_manager.username = clean_name(saved)
                if self.name_input is not None and not self.name_input.text():
                    self.name_input.setText(lobby_manager.username)

        def _save_username(self):
            name = self._entered_name()
            lobby_manager.username = name
            if self.name_input.text().strip():
                self.name_input.setText(name)
                self.run_task(writeConfigItem("username", name), lambda _task: None)

        def _reload_texts(self):
            self.run_task(getText(TEXT_KEYS), self._build_layout)

        def _row(self, *buttons):
            row = QHBoxLayout()
            row.setSpacing(DEFAULT_LAYOUT_SPACING)
            row.setContentsMargins(0, 0, 0, 0)
            for button in buttons:
                addMenuWidget(row, button)
            row.addStretch()
            self.layout_ref.addLayout(row)

        def _build_layout(self, task):
            self.texts = dict(zip(TEXT_KEYS, task.result()))
            typed_ip = self.ip_input.text() if self.ip_input is not None else ""

            clear_layout(self.layout_ref)

            title = _styled(QLabel(self.texts["lobby_title"]), "lobbyTitle", 48)
            title.setAlignment(Qt.AlignmentFlag.AlignCenter)
            self.layout_ref.addWidget(title)

            # Name and host IP side by side
            typed_name = self.name_input.text() if self.name_input is not None else ""
            self.name_input = _styled(QLineEdit(typed_name or (lobby_manager.username if lobby_manager.username != "Player" else "")),
                                      "lobby", 48, DEFAULT_BUTTON_WIDTH)
            self.name_input.setPlaceholderText(self.texts["username"])
            self.name_input.setToolTip(self.texts["username"])
            self.name_input.setMaxLength(MAX_NAME_LENGTH)
            self.name_input.setAlignment(Qt.AlignmentFlag.AlignCenter)
            self.name_input.editingFinished.connect(self._save_username)

            self.ip_input = _styled(QLineEdit(typed_ip), "lobby", 48, DEFAULT_BUTTON_WIDTH)
            self.ip_input.setPlaceholderText(f"{self.texts['lobby_ip']} 192.168.1.10")
            self.ip_input.setToolTip(self.texts["lobby_ip"])
            self.ip_input.setAlignment(Qt.AlignmentFlag.AlignCenter)
            self.ip_input.returnPressed.connect(lambda: asyncio.ensure_future(self.join_lobby()))

            fields = QHBoxLayout()
            fields.setSpacing(DEFAULT_LAYOUT_SPACING)
            fields.setContentsMargins(0, 0, 0, 0)
            fields.addWidget(self.name_input)
            fields.addWidget(self.ip_input)
            fields.addStretch()
            self.layout_ref.addLayout(fields)

            self.create_button = QPushButton(self.texts["create_lobby"])
            self.create_button.clicked.connect(lambda: asyncio.ensure_future(self.create_lobby()))
            self.join_button = QPushButton(self.texts["join_lobby"])
            self.join_button.clicked.connect(lambda: asyncio.ensure_future(self.join_lobby()))
            self._row(self.create_button, self.join_button)

            self.info_label = _styled(QLabel(), "lobbyInfo")
            self.info_label.setWordWrap(True)
            self.info_label.setTextFormat(Qt.TextFormat.RichText)
            self.info_label.setMinimumHeight(96)
            self.layout_ref.addWidget(self.info_label)

            self.start_button = QPushButton(self.texts["start"])
            self.start_button.clicked.connect(lambda: asyncio.ensure_future(lobby_manager.start_game()))
            back_button = QPushButton(self.texts["back"])
            back_button.clicked.connect(lambda: asyncio.ensure_future(self.go_back()))
            self.back_button = back_button
            self._row(self.start_button, back_button)

            self.layout_ref.addStretch()
            finalizeMenuLayout(self)
            self._apply_state(lobby_manager.snapshot())

        async def create_lobby(self):
            self.error_text = None
            try:
                self._save_username()
                await lobby_manager.host_lobby(name=lobby_manager.username)
            except OSError as err:
                self.error_text = ("error_create_failed", {"reason": err.strerror or str(err)})
                self._apply_state(lobby_manager.snapshot())

        async def join_lobby(self):
            if lobby_manager.in_lobby:
                return
            host = self.ip_input.text().strip()
            self.error_text = None
            if not host:
                self.error_text = ("error_enter_ip", {"port": LOBBY_PORT})
                self._apply_state(lobby_manager.snapshot())
                return

            self.error_text = ("status_connecting", {"host": host})
            self._apply_state(lobby_manager.snapshot())
            try:
                self._save_username()
                await lobby_manager.join_lobby(host, name=lobby_manager.username)
                self.error_text = None
            except ConnectionRefusedError:
                self.error_text = ("error_join_refused", {"host": host})
            except asyncio.TimeoutError:
                self.error_text = ("error_join_timeout", {"host": host})
            except OSError as err:
                self.error_text = ("error_join_failed", {"host": host, "reason": err.strerror or str(err)})
            self._apply_state(lobby_manager.snapshot())

        async def go_back(self):
            await lobby_manager.close_lobby()
            self.error_text = None

            if hasattr(self.parent_window, "menu_container"):
                self.parent_window.menu_container.show()

            self.navigate(
                __import__(
                    f"{getProjectNameLower()}.gui.mainMenu",
                    fromlist=["createMainMenu"]
                ).createMainMenu,
                parent=self.parent_window,
                background=self.background
            )

        def _on_lobby_update(self, state):
            self._apply_state(state)

        def _apply_state(self, state):
            if self.info_label is None:
                return

            in_lobby = state["has_lobby"]
            is_host = state["is_host"]

            # Info panel: status line, then the players
            status_key, status_args = self.error_text or (state["status"], state["status_args"])
            lines = [f"<b>{html.escape(self._t(status_key, **status_args))}</b>"]
            players = state["players"]
            if in_lobby and players:
                lines.append(html.escape(self._t("lobby_players", count=len(players), max=state["max_players"])))
                for player in players:
                    tags = []
                    if player["id"] == "p1":
                        tags.append(self._t("lobby_tag_host"))
                    if player["id"] == state["local_id"]:
                        tags.append(self._t("lobby_tag_you"))
                    suffix = f" ({', '.join(tags)})" if tags else ""
                    lines.append(f"&nbsp;&nbsp;• {html.escape(player['name'] + suffix)}")
            if in_lobby and is_host and not state["peer_connected"]:
                lines.append(f"<i>{html.escape(self._t('player_two_waiting'))}</i>")
            if not in_lobby and not self.error_text:
                lines.append(html.escape(self._t("lobby_hint")))
            self.info_label.setText("<br>".join(lines))

            if is_host and state["host_address"]:
                self.ip_input.setText(state["host_address"])
            self.ip_input.setReadOnly(in_lobby)
            self.name_input.setReadOnly(in_lobby)  # names are sent when joining
            reloadButton(self.ip_input)
            reloadButton(self.name_input)

            self.create_button.setEnabled(not in_lobby)
            self.join_button.setEnabled(not in_lobby)
            # Only the host starts, once someone has joined
            self.start_button.setEnabled(is_host and state["peer_connected"])

        def closeEvent(self, event):
            lobby_manager.unregister_listener(self._on_lobby_update)
            super().closeEvent(event)

    return LobbyMenu(navigate, parent=parent, background=background)
