# SPDX-License-Identifier: GPL-3.0-only
"""Linen and stitched patches inspired by kirby-epic-yarn-recomp's setup_theme."""

from pathlib import Path
import sys

from PyQt6.QtCore import QPointF, QRectF, QSize, Qt
from PyQt6.QtGui import QColor, QPainter, QPainterPath, QPen, QPixmap
from PyQt6.QtWidgets import QApplication, QCheckBox, QHBoxLayout, QLabel, QPushButton, QTabBar, QVBoxLayout, QWidget


STYLE = """
QWidget { font: 14px 'Segoe UI', 'Microsoft YaHei UI'; color: #35483d; }
QLabel { background: transparent; }
QLabel#title { font: bold 35px 'Georgia'; color: #304b40; }
QLabel#subtitle { font-size: 13px; color: #3e5d4b; }
QLabel#field { font-size: 16px; font-weight: bold; }
QLabel#hint { color: #667366; font-size: 13px; }
QLabel#stage { color: #964564; font-weight: bold; }
QLineEdit, QPlainTextEdit { border: 1px solid #d3c9b1; border-radius: 8px; padding: 8px 11px;
                          background: #faf8ef; selection-background-color: #b45377; }
QLineEdit:focus { border: 2px solid #b55a7b; padding: 7px 10px; }
QLineEdit:disabled { color: #77786c; }
QLineEdit { placeholder-text-color: #79796f; }
QPushButton#detail { background: transparent; color: #98516b; border: none; padding: 6px 0; }
QPushButton#detail:hover { text-decoration: underline; }
QPushButton#detail:disabled { color: #928b80; }
QCheckBox { font-size: 13px; }
QProgressBar { border: none; background: #ece8d8; border-radius: 5px; }
QProgressBar::chunk { background: #bd6385; border-radius: 5px; }
QPlainTextEdit { font: 13px 'Consolas'; }
"""


def seam(color, width=1.3):
    pen = QPen(QColor(color), width, cap=Qt.PenCapStyle.RoundCap)
    pen.setDashPattern([3, 3.5])
    return pen


def patch(p, rect, fill, edge, thread, radius):
    p.setRenderHint(QPainter.RenderHint.Antialiasing)
    p.setPen(Qt.PenStyle.NoPen)
    p.setBrush(QColor(edge))
    p.drawRoundedRect(rect.translated(0, 2), radius, radius)
    p.setPen(QPen(QColor(edge), 1))
    p.setBrush(QColor(fill))
    p.drawRoundedRect(rect, radius, radius)
    p.setBrush(Qt.BrushStyle.NoBrush)
    if thread:
        p.setPen(seam(thread))
        p.drawRoundedRect(rect.adjusted(5, 5, -5, -5), radius-4, radius-4)


class Linen(QWidget):
    def paintEvent(self, event):
        p = QPainter(self)
        p.fillRect(self.rect(), QColor("#f7f1e3"))
        p.setPen(QColor(151, 116, 64, 16))
        for x in range(0, self.width(), 6):
            p.drawLine(x, 0, x, self.height())
        for y in range(0, self.height(), 6):
            p.drawLine(0, y, self.width(), y)


class LanguagePicker(QTabBar):
    def __init__(self):
        super().__init__()
        self.addTab("English")
        self.addTab("简体中文")
        self.setFixedSize(self.sizeHint())
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.setMouseTracking(True)

    def tabSizeHint(self, index):
        return QSize(82, 43)

    def paintEvent(self, event):
        p = QPainter(self)
        edge = "#954462" if self.hasFocus() else "#acbda3"
        patch(p, QRectF(self.rect()).adjusted(1, 1, -1, -3), "#fffaf0", edge, None, 18)
        font = self.font()
        font.setPixelSize(13)
        for index in range(self.count()):
            rect = QRectF(self.tabRect(index)).adjusted(4, 4, -4, -6)
            selected = self.currentIndex() == index
            if selected:
                patch(p, rect, "#ad4d70", "#913f5d", "#f3b6c8", 15)
            elif self.underMouse() and self.tabAt(self.mapFromGlobal(self.cursor().pos())) == index:
                p.setPen(Qt.PenStyle.NoPen)
                p.setBrush(QColor("#f5e0df"))
                p.drawRoundedRect(rect, 15, 15)
            font.setBold(selected)
            p.setFont(font)
            p.setPen(QColor("#fffdf7" if selected else "#425849"))
            p.drawText(rect, Qt.AlignmentFlag.AlignCenter, self.tabText(index))


