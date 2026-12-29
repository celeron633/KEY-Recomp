# SPDX-License-Identifier: GPL-3.0-only
"""Windows x64 setup UI. Keep all build and filesystem work off the GUI thread."""

from collections import deque
import ctypes
import os
from pathlib import Path
import re
import subprocess
import sys
import traceback
from urllib.error import URLError

from PyQt6.QtCore import Qt, QThread, pyqtSignal
from PyQt6.QtGui import QIcon
from PyQt6.QtWidgets import (QApplication, QFileDialog, QHBoxLayout, QLabel, QLineEdit, QMessageBox,
                             QPlainTextEdit, QProgressBar, QPushButton, QVBoxLayout, QWidget)

import pipeline
from pipeline import Message
from theme import Banner, Card, FabricButton, Linen, STYLE


INSTALL = Message("Install", "开始安装")
READY = Message("Ready to install", "等待安装")
INSTALLING = Message("Installing…", "安装中…")
RETRY = Message("Try again", "重新安装")
PLAY = Message("Play", "启动游戏")


def error_message(error):
    if error.args and isinstance(error.args[0], Message):
        return error.args[0]
    if isinstance(error, subprocess.CalledProcessError):
        if error.returncode == 0xC0000135:
            return Message("A DLL is missing. Check the Microsoft Visual C++ x64 runtime.",
                           "缺少运行库。请检查 Microsoft Visual C++ x64 运行库。")
        tool = Path(error.cmd[0]).name
        return Message(f"{tool} exited with code {error.returncode}. See the log for details.",
                       f"{tool} 执行失败，退出码 {error.returncode}。请查看日志。")
    if isinstance(error, (URLError, TimeoutError, ConnectionError)):
        return Message("Download failed. Check your internet connection and try again.",
                       "下载失败，请检查网络连接后重试。")
    if isinstance(error, PermissionError):
        return Message("Access denied. Close the game and check that the folder is writable.",
                       "访问被拒绝。请退出游戏，并确认目录可写。")
    return Message(f"See the log for details.\n{error}", f"请查看日志。\n{error}")


class Worker(QThread):
    status = pyqtSignal(int)
    line = pyqtSignal(object)
    report = pyqtSignal(object, object)

    def __init__(self, image, out):
        super().__init__()
        self.image, self.out = image, out
        self.error = None

    def run(self):
        token = pipeline.build.progress_sink.set(self.report.emit)
        try:
            pipeline.install(self.image, self.out, self.status.emit, self.line.emit)
        except Exception as error:
            self.error = error_message(error)
            if not error.args or not isinstance(error.args[0], Message):
                self.line.emit(traceback.format_exc())
            self.line.emit(self.error)
        finally:
            pipeline.build.progress_sink.reset(token)


