# SPDX-License-Identifier: GPL-3.0-only
"""Windows x64 setup UI. Keep all build and filesystem work off the GUI thread."""

import ctypes
import multiprocessing
import os
from pathlib import Path
import re
import subprocess
import sys
import traceback

from PyQt6.QtCore import QThread, pyqtSignal
from PyQt6.QtGui import QIcon
from PyQt6.QtWidgets import QApplication, QFileDialog, QMessageBox

import pipeline
from build_task import BuildTask, Stopped, error_message
import setup_messages as msg
import shortcut
from theme import Banner
from view import SetupView


class Worker(QThread):
    status = pyqtSignal(int)
    line = pyqtSignal(object)
    report = pyqtSignal(object, object)
    finalizing = pyqtSignal()

    def __init__(self, image, out, auto_clean, desktop_shortcut):
        super().__init__()
        self.image, self.out = image, out
        self.auto_clean = auto_clean
        self.desktop_shortcut = desktop_shortcut
        self.shortcut_warning = None
        self.error = None
        self.task = BuildTask(self.finalizing.emit)
        self.stopped = False

    def run(self):
        token = pipeline.build.progress_sink.set(self.report.emit)
        try:
            pipeline.install(self.image, self.out, self.status.emit, self.line.emit,
                             auto_clean=self.auto_clean, task=self.task)
        except Stopped:
            self.stopped = True
            self.line.emit(msg.STOPPED)
        except Exception as error:
            self.error = error_message(error)
            if not error.args or not isinstance(error.args[0], msg.Message):
                self.line.emit(traceback.format_exc())
            self.line.emit(self.error)
        else:
            if self.desktop_shortcut:
                try:
                    link = shortcut.create(self.out / pipeline.GAME)
                    self.line.emit(msg.SHORTCUT_READY.format(path=link))
                except FileExistsError as error:
                    self.shortcut_warning = msg.SHORTCUT_CONFLICT.format(path=error)
                    self.line.emit(self.shortcut_warning)
                except (OSError, ValueError, RuntimeError) as error:
                    self.shortcut_warning = msg.SHORTCUT_FAILED
                    self.line.emit(str(error))
                    self.line.emit(self.shortcut_warning)
        finally:
            pipeline.build.progress_sink.reset(token)


class CleanupWorker(QThread):
    def __init__(self, out):
        super().__init__()
        self.out = out
        self.error = None

    def run(self):
        try:
            pipeline.clean_build_files(self.out)
        except Exception as error:
            self.error = error_message(error)