class Banner(QWidget):
    def __init__(self):
        super().__init__()
        root = Path(sys._MEIPASS) if getattr(sys, "frozen", False) else Path(__file__).resolve().parents[2]
        self.art = QPixmap(str(root / "assets/Kirbys_Epic_Yarn_Concept-Art.png"))
        self.setFixedHeight(164)
        row = QHBoxLayout(self)
        row.setContentsMargins(32, 14, 15, 30)
        layout = QVBoxLayout()
        layout.addStretch()
        layout.addWidget(QLabel("KEY-Recomp", objectName="title"))
        self.subtitle = QLabel(objectName="subtitle")
        layout.addWidget(self.subtitle)
        layout.addStretch()
        row.addLayout(layout, 1)
        self.language = LanguagePicker()
        row.addWidget(self.language, alignment=Qt.AlignmentFlag.AlignTop)

    def paintEvent(self, event):
        p = QPainter(self)
        rect = QRectF(self.rect()).adjusted(1, 1, -1, -4)
        patch(p, rect, "#deeee0", "#aec6aa", None, 20)
        path = QPainterPath()
        path.addRoundedRect(rect, 20, 20)
        p.setClipPath(path)
        p.setPen(QPen(QColor(81, 131, 93, 23), 1.4))
        for x in range(-150, self.width()+150, 30):
            p.drawLine(x, 0, x+150, 150)
            p.drawLine(x, 0, x-150, 150)
        for offset, fill, trim in [(0, "#aecfa8", "#e1f2ca"), (16, "#81b39a", "#d7ecc4")]:
            hill = QPainterPath(QPointF(0, 132+offset))
            hill.cubicTo(200, 102+offset*3, self.width()-300, 190-offset*4, self.width(), 93+offset*2)
            hill.lineTo(self.width(), 170)
            hill.lineTo(0, 170)
            p.fillPath(hill, QColor(fill))
            p.setPen(seam(trim))
            p.drawPath(hill.translated(0, 5))
        p.setRenderHint(QPainter.RenderHint.SmoothPixmapTransform)
        if self.art.isNull():
            p.drawPixmap(self.width()-358, 8, 144, 144, QApplication.windowIcon().pixmap(256, 256))
        else:
            p.drawPixmap(self.width()-418, -2, 242, 173, self.art)
        for x, y, r in [(412, 44, 11), (131, 82, 9), (435, 64, 6)]:
            p.save()
            p.translate(self.width()-x, y)
            star = QPainterPath()
            star.moveTo(0, -r)
            for x1, y1 in [(r, 0), (0, r), (-r, 0), (0, -r)]:
                star.quadTo(0, 0, x1, y1)
            p.fillPath(star, QColor("#d19b40"))
            p.restore()
        p.setPen(seam("#92af96"))
        p.drawRoundedRect(rect.adjusted(6, 6, -6, -6), 14, 14)


class Card(QWidget):
    def __init__(self, color):
        super().__init__()
        self.color = QColor(color)
        self.body = QVBoxLayout(self)
        self.body.setContentsMargins(21, 16, 21, 18)
        self.body.setSpacing(8)
        self.heading = QLabel(objectName="field")
        self.heading.setIndent(29)
        self.body.addWidget(self.heading)

    def paintEvent(self, event):
        p = QPainter(self)
        patch(p, QRectF(self.rect()).adjusted(1, 1, -1, -4), "#fffdf6", "#dbd2bb", "#e2d9c4", 16)
        p.translate(32, 27)
        p.setPen(QPen(self.color.darker(128), 1.3))
        p.setBrush(self.color)
        p.drawEllipse(QPointF(0, 0), 10, 10)
        p.drawEllipse(QPointF(0, 0), 7.5, 7.5)
        p.setPen(QPen(QColor("#fff8eb"), 2, cap=Qt.PenCapStyle.RoundCap))
        p.drawLine(-3, -3, 3, 3)
        p.drawLine(-3, 3, 3, -3)