class Window(Linen):
    def __init__(self):
        super().__init__()
        self.setMinimumWidth(800)
        self.setStyleSheet(STYLE)
        self.labels = []
        self.entries = deque(maxlen=3000)
        self.active = 0
        self.current_status = READY
        self.current_action = INSTALL
        layout = QVBoxLayout(self)
        layout.setContentsMargins(22, 20, 22, 18)
        layout.setSpacing(14)
        banner = Banner()
        self.language = banner.language
        self.labels.append((banner.subtitle, Message("Game setup   ·   US RK5E01 Rev 0   ·   Windows x64",
                                                     "游戏安装   ·   美版 RK5E01 Rev 0   ·   Windows x64")))
        layout.addWidget(banner)
        columns = QHBoxLayout()
        columns.setSpacing(14)
        layout.addLayout(columns)
        self.inputs = QWidget()
        fields = QVBoxLayout(self.inputs)
        fields.setContentsMargins(0, 0, 0, 0)
        fields.setSpacing(10)
        columns.addWidget(self.inputs, 5)

        def field(label, color, choose, hint):
            card = Card(color)
            row = QHBoxLayout()
            edit = QLineEdit()
            button = FabricButton("")
            button.clicked.connect(choose)
            row.addWidget(edit)
            row.addWidget(button)
            card.body.addLayout(row)
            note = QLabel(objectName="hint")
            self.labels.extend([(card.heading, label), (button, Message("Browse…", "浏览…")), (note, hint)])
            note.setWordWrap(True)
            card.body.addWidget(note)
            fields.addWidget(card)
            return edit

        self.image = field(Message("Disc image", "光盘镜像"), "#e5ba67", self.choose_image,
                           Message("Use a legally dumped copy of your original Wii disc.",
                                   "请使用自己合法导出的原版 Wii 光盘镜像。"))
        self.out = field(Message("Install folder", "安装位置"), "#80b2c9", self.choose_folder,
                         Message("Choose a writable NTFS folder. Updates keep your saves and settings.",
                                 "请选用可写的 NTFS 目录。更新会保留存档和设置。"))
        self.out.setText(str(Path.home() / "Games/KEY-Recomp"))
        progress = Card("#97bf89")
        self.labels.append((progress.heading, Message("Installation progress", "安装进度")))
        columns.addWidget(progress, 3)
        self.status = QLabel(objectName="stage")
        self.status.setWordWrap(True)
        self.status.setTextFormat(Qt.TextFormat.PlainText)
        progress.body.addWidget(self.status)
        self.bar = QProgressBar()
        self.bar.setFixedHeight(10)
        self.bar.setTextVisible(False)
        self.bar.setValue(0)
        progress.body.addWidget(self.bar)
        progress.body.addSpacing(4)
        self.steps = []
        for _ in pipeline.STEPS:
            step = QLabel(objectName="hint")
            self.steps.append(step)
            progress.body.addWidget(step)
        progress.body.addStretch()
        self.detail = QPushButton(objectName="detail")
        self.detail.setCursor(Qt.CursorShape.PointingHandCursor)
        self.detail.clicked.connect(self.toggle_log)
        progress.body.addWidget(self.detail, alignment=Qt.AlignmentFlag.AlignLeft)
        self.log = QPlainTextEdit(readOnly=True)
        self.log.setMaximumBlockCount(self.entries.maxlen)
        self.log.setMinimumHeight(135)
        self.log.hide()
        layout.addWidget(self.log)
        row = QHBoxLayout()
        footer = QLabel(objectName="hint")
        footer.setWordWrap(True)
        self.labels.append((footer, Message("Setup needs internet access. Close the game before updating.",
                                            "首次安装需联网下载工具。更新前请退出游戏。")))
        row.addWidget(footer, 1)
        self.open = FabricButton("")
        self.labels.append((self.open, Message("Open folder", "打开目录")))
        self.open.clicked.connect(self.open_folder)
        self.open.hide()
        row.addWidget(self.open)
        self.action = FabricButton("", primary=True)
        self.action.clicked.connect(self.start)
        row.addWidget(self.action)
        layout.addLayout(row)
        self.worker = None
        self.language.currentChanged.connect(self.refresh_language)
        self.refresh_language()
        self.resize(844, self.sizeHint().height())

    def text(self, message):
        return message[self.language.currentIndex()] if isinstance(message, Message) else message

    def refresh_language(self):
        self.setWindowTitle(self.text(Message("KEY-Recomp Setup", "KEY-Recomp 安装程序")))
        self.language.setAccessibleName(self.text(Message("Language", "语言")))
        for widget, message in self.labels:
            widget.setText(self.text(message))
        formats = ", ".join(pipeline.build.IMAGE_HEADERS)
        self.image.setPlaceholderText(self.text(Message(f"Select a disc image ({formats})",
                                                       f"选择镜像（{pipeline.build.IMAGE_FORMATS}）")))
        self.show_step(self.active)
        self.action.setText(self.text(self.current_action))
        self.status.setText(self.text(self.current_status))
        self.update_log_button()
        self.log.setPlainText("\n".join(self.text(entry) for entry in self.entries))
        self.log.verticalScrollBar().setValue(self.log.verticalScrollBar().maximum())

    def set_status(self, message):
        self.current_status = message
        self.status.setText(self.text(message))

    def set_action(self, message):
        self.current_action = message
        self.action.setText(self.text(message))

    def open_folder(self):
        try:
            os.startfile(self.worker.out)
        except OSError as error:
            QMessageBox.warning(self, self.text(Message("Could not open folder", "无法打开目录")), str(error))

    def choose_image(self):
        patterns = " ".join(f"*{suffix}" for suffix in pipeline.build.IMAGE_HEADERS)
        title = self.text(Message("Choose a disc image", "选择光盘镜像"))
        kind = self.text(Message("Wii disc images", "Wii 光盘镜像"))
        path, _ = QFileDialog.getOpenFileName(self, title, "", f"{kind} ({patterns})")
        if path:
            self.image.setText(str(Path(path)))

    def choose_folder(self):
        title = self.text(Message("Choose an install folder", "选择安装位置"))
        path = QFileDialog.getExistingDirectory(self, title, self.out.text())
        if path:
            self.out.setText(str(Path(path)))

    def update_log_button(self):
        label = Message("Show log", "展开日志") if self.log.isHidden() else Message("Hide log", "收起日志")
        self.detail.setText(self.text(label))

    def toggle_log(self):
        self.log.setVisible(self.log.isHidden())
        self.update_log_button()
        self.resize(self.width(), self.sizeHint().height())

    def start(self):
        if self.worker and self.worker.error is None:
            out = self.worker.out
            try:
                subprocess.Popen([out / pipeline.GAME], cwd=out, creationflags=subprocess.CREATE_NO_WINDOW)
                self.close()
            except OSError as error:
                QMessageBox.warning(self, self.text(Message("Could not start the game", "启动失败")), str(error))
            return
        self.inputs.setEnabled(False)
        self.action.setEnabled(False)
        self.set_action(INSTALLING)
        self.set_status(Message("Checking the disc image…", "正在检查光盘镜像…"))
        self.entries.clear()
        self.log.clear()
        self.show_step(0)
        self.bar.setRange(0, 0)
        self.worker = Worker(Path(self.image.text().strip().strip('"')), Path(self.out.text().strip().strip('"')))
        self.worker.status.connect(self.stage)
        self.worker.line.connect(self.append)
        self.worker.report.connect(self.append)
        self.worker.finished.connect(self.done)
        self.worker.start()

    def show_step(self, active):
        self.active = active
        for i, (label, step) in enumerate(zip(self.steps, pipeline.STEPS), 1):
            prefix = "✓" if i < active else "●" if i == active else "○"
            label.setText(prefix + "    " + self.text(step))
            label.setStyleSheet("color: #a2486c; font-weight: bold" if i == active else "")

    def stage(self, number):
        self.show_step(number)
        step = pipeline.STEPS[number - 1]
        prefix = f"{number}/{len(self.steps)}   "
        message = Message(prefix + step.en, prefix + step.zh)
        self.bar.setRange(0, 0)
        self.set_status(message)
        self.append(message)

    def append(self, line, status=None):
        self.entries.append(line)
        self.log.appendPlainText(self.text(line))
        if status is not None:
            self.set_status(status)
        if isinstance(line, Message):
            return
        step = re.match(r"^\[(\d+)/(\d+)\]", line)
        if step:
            done, total = map(int, step.groups())
            self.bar.setRange(0, total)
            self.bar.setValue(done)
            self.set_status(Message(f"3/5   Compiling    {done} / {total}", f"3/5   编译游戏    {done} / {total}"))

    def done(self):
        self.bar.setRange(0, 100)
        self.action.setEnabled(True)
        if self.worker.error is not None:
            self.set_status(Message("Setup failed. See the log for details.", "安装未完成，请查看日志。"))
            self.bar.setValue(0)
            self.inputs.setEnabled(True)
            self.set_action(RETRY)
            if self.log.isHidden():
                self.toggle_log()
            QMessageBox.warning(self, self.text(Message("Setup failed", "安装未完成")), self.text(self.worker.error)[:500])
        else:
            self.bar.setValue(100)
            self.show_step(len(self.steps) + 1)
            self.set_status(Message("Installation complete. Ready to play!", "安装完成，可以开始游戏了。"))
            self.open.show()
            self.set_action(PLAY)

    def closeEvent(self, event):
        if self.worker and self.worker.isRunning():
            event.ignore()
            QMessageBox.information(self, self.text(INSTALLING),
                                    self.text(Message("Please wait for setup to finish before closing this window.",
                                                      "请等待安装完成后再关闭窗口。")))


