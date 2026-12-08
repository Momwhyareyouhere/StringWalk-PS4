from PyQt6.QtGui import QImage, QPixmap


def is_frame_empty(spritesheet: QImage | QPixmap, x: int, y: int, width: int = 64, height: int = 64) -> bool:
    """
    Check if a frame in the spritesheet is empty (all pixels are transparent).

    :param spritesheet: The spritesheet as a QImage (preferred) or QPixmap.
    :param x: The x-coordinate of the top-left corner of the frame.
    :param y: The y-coordinate of the top-left corner of the frame.
    :param width: The width of the frame (default is 64).
    :param height: The height of the frame (default is 64).
    :return: True if the frame is empty, False otherwise.
    """
    image = spritesheet.toImage() if isinstance(spritesheet, QPixmap) else spritesheet

    for i in range(width):
        for j in range(height):
            if image.pixelColor(x + i, y + j).alpha() != 0:
                return False
    return True
