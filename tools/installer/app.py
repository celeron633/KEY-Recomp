# SPDX-License-Identifier: GPL-3.0-only
"""Windows x64 setup UI. Keep all build and filesystem work off the GUI thread."""

from contextlib import redirect_stdout
import ctypes
import os
from pathlib import Path
import re
import subprocess
import sys
import traceback

from PyQt6.QtCore import Qt, QThread, pyqtSignal
from PyQt6.QtGui import QIcon
from PyQt6.QtWidgets import (QApplication, QFileDialog, QHBoxLayout, QLabel, QLineEdit, QMessageBox,
                             QPlainTextEdit, QProgressBar, QPushButton, QVBoxLayout, QWidget)

import pipeline
from theme import Banner, Card, FabricButton, Linen, STYLE


class Worker(QThread):
    status = pyqtSignal(int)
    line = pyqtSignal(str)

    def __init__(self, image, out):
        super().__init__()
        self.image, self.out = image, out
        self.error = None

    def write(self, text):
        if text.strip():
            self.line.emit(text.rstrip())

    def flush(self):
        pass

    def run(self):
        try:
            with redirect_stdout(self):
                pipeline.install(self.image, self.out, self.status.emit, self.line.emit)
        except Exception as error:
            self.line.emit(traceback.format_exc())
            self.error = str(error)
            if isinstance(error, subprocess.CalledProcessError) and error.returncode == 0xC0000135:
                self.error = "缺少运行库。请检查 Microsoft Visual C++ x64 运行库。"


