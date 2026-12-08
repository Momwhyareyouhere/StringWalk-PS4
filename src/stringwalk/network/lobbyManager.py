"""
LAN lobby for 2-4 players over TCP.

The host listens on LOBBY_PORT and relays between up to three guests (star
topology). Every player has an id: the host is "p1", guests get "p2".."p4".
Messages are newline-separated JSON objects:

    guest -> host   {"type": "hello", "name": "Alex"}             first message after connecting
    host -> guest   {"type": "welcome", "id": "p2"}               your player id
    host -> all     {"type": "roster", "players": [{"id", "name"}, ...]}   whenever players change
    any             {"type": "pos", "id": .., "x": .., "y": ..}   position (~60/s, relayed by the host)
    host -> all     {"type": "start", "seed": 1234}              start the game, same world for everyone
    any             {"type": "leave", "id": ..}                   player left the running game
    host -> guest   {"type": "full"}                             lobby already has MAX_PLAYERS
"""
import asyncio
import contextlib
import json
import random
import socket


LOBBY_PORT = 50555
CONNECT_TIMEOUT = 5  # seconds
MAX_PLAYERS = 4
MAX_NAME_LENGTH = 16

HOST_ID = "p1"
GUEST_IDS = ("p2", "p3", "p4")


def clean_name(name, fallback="Player") -> str:
    """Printable, trimmed, at most MAX_NAME_LENGTH characters."""
    text = "".join(ch for ch in str(name or "") if ch.isprintable()).strip()
    return text[:MAX_NAME_LENGTH] or fallback


