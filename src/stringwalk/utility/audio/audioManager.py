from importlib import resources
from PyQt6.QtCore import QCoreApplication, QUrl
from PyQt6.QtMultimedia import QMediaPlayer, QAudioOutput
from ..data.projectNameHandler import getProjectNameLower
from ..jsonParser import parseJson


class AudioManager:
    """
    Plays background music and sound effects.

    The Qt players are created lazily on first use. Creating them at import time
    (before the QApplication exists) makes Qt cache an empty audio device list,
    which silently sends all audio to a null device for the rest of the session.
    """

    def __init__(self):
        self.music_player = None
        self.sfx_player = None
        self.music_output = None
        self.sfx_output = None
        self.music_muted = False
        self.current_music = None
        self.sfx_map = self._load_sfx_map()

    def _ensure_ready(self) -> bool:
        if self.music_player is not None:
            return True

        if QCoreApplication.instance() is None:
            # Too early: wait until the application exists.
            return False

        # No explicit device: the outputs follow the system default device,
        # including when it changes (e.g. headphones plugged in).
        self.music_output = QAudioOutput()
        self.sfx_output = QAudioOutput()
        self.music_player = QMediaPlayer()
        self.sfx_player = QMediaPlayer()
        self.music_player.setAudioOutput(self.music_output)
        self.sfx_player.setAudioOutput(self.sfx_output)

        for player in (self.music_player, self.sfx_player):
            player.errorOccurred.connect(
                lambda _error, message: print(f"Audio error: {message}")
            )
        return True

    def _resolve(self, category: str, filename: str):
        base = getProjectNameLower()
        module = f"{base}.assets.audio.{category}"
        return resources.files(module) / filename

    def is_music_playing(self) -> bool:
        return (
            self.music_player is not None
            and self.music_player.playbackState() == QMediaPlayer.PlaybackState.PlayingState
        )

    def play_music(self, filename: str):
        if not self._ensure_ready():
            return

        if self.current_music == filename and self.is_music_playing():
            return

        path = self._resolve("music", filename)
        self.music_player.setSource(QUrl.fromLocalFile(str(path)))
        self.music_player.setLoops(QMediaPlayer.Loops.Infinite)
        self.music_player.play()

        self.current_music = filename

    def stop_music(self):
        if self.music_player is not None:
            self.music_player.stop()
        self.current_music = None

    def play_sfx(self, filename: str):
        if not self._ensure_ready():
            return

        path = self._resolve("sfx", filename)
        self.sfx_player.stop()
        self.sfx_player.setSource(QUrl.fromLocalFile(str(path)))
        self.sfx_player.play()

    def _load_sfx_map(self):
        try:
            path = self._resolve("sfx", "map.json")
            data = parseJson(str(path))
            return data or {}
        except Exception:
            return {}

    def get_sfx_for(self, widget, event_name):
        wtype = type(widget).__name__
        return self.sfx_map.get(wtype, {}).get(event_name)


audio = AudioManager()