class Window(Linen):
    def __init__(self):
        super().__init__()
        self.setWindowTitle("KEY-Recomp 安装程序")
        self.setMinimumWidth(800)
        self.setStyleSheet(STYLE)
        layout = QVBoxLayout(self)
        layout.setContentsMargins(22, 20, 22, 18)
        layout.setSpacing(14)
        layout.addWidget(Banner())
        columns = QHBoxLayout()
        columns.setSpacing(14)
        layout.addLayout(columns)
        self.inputs = QWidget()
        fields = QVBoxLayout(self.inputs)
        fields.setContentsMargins(0, 0, 0, 0)
        fields.setSpacing(10)
        columns.addWidget(self.inputs, 5)

        def field(label, color, choose, hint):
            card = Card(label, color)
            row = QHBoxLayout()
            edit = QLineEdit()
            button = FabricButton("浏览…")
            button.clicked.connect(choose)
            row.addWidget(edit)
            row.addWidget(button)
            card.body.addLayout(row)
            note = QLabel(hint, objectName="hint")
            note.setWordWrap(True)
            card.body.addWidget(note)
            fields.addWidget(card)
            return edit

        self.image = field("光盘镜像", "#e5ba67", self.choose_image, "请使用自己合法导出的原版 Wii 光盘镜像。")
        self.image.setPlaceholderText(f"选择镜像（{pipeline.build.IMAGE_FORMATS}）")
        self.out = field("安装位置", "#80b2c9", self.choose_folder, "请选用可写的 NTFS 目录。更新会保留存档和设置。")
        self.out.setText(str(Path.home() / "Games/KEY-Recomp"))
        progress = Card("安装进度", "#97bf89")
        columns.addWidget(progress, 3)
        self.status = QLabel("等待安装", objectName="stage")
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
        for text in pipeline.STEPS:
            step = QLabel("○    " + text, objectName="hint")
            self.steps.append(step)
            progress.body.addWidget(step)
        progress.body.addStretch()
        self.detail = QPushButton("展开日志", objectName="detail")
        self.detail.setCursor(Qt.CursorShape.PointingHandCursor)
        self.detail.clicked.connect(self.toggle_log)
        progress.body.addWidget(self.detail, alignment=Qt.AlignmentFlag.AlignLeft)
        self.log = QPlainTextEdit(readOnly=True)
        self.log.setMaximumBlockCount(3000)
        self.log.setMinimumHeight(135)
        self.log.hide()
        layout.addWidget(self.log)
        row = QHBoxLayout()
        row.addWidget(QLabel("首次安装需联网下载工具。更新前请退出游戏。", objectName="hint"))
        row.addStretch()
        self.open = FabricButton("打开目录")
        self.open.clicked.connect(lambda: os.startfile(self.worker.out))
        self.open.hide()
        row.addWidget(self.open)
        self.action = FabricButton("开始安装", primary=True)
        self.action.clicked.connect(self.start)
        row.addWidget(self.action)
        layout.addLayout(row)
        self.worker = None
        self.resize(844, self.sizeHint().height())

    def choose_image(self):
        patterns = " ".join(f"*{suffix}" for suffix in pipeline.build.IMAGE_HEADERS)
        path, _ = QFileDialog.getOpenFileName(self, "选择光盘镜像", "", f"Wii 光盘镜像 ({patterns})")
        if path:
            self.image.setText(str(Path(path)))

    def choose_folder(self):
        path = QFileDialog.getExistingDirectory(self, "选择安装位置", self.out.text())
        if path:
            self.out.setText(str(Path(path)))

    def toggle_log(self):
        show = self.log.isHidden()
        self.log.setVisible(show)
        self.detail.setText("收起日志" if show else "展开日志")
        self.resize(self.width(), self.sizeHint().height())

    def start(self):
        if self.worker and self.worker.error is None:
            out = self.worker.out
            try:
                subprocess.Popen([out / pipeline.GAME], cwd=out, creationflags=subprocess.CREATE_NO_WINDOW)
                self.close()
            except OSError as error:
                QMessageBox.warning(self, "启动失败", str(error))
            return
        self.inputs.setEnabled(False)
        self.action.setEnabled(False)
        self.action.setText("安装中…")
        self.log.clear()
        self.show_step(0)
        self.bar.setRange(0, 0)
        self.worker = Worker(Path(self.image.text().strip().strip('"')), Path(self.out.text().strip().strip('"')))
        self.worker.status.connect(self.stage)
        self.worker.line.connect(self.append)
        self.worker.finished.connect(self.done)
        self.worker.start()

    def show_step(self, active):
        for i, label in enumerate(self.steps, 1):
            prefix = "✓" if i < active else "●" if i == active else "○"
            label.setText(prefix + label.text()[1:])
            label.setStyleSheet("color: #a2486c; font-weight: bold" if i == active else "")

    def stage(self, number):
        self.show_step(number)
        text = f"{number}/{len(self.steps)}   {pipeline.STEPS[number - 1]}"
        self.bar.setRange(0, 0)
        self.status.setText(text)
        self.log.appendPlainText(text)

    def append(self, line):
        self.log.appendPlainText(line)
        step = re.match(r"^\[(\d+)/(\d+)\]", line)
        if step:
            done, total = map(int, step.groups())
            self.bar.setRange(0, total)
            self.bar.setValue(done)
            self.status.setText(f"3/5   编译游戏    {done} / {total}")
        if line.startswith("下载 "):
            self.status.setText("正在下载    " + line.rsplit("/", 1)[-1])
        elif line.startswith("解包 "):
            self.status.setText("正在解包并校验光盘")

    def done(self):
        self.bar.setRange(0, 100)
        self.action.setEnabled(True)
        if self.worker.error is not None:
            self.status.setText("安装未完成，请查看日志。")
            self.bar.setValue(0)
            self.inputs.setEnabled(True)
            self.action.setText("重新安装")
            if self.log.isHidden():
                self.toggle_log()
            QMessageBox.warning(self, "安装未完成", self.worker.error[:500])
        else:
            self.bar.setValue(100)
            self.show_step(len(self.steps) + 1)
            self.status.setText("安装完成，可以开始游戏了。")
            self.open.show()
            self.action.setText("启动游戏")

    def closeEvent(self, event):
        if self.worker and self.worker.isRunning():
            event.ignore()
            QMessageBox.information(self, "正在安装", "请等待安装完成后再关闭窗口。")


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
            if window.grab().isNull() or window.findChild(Banner).art.isNull() or app.windowIcon().isNull():
                raise ValueError("安装界面或图像加载失败。")
            pipeline.self_test()
        except Exception:
            Path("self-test.log").write_text(traceback.format_exc(), encoding="utf-8")
            return 1
        return 0
    window.show()
    return app.exec()


if __name__ == "__main__":
    sys.exit(main())