class LobbyManager:  # pylint: disable=too-many-instance-attributes
    def __init__(self):
        self.server = None
        self.server_task = None
        self.reader_task = None
        self.client_writer = None
        self.client_reader = None
        self.peers = {}  # host only: guest id -> StreamWriter
        self.is_host = False
        self.local_id = None
        self.username = "Player"
        self.roster = []  # [{"id": "p1", "name": "..."}], host first
        # Status is a translation key plus values for its {placeholders}; the lobby menu translates it
        self.status = "status_no_lobby"
        self.status_args = {}
        self.host_address = ""
        self.listeners = set()
        self.closing = False

        self.game_widget = None
        # Called with the shared world seed when a multiplayer game starts (set by the main window)
        self.on_start = None

    # ---- state ----------------------------------------------------------

    def register_listener(self, callback):
        self.listeners.add(callback)

    def unregister_listener(self, callback):
        self.listeners.discard(callback)

    @property
    def in_lobby(self) -> bool:
        return self.server is not None or self.client_writer is not None

    @property
    def player_count(self) -> int:
        return len(self.roster)

    @property
    def peer_connected(self) -> bool:
        return self.in_lobby and self.player_count >= 2

    def name_for(self, player_id) -> str:
        for player in self.roster:
            if player["id"] == player_id:
                return player["name"]
        return "Player"

    def snapshot(self):
        return {
            "is_host": self.is_host,
            "local_id": self.local_id,
            "players": [dict(p) for p in self.roster],
            "max_players": MAX_PLAYERS,
            "status": self.status,
            "status_args": dict(self.status_args),
            "host_address": self.host_address,
            "has_lobby": self.in_lobby,
            "peer_connected": self.peer_connected,
        }

    def _set_status(self, key, **args):
        self.status = key
        self.status_args = args

    def _notify(self):
        state = self.snapshot()
        for callback in list(self.listeners):
            callback(state)

    @staticmethod
    def _get_local_ip():
        try:
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
                probe.connect(("8.8.8.8", 80))
                return probe.getsockname()[0]
        except OSError:
            return "127.0.0.1"

    def _normalize_join_host(self, host: str):
        if host in {"localhost", "127.0.0.1", self._get_local_ip()}:
            return "127.0.0.1"
        return host

    # ---- lobby lifecycle ------------------------------------------------

    async def host_lobby(self, port=LOBBY_PORT, name=None):
        await self.close_lobby()

        self.closing = False
        self.server = await asyncio.start_server(self._handle_client, "0.0.0.0", port)
        self.server_task = asyncio.create_task(self.server.serve_forever())
        self.is_host = True
        self.local_id = HOST_ID
        self.username = clean_name(name or self.username)
        self.roster = [{"id": HOST_ID, "name": self.username}]
        self.host_address = self._get_local_ip()
        self._set_status("status_lobby_open", address=f"{self.host_address}:{port}")
        self._notify()

    async def join_lobby(self, host, port=LOBBY_PORT, name=None):
        await self.close_lobby()

        self.closing = False
        connect_host = self._normalize_join_host(host)
        # Not asyncio.wait_for: its timeout context fails under qasync + nest_asyncio
        connect = asyncio.ensure_future(asyncio.open_connection(connect_host, port))
        done, _ = await asyncio.wait({connect}, timeout=CONNECT_TIMEOUT)
        if not done:
            connect.cancel()
            raise asyncio.TimeoutError(f"no answer from {host}:{port}")
        self.client_reader, self.client_writer = connect.result()

        self.is_host = False
        self.local_id = None  # assigned by the host's "welcome"
        self.username = clean_name(name or self.username)
        self.host_address = host
        self.roster = []
        self._set_status("status_connected")
        await self._send_to(self.client_writer, {"type": "hello", "name": self.username})
        self.reader_task = asyncio.create_task(self._watch_host())
        self._notify()

    async def close_lobby(self):
        self.closing = True

        for task in (self.reader_task, self.server_task):
            if task is not None:
                task.cancel()
                with contextlib.suppress(asyncio.CancelledError):
                    await task
        self.reader_task = None
        self.server_task = None

        for writer in [self.client_writer, *self.peers.values()]:
            if writer is not None:
                writer.close()
                with contextlib.suppress(Exception):
                    await writer.wait_closed()
        self.client_writer = None
        self.client_reader = None
        self.peers = {}

        if self.server is not None:
            self.server.close()
            with contextlib.suppress(Exception):
                await self.server.wait_closed()
            self.server = None

        self._set_roster([])
        self.is_host = False
        self.local_id = None
        self.host_address = ""
        self._set_status("status_no_lobby")
        self._notify()
        self.closing = False

    async def start_game(self) -> bool:
        """Host only: start the game for everyone with the same world seed."""
        if not self.is_host or not self.peer_connected:
            return False
        seed = random.randrange(2 ** 31)
        await self._broadcast({"type": "start", "seed": seed})
        self._start_local(seed)
        return True

    def _start_local(self, seed):
        self._set_status("status_game_running")
        self._notify()
        if callable(self.on_start):
            self.on_start(seed)

    def _set_roster(self, players):
        """Replace the player list; drop characters of players who are gone."""
        self.roster = players
        if self.game_widget is not None:
            present = {p["id"] for p in players}
            for player_id in list(self.game_widget.remote_players):
                if player_id not in present:
                    self.game_widget.remove_remote_player(player_id)

    # ---- host side ------------------------------------------------------

    async def _handle_client(self, reader, writer):
        free = [gid for gid in GUEST_IDS if gid not in self.peers]
        if not free:
            await self._send_to(writer, {"type": "full"})
            writer.close()
            return

        guest_id = free[0]
        self.peers[guest_id] = writer
        try:
            await self._read_messages(reader, guest_id)
        finally:
            if self.peers.get(guest_id) is writer:
                del self.peers[guest_id]
                if not self.closing:
                    name = self.name_for(guest_id)
                    self._set_roster([p for p in self.roster if p["id"] != guest_id])
                    self._set_status("status_player_left", name=name)
                    await self._broadcast_roster()
                    self._notify()

    async def _on_hello(self, guest_id, msg):
        name = clean_name(msg.get("name"), f"Player {guest_id[1:]}")
        self._set_roster(
            [p for p in self.roster if p["id"] != guest_id] + [{"id": guest_id, "name": name}]
        )
        self.roster.sort(key=lambda p: p["id"])
        await self._send_to(self.peers.get(guest_id), {"type": "welcome", "id": guest_id})
        await self._broadcast_roster()
        self._set_status("status_player_joined", name=name, count=self.player_count, max=MAX_PLAYERS)
        self._notify()

    async def _broadcast_roster(self):
        await self._broadcast({"type": "roster", "players": self.roster})

    async def _broadcast(self, data, exclude=None):
        for guest_id, writer in list(self.peers.items()):
            if guest_id != exclude:
                await self._send_to(writer, data)

    # ---- guest side -----------------------------------------------------

    async def _watch_host(self):
        await self._read_messages(self.client_reader, None)

        # Host closed the lobby (or the connection dropped)
        if not self.closing:
            writer, self.client_writer, self.client_reader = self.client_writer, None, None
            if writer is not None:
                writer.close()
            self._set_roster([])
            self.local_id = None
            if self.status != "status_lobby_full":
                self._set_status("status_host_closed")
            self._notify()

    # ---- messages -------------------------------------------------------

    async def _read_messages(self, reader, sender_id):
        """sender_id: the guest id when the host reads a guest; None when a guest reads the host."""
        try:
            while True:
                line = await reader.readline()
                if not line:
                    break
                try:
                    msg = json.loads(line.decode())
                except ValueError as e:
                    print("Bad message:", e)
                    continue
                if isinstance(msg, dict):
                    if sender_id is None:
                        self._on_host_message(msg)
                    else:
                        await self._on_guest_message(sender_id, msg)
        except (ConnectionError, asyncio.IncompleteReadError) as e:
            print("Lobby connection error:", e)

    async def _on_guest_message(self, guest_id, msg):
        kind = msg.get("type")
        if kind == "hello":
            await self._on_hello(guest_id, msg)
        elif kind in ("pos", "leave"):
            msg["id"] = guest_id  # never trust the sender's own id
            self._apply_player_message(msg)
            await self._broadcast(msg, exclude=guest_id)

    def _on_host_message(self, msg):
        kind = msg.get("type")
        if kind == "welcome":
            self.local_id = msg.get("id")
            self._notify()
        elif kind == "roster":
            players = [
                {"id": str(p.get("id")), "name": clean_name(p.get("name"))}
                for p in msg.get("players", []) if isinstance(p, dict)
            ]
            self._set_roster(players)
            self._notify()
        elif kind == "start":
            self._start_local(int(msg.get("seed", 0)))
        elif kind == "full":
            self._set_status("status_lobby_full")
        elif kind in ("pos", "leave"):
            self._apply_player_message(msg)

    def _apply_player_message(self, msg):
        player_id = msg.get("id")
        if not player_id or player_id == self.local_id or self.game_widget is None:
            return
        if msg.get("type") == "leave":
            self.game_widget.remove_remote_player(player_id)
            return
        try:
            x, y = float(msg["x"]), float(msg["y"])
        except (KeyError, TypeError, ValueError):
            return
        self.game_widget.set_remote_player(player_id, x, y)

    # ---- sending --------------------------------------------------------

    @staticmethod
    async def _send_to(writer, data):
        if writer is None or writer.is_closing():
            return
        try:
            writer.write((json.dumps(data) + "\n").encode())
            await writer.drain()
        except (ConnectionResetError, BrokenPipeError):
            print("Lobby connection lost")

    async def send(self, data):
        """Send this player's own message (position / leave) to everyone else."""
        if not self.in_lobby:
            return
        data = dict(data, id=self.local_id)
        if self.is_host:
            await self._broadcast(data)
        else:
            await self._send_to(self.client_writer, data)


lobby_manager = LobbyManager()
