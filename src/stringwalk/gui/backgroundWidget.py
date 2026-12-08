from PyQt6.QtWidgets import QWidget
from PyQt6.QtCore import Qt
from ..utility.ui.menuRefresh import register_menu
from PyQt6.QtGui import QPainter, QPixmap
import asyncio


class BackgroundWidget(QWidget):
    def __init__(self, *args, background=None, **kwargs):
        super().__init__(*args, **kwargs)
        self.background = background
        self._tasks = []
        # Menus set this to their "Back" button; Escape / controller B presses it
        self.back_button = None
        # Menus with a _reload_texts() method are refreshed when the language changes
        register_menu(self)

    def keyPressEvent(self, event):
        if (event.key() == Qt.Key.Key_Escape
                and self.back_button is not None and self.back_button.isVisible()):
            self.back_button.click()
            event.accept()
            return
        super().keyPressEvent(event)

    def run_task(self, coro, callback) -> asyncio.Task:
        task = asyncio.create_task(coro)
        task.add_done_callback(callback)
        self._tasks.append(task)
        return task

    def setBackground(self, pixmap):
        self.background = pixmap
        self.update()

    def paintEvent(self, event):
        painter = QPainter(self)

        if self.background:
            if isinstance(self.background, QPixmap):
                if not self.background.isNull():
                    painter.drawPixmap(self.rect(), self.background)
            elif isinstance(self.background, QWidget):
                # Allow using a live widget (e.g., VideoManager) as a source.
                pixmap = self.background.grab()
                if not pixmap.isNull():
                    painter.drawPixmap(self.rect(), pixmap)

        super().paintEvent(event)