class Window(SetupView):
    def __init__(self):
        super().__init__()
        self.worker = None
        self.cleaner = None
        self.out.setText(str(Path.home() / "Games/KEY-Recomp"))
        self.browse_image.clicked.connect(self.choose_image)
        self.browse_folder.clicked.connect(self.choose_folder)
        self.open.clicked.connect(self.open_folder)
        self.action.clicked.connect(self.start)
        self.stop.clicked.connect(self.stop_install)
        self.clean.clicked.connect(self.clean_build_files)

    def clean_build_files(self):
        out = Path(self.out.text().strip().strip('"'))
        try:
            work = pipeline.cleanup_target(out)
        except (ValueError, OSError) as error:
            message = error_message(error)
            if message == msg.NO_BUILD_FILES:
                self.set_status(message)
            else:
                QMessageBox.warning(self, self.text(msg.CLEAN_FAILED), self.text(message))
            return
        if QMessageBox.question(self, self.text(msg.CLEAN), self.text(msg.CLEAN_CONFIRM.format(path=work)),
                                QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
                                QMessageBox.StandardButton.No) != QMessageBox.StandardButton.Yes:
            return
        self.cleaner = CleanupWorker(out)
        self.cleaner.finished.connect(self.cleanup_done)
        self.clean.setEnabled(False)
        self.inputs.setEnabled(False)
        self.action.setEnabled(False)
        self.set_status(msg.CLEANING)
        self.cleaner.start()

    def cleanup_done(self):
        error = self.cleaner.error
        self.cleaner = None
        self.clean.setEnabled(True)
        self.inputs.setEnabled(self.current_action != msg.PLAY)
        self.action.setEnabled(True)
        self.set_status(msg.CLEAN_FAILED if error else msg.CLEANED)
        self.append(error or msg.CLEANED)
        if error:
            QMessageBox.warning(self, self.text(msg.CLEAN_FAILED), self.text(error))

    def open_folder(self):
        try:
            os.startfile(self.worker.out)
        except OSError as error:
            QMessageBox.warning(self, self.text(msg.OPEN_FAILED), str(error))

    def choose_image(self):
        patterns = " ".join(f"*{suffix}" for suffix in pipeline.build.IMAGE_HEADERS)
        title = self.text(msg.CHOOSE_IMAGE)
        kind = self.text(msg.IMAGE_FILTER)
        path, _ = QFileDialog.getOpenFileName(self, title, "", f"{kind} ({patterns})")
        if path:
            self.image.setText(str(Path(path)))

    def choose_folder(self):
        title = self.text(msg.CHOOSE_FOLDER)
        path = QFileDialog.getExistingDirectory(self, title, self.out.text())
        if path:
            self.out.setText(str(Path(path)))

    def start(self):
        if self.current_action == msg.PLAY:
            out = self.worker.out
            try:
                subprocess.Popen([out / pipeline.GAME], cwd=out, creationflags=subprocess.CREATE_NO_WINDOW)
                self.close()
            except OSError as error:
                QMessageBox.warning(self, self.text(msg.LAUNCH_FAILED), str(error))
            return
        self.inputs.setEnabled(False)
        self.clean.setEnabled(False)
        self.action.setEnabled(False)
        self.stop.setEnabled(True)
        self.stop.show()
        self.set_action(msg.INSTALLING)
        self.set_status(msg.CHECKING)
        self.entries.clear()
        self.log.clear()
        self.show_step(0)
        self.bar.setRange(0, 0)
        self.worker = Worker(Path(self.image.text().strip().strip('"')), Path(self.out.text().strip().strip('"')),
                             self.auto_clean.isChecked(), self.desktop_shortcut.isChecked())
        self.worker.status.connect(self.stage)
        self.worker.line.connect(self.on_output)
        self.worker.report.connect(self.append)
        self.worker.finalizing.connect(self.finalizing)
        self.worker.finished.connect(self.done)
        self.worker.start()

    def stop_install(self):
        if self.worker and self.worker.task.stop():
            self.stop.setEnabled(False)
            self.set_action(msg.STOPPING)
            self.set_status(msg.STOPPING)

    def finalizing(self):
        self.stop.hide()
        self.set_status(msg.FINALIZING)

    def on_output(self, line):
        self.append(line)
        if isinstance(line, str) and (step := re.match(r"^\[(\d+)/(\d+)\]", line)):
            done, total = map(int, step.groups())
            self.bar.setRange(0, total)
            self.bar.setValue(done)
            self.set_status(self.stage_message(msg.COMPILING.format(done=done, total=total)))

    def done(self):
        self.stop.hide()
        self.bar.setRange(0, 100)
        self.clean.setEnabled(True)
        self.action.setEnabled(True)
        if self.worker.stopped:
            self.set_action(msg.INSTALL)
            self.set_status(msg.STOPPED)
            self.show_step(0)
            self.bar.setValue(0)
            self.inputs.setEnabled(True)
        elif self.worker.error is not None:
            self.set_action(msg.RETRY)
            self.set_status(msg.CHECK_LOG)
            self.bar.setValue(0)
            self.inputs.setEnabled(True)
            if self.log_panel.isHidden():
                self.toggle_log()
            QMessageBox.warning(self, self.text(msg.SETUP_FAILED), self.text(self.worker.error)[:500])
        else:
            self.bar.setValue(100)
            self.show_step(len(self.steps) + 1)
            self.set_status(self.worker.shortcut_warning or msg.COMPLETE)
            self.open.show()
            self.set_action(msg.PLAY)

    def closeEvent(self, event):
        if self.cleaner:
            event.ignore()
            return
        if self.worker and self.worker.isRunning():
            event.ignore()
            QMessageBox.information(self, self.text(msg.INSTALLING), self.text(msg.WAIT))


def icon():
    root = Path(sys._MEIPASS) if getattr(sys, "frozen", False) else Path(__file__).resolve().parents[2]
    return QIcon(str(root / pipeline.ICON))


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
            if window.language.currentIndex() != 0 or window.action.text() != msg.INSTALL.en:
                raise ValueError("Expected English on startup.")
            if window.findChild(Banner).art.isNull() or app.windowIcon().isNull():
                raise ValueError("Could not load setup artwork.")
            for index, action in enumerate(msg.INSTALL):
                window.language.setCurrentIndex(index)
                if window.grab().isNull() or window.action.text() != action:
                    raise ValueError("Could not render the selected language.")
            stages = []
            BuildTask().run(pipeline.self_test, (), stages.append, lambda line: None)
            if stages != [1]:
                raise ValueError("The setup worker did not report progress.")
        except Exception:
            Path("self-test.log").write_text(traceback.format_exc(), encoding="utf-8")
            return 1
        return 0
    window.show()
    return app.exec()


if __name__ == "__main__":
    multiprocessing.freeze_support()
    sys.exit(main())
