from PyQt6.QtWidgets import QWidget
from .menuRefresh import register_menu
import asyncio

class AsyncWidget(QWidget):
    def __init__(self, parent=None):
        super().__init__(parent)
        self._tasks = []
        register_menu(self)

    def run_task(self, coro, callback) -> asyncio.Task:
        task = asyncio.create_task(coro)
        task.add_done_callback(callback)
        self._tasks.append(task)
        return task

    def closeEvent(self, event):
        for t in self._tasks:
            if not t.done():
                t.cancel()
        super().closeEvent(event)