def icon():
    assets = Path(sys._MEIPASS) if getattr(sys, "frozen", False) else Path(__file__).resolve().parents[2] / "runtime/game"
    return QIcon(str(assets / "key_recomp.ico"))


def main():
    app = QApplication(sys.argv)
    app.setStyle("Fusion")
    if getattr(sys, "frozen", False):
        # External build tools must use their own DLLs instead of PyInstaller's.
        ctypes.windll.kernel32.SetDllDirectoryW(None)
    app.setWindowIcon(icon())
    window = Window()
    if "--self-test" in sys.argv:
        try:
            if window.language.currentIndex() != 0 or window.action.text() != "Install":
                raise ValueError("Expected English on startup.")
            if window.findChild(Banner).art.isNull() or app.windowIcon().isNull():
                raise ValueError("Could not load setup artwork.")
            for index, action in enumerate(("Install", "开始安装")):
                window.language.setCurrentIndex(index)
                if window.grab().isNull() or window.action.text() != action:
                    raise ValueError("Could not render the selected language.")
            pipeline.self_test()
        except Exception:
            Path("self-test.log").write_text(traceback.format_exc(), encoding="utf-8")
            return 1
        return 0
    window.show()
    return app.exec()


if __name__ == "__main__":
    sys.exit(main())