class StepLabel(QLabel):
    """A row of the stitched progress list, with the thread running between rows."""

    def __init__(self, number, count):
        super().__init__(objectName="hint")
        self.number = number
        self.count = count
        self.active = 0
        self.setIndent(31)
        self.setFixedHeight(31)

    def set_step(self, active, text):
        self.active = active
        self.setText(text)
        self.setStyleSheet("color: #a2486c; font-weight: bold" if self.number == active else "")
        self.update()

    def paintEvent(self, event):
        super().paintEvent(event)
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        p.translate(12, self.height() / 2)
        half = self.height() / 2
        p.setPen(seam("#98b38b" if self.number <= self.active else "#c8b89b", 1.5))
        if self.number > 1:
            p.drawLine(QPointF(0, -half), QPointF(0, -8))
        if self.number < self.count:
            p.drawLine(QPointF(0, 8), QPointF(0, half))

        center = QPointF(0, 0)
        if self.number == self.active:
            # Curved strands around the ball and a short, loose tail.
            p.setBrush(QColor("#c96286"))
            p.setPen(QPen(QColor("#a04465"), 1.2))
            p.drawEllipse(center, 10, 10)
            tail = QPainterPath(QPointF(4, 8))
            tail.cubicTo(10, 7, 10, 13, 15, 8)
            p.setPen(QPen(QColor("#b54e72"), 1.7, cap=Qt.PenCapStyle.RoundCap))
            p.drawPath(tail)
            p.setPen(QPen(QColor("#ffdae2"), 1.35, cap=Qt.PenCapStyle.RoundCap))
            for y in (-4, 0, 4):
                strand = QPainterPath(QPointF(-8, y + 1))
                strand.quadTo(0, y - 5, 8, y + 1)
                p.drawPath(strand)
            p.rotate(-45)
            p.setPen(QPen(QColor("#af476b"), 5))
            p.drawLine(-7, 1, 7, 1)
            p.setPen(QPen(QColor("#ffc4d4"), 1.4, cap=Qt.PenCapStyle.RoundCap))
            p.drawLine(-8, 0, 8, 0)
            p.drawLine(-7, 3, 7, 3)
            return

        done = self.number < self.active
        p.setBrush(QColor("#76a37c" if done else "#f5eedc"))
        p.setPen(QPen(QColor("#588665" if done else "#c6b798"), 1.1))
        p.drawEllipse(center, 9, 9)
        p.setPen(seam("#cee6bb" if done else "#bbab8b", 1))
        p.drawEllipse(center, 6.5, 6.5)
        if done:
            tick = QPainterPath(QPointF(-3.5, 0))
            tick.lineTo(-1, 2.5)
            tick.lineTo(4, -3)
            p.setPen(QPen(QColor("#fffdf1"), 2, Qt.PenStyle.SolidLine,
                          Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin))
            p.drawPath(tick)


class FabricCheckBox(QCheckBox):
    def __init__(self):
        super().__init__()
        self.setCursor(Qt.CursorShape.PointingHandCursor)

    def sizeHint(self):
        return QSize(35 + self.fontMetrics().horizontalAdvance(self.text()), max(28, self.fontMetrics().height()))

    def hitButton(self, point):
        return self.rect().contains(point)

    def paintEvent(self, event):
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        if not self.isEnabled():
            p.setOpacity(.55)
        checked = self.isChecked()
        hover = self.isEnabled() and self.underMouse()
        box = QRectF(1, (self.height() - 24) / 2 + int(self.isDown()), 22, 22)
        fill = ("#a44768" if hover else "#b65779") if checked else ("#f7e1dd" if hover else "#f6eedc")
        edge = "#974462" if checked or hover else "#c9bda3"
        patch(p, box, fill, edge, None, 7)
        p.setPen(seam("#f5c2d2" if checked else "#bdae8e", 1))
        p.drawRoundedRect(box.adjusted(3, 3, -3, -3), 4, 4)
        if checked:
            tick = QPainterPath()
            tick.moveTo(6.5, 11)
            tick.lineTo(10, 14.5)
            tick.lineTo(16, 7.5)
            p.setPen(QPen(QColor("#fffaf0"), 2.5, Qt.PenStyle.SolidLine,
                          Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin))
            p.drawPath(tick.translated(box.topLeft()))
        if self.hasFocus():
            p.setPen(QPen(QColor("#753651"), 1.5))
            p.drawRoundedRect(box, 7, 7)
        p.setPen(QColor("#8d3e5c" if hover else "#4b594a"))
        p.drawText(self.rect().adjusted(32, 0, 0, 0), Qt.AlignmentFlag.AlignVCenter, self.text())


class FabricButton(QPushButton):
    def __init__(self, text, primary=False):
        super().__init__(text)
        self.primary = primary
        self.setCursor(Qt.CursorShape.PointingHandCursor)

    def sizeHint(self):
        return QSize(self.fontMetrics().horizontalAdvance(self.text()) + (72 if self.primary else 40),
                     50 if self.primary else 42)

    def paintEvent(self, event):
        p = QPainter(self)
        fill, edge, thread, ink = (("#b65779", "#974462", "#f7bdcf", "#ffffff") if self.primary
                                    else ("#f6eedc", "#c9bda3", "#c8b697", "#424f43"))
        if not self.isEnabled():
            fill, edge, thread, ink = "#e9e4da", "#d3c9b5", "#fcfaf1", "#77766e"
        elif self.isDown() or self.underMouse():
            fill = "#a34769" if self.primary else "#f7e1dd"
        rect = QRectF(self.rect()).adjusted(1, 3 if self.isDown() else 1, -1, -4)
        patch(p, rect, fill, edge, thread, 13)
        if self.hasFocus():
            p.setPen(QPen(QColor("#873c5c"), 2))
            p.drawRoundedRect(rect, 13, 13)
        font = self.font()
        font.setBold(True)
        p.setFont(font)
        p.setPen(QColor(ink))
        p.drawText(rect, Qt.AlignmentFlag.AlignCenter, self.text())
