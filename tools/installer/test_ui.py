# SPDX-License-Identifier: GPL-3.0-only
"""Test the installer UI without displaying windows or running a game build."""

from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

from PyQt6.QtCore import QFile, QPoint, QStandardPaths, Qt
from PyQt6.QtGui import QTextCursor
from PyQt6.QtTest import QTest
from PyQt6.QtWidgets import QDialog, QTextEdit

import app
import pipeline
import setup_messages as msg
import shortcut
from build_messages import Message
from theme import Card, FabricButton, YarnScrollBar
from test_installer import slow_build
from view import MessageDialog


class LanguageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.qt = app.QApplication([])
        cls.qt.setStyle("Fusion")

    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.desktop = Path(temp.name).resolve()
        desktop = patch.object(QStandardPaths, "writableLocation", return_value=str(self.desktop))
        desktop.start()
        self.addCleanup(desktop.stop)
        self.window = app.Window()
        self.window.out.setText(str(self.desktop / "游戏目录 KEY's test"))
        self.addCleanup(self.window.deleteLater)

    def test_english_default_and_file_picker(self):
        w = self.window
        self.assertEqual(w.language.tabText(w.language.currentIndex()), "English")
        self.assertEqual(w.action.text(), "Install")
        with patch.object(app.QFileDialog, "getOpenFileName", return_value=("D:/游戏/Test.iso", "")) as pick:
            w.choose_image()
            self.assertEqual(pick.call_args.args[1], "Choose a disc image")
            self.assertIn("*.wbfs *.iso *.rvz", pick.call_args.args[3])
        paths = w.image.text(), w.out.text()
        QTest.mouseClick(w.language, Qt.MouseButton.LeftButton, pos=w.language.tabRect(1).center())
        self.assertEqual(w.windowTitle(), "KEY-Recomp 安装程序")
        self.assertEqual(w.action.text(), "开始安装")
        self.assertEqual((w.image.text(), w.out.text()), paths)
        with patch.object(app.QFileDialog, "getExistingDirectory", return_value="") as pick:
            w.choose_folder()
            self.assertEqual(pick.call_args.args[1], "选择安装位置")

    def test_switch_during_progress(self):
        w = self.window
        w.stage(3)
        self.assertEqual(w.bar.busy.state(), w.bar.busy.State.Running)
        w.on_output("[42/100] Building CXX")
        self.assertEqual(w.bar.busy.state(), w.bar.busy.State.Stopped)
        w.toggle_log()
        for language, title, detail in [(1, "编译游戏", "收起日志"), (0, "Compiling", "Hide log")]:
            w.language.setCurrentIndex(language)
            self.assertIn(title, w.status.text())
            self.assertTrue(w.status.text().startswith(f"3/{len(msg.STEPS)}"))
            self.assertIn("42 / 100", w.status.text())
            self.assertEqual((w.bar.value(), w.bar.maximum()), (42, 100))
            self.assertEqual(w.steps[2].active, 3)
            self.assertEqual(w.steps[2].text(), msg.STEPS[2][language])
            self.assertEqual(w.detail.text(), detail)
            self.assertIn(msg.STEPS[2][language], w.log.toPlainText())
            self.assertIn("[42/100] Building CXX", w.log.toPlainText())

    def test_invalid_input_and_retry(self):
        w = self.window
        with (patch.object(w, "show_message") as warning, patch.object(shortcut, "create") as create):
            for language, error, button in [(0, "Choose a US", "Try again"), (1, "请选择美版", "重新安装")]:
                w.language.setCurrentIndex(language)
                w.action.click()
                self.assertTrue(w.worker.wait(5000))
                self.qt.processEvents()
                self.assertIn(error, warning.call_args.args[1])
                self.assertIn(error, w.log.toPlainText())
                self.assertEqual(w.action.text(), button)
                self.assertFalse(w.action.danger)
                self.assertTrue(w.inputs.isEnabled())
            create.assert_not_called()

    def test_stop_and_restart(self):
        w = self.window
        image = self.desktop / "fixture.wbfs"
        image.write_bytes(b"WBFSsynthetic")
        w.image.setText(str(image))
        with (patch.object(pipeline, "prepare", slow_build),
              patch.object(pipeline, "tool_cache", return_value=self.desktop / "tools/cache"),
              patch.object(shortcut, "create") as create, patch.object(w, "show_message") as warning):
            action = w.action
            action.click()
            self.assertEqual(action.text(), "Stop")
            self.assertTrue(action.danger)
            w.language.setCurrentIndex(1)
            self.assertEqual(action.text(), "停止")
            for _ in range(100):
                if w.active == 3:
                    break
                QTest.qWait(50)
            reached_compile = w.active == 3
            action.click()
            self.assertFalse(action.isEnabled())
            self.assertEqual(action.text(), msg.STOPPING.zh)
            w.on_output("[2/3] Queued progress")
            self.assertEqual(w.status.text(), msg.STOPPING.zh)
            self.assertTrue(w.worker.wait(5000))
            self.qt.processEvents()
            self.assertTrue(reached_compile)
            self.assertFalse((Path(w.out.text()) / ".key-setup").exists())
            self.assertFalse(action.danger)
            self.assertTrue(action.isEnabled())
            self.assertEqual(w.status.text(), msg.STOPPED.zh)
            self.assertTrue(w.inputs.isEnabled())
            self.assertEqual(w.action.text(), msg.INSTALL.zh)
            self.assertIn(msg.STOPPED.zh, w.log.toPlainText())
            create.assert_not_called()
            warning.assert_not_called()

        w.desktop_shortcut.setChecked(False)
        with patch.object(pipeline, "install") as retry:
            w.action.click()
            self.assertTrue(w.worker.wait(5000))
            self.qt.processEvents()
            retry.assert_called_once()
        self.assertEqual(w.action.text(), msg.PLAY.zh)

    def test_finalizing_disables_stop(self):
        w = self.window
        with patch.object(app.Worker, "start"):
            w.action.click()
            w.worker.task.commit()
            w.language.setCurrentIndex(1)
            self.assertFalse(w.action.isEnabled())
            self.assertFalse(w.action.danger)
            self.assertEqual(w.action.text(), msg.INSTALLING.zh)
            self.assertEqual(w.status.text(), msg.FINALIZING.zh)
            w.action.click()
            w.done()
            self.assertTrue(w.action.isEnabled())
            self.assertEqual(w.action.text(), msg.PLAY.zh)

    def test_worker_log_and_completion(self):
        def install(image, out, status, log, *, auto_clean, task):
            self.assertFalse(auto_clean)
            out.mkdir()
            (out / pipeline.GAME).write_bytes(b"synthetic game")
            status(2)
            pipeline.build.report(Message("Tool download", "工具下载"), Message("Downloading", "正在下载"))
            log("[5/5] Linking")

        w = self.window
        self.assertTrue(w.auto_clean.isChecked())
        self.assertTrue(w.desktop_shortcut.isChecked())
        w.auto_clean.setChecked(False)
        with patch.object(pipeline, "install", side_effect=install):
            w.action.click()
            self.assertFalse(w.clean.isEnabled())
            self.assertTrue(w.worker.wait(5000))
            self.qt.processEvents()
        self.assertEqual(w.action.text(), "Play")
        link = self.desktop / "KEY.lnk"
        exe = Path(w.out.text()) / pipeline.GAME
        self.assertEqual(Path(QFile(link.as_posix()).symLinkTarget()), exe)
        self.assertIn("KEY.lnk", w.log.toPlainText())
        before = link.read_bytes()
        self.assertEqual(shortcut.create(exe), link)
        self.assertEqual(link.read_bytes(), before)
        self.assertIn("Tool download", w.log.toPlainText())
        w.language.setCurrentIndex(1)
        self.assertIn("工具下载", w.log.toPlainText())
        self.assertNotIn("Tool download", w.log.toPlainText())
        self.assertEqual(w.open.text(), "打开目录")
        self.assertEqual(w.action.text(), "启动游戏")
        self.assertEqual(w.desktop_shortcut.text(), "创建桌面快捷方式")
        self.assertTrue(all(label.active > label.number for label in w.steps))
        self.assertTrue(w.clean.isEnabled())
        self.assertFalse(w.auto_clean.isChecked())

    def test_wide_layout_and_log_toggle(self):
        w = self.window
        w.setAttribute(Qt.WidgetAttribute.WA_DontShowOnScreen)
        w.resize(2560, 1387)
        w.showMaximized()
        self.addCleanup(w.hide)
        self.qt.processEvents()
        size = w.size()
        self.assertLess(w.content.width(), w.width())
        self.assertLess(w.content.height(), w.height())
        self.assertLessEqual(abs(w.content.geometry().center().x() - w.rect().center().x()), 1)
        self.assertLessEqual(abs(w.content.geometry().center().y() - w.rect().center().y()), 1)
        for language in (0, 1):
            w.language.setCurrentIndex(language)
            w.stage(3)
            for visible in (True, False):
                w.detail.click()
                self.qt.processEvents()
                self.assertTrue(w.isMaximized())
                self.assertEqual(w.size(), size)
                self.assertEqual(w.log.isVisible(), visible)
                if visible:
                    self.assertGreater(w.log.height(), w.inputs.height())
                for card in w.findChildren(Card):
                    self.assertLess(abs(card.heading.geometry().center().y() - 27), 4)
                self.assertLess(w.inputs.height(), 400)
        w.showNormal()
        self.assertFalse(w.isMaximized())

    def test_drag_log_scrollbar(self):
        w = self.window
        w.setAttribute(Qt.WidgetAttribute.WA_DontShowOnScreen)
        w.show()
        self.addCleanup(w.hide)
        w.detail.click()
        for i in range(100):
            w.append(f"Line {i}")
        self.qt.processEvents()
        bar = w.log.verticalScrollBar()
        self.assertIsInstance(bar, YarnScrollBar)
        self.assertTrue(bar.isVisible())
        bar.setValue(bar.maximum())
        x = bar.width() // 2
        QTest.mousePress(bar, Qt.MouseButton.LeftButton, pos=QPoint(x, bar.height() - 10))
        self.assertTrue(bar.isSliderDown())
        QTest.mouseMove(bar, QPoint(x, 1))
        QTest.mouseRelease(bar, Qt.MouseButton.LeftButton, pos=QPoint(x, 1))
        self.assertEqual(bar.value(), 0)

    def test_copy_visible_log(self):
        w = self.window
        w.setAttribute(Qt.WidgetAttribute.WA_DontShowOnScreen)
        w.show()
        self.addCleanup(w.hide)
        self.qt.processEvents()
        size = w.size()
        w.detail.click()
        self.assertTrue(w.copy_button.isVisible())
        self.assertFalse(w.copy_button.isEnabled())
        w.stage(2)
        for i in range(100):
            w.append(f"Line {i}: 测试")
        w.log.moveCursor(QTextCursor.MoveOperation.Start)
        self.assertTrue(w.log.find("Line 42"))
        selection = w.log.textCursor().selectedText()
        self.assertEqual(selection, "Line 42")
        position = w.log.verticalScrollBar().value()
        with patch.object(app.QApplication, "clipboard") as clipboard:
            w.copy_button.click()
            clipboard.return_value.setText.assert_called_once_with(w.log.toPlainText())
            self.assertEqual(w.log.textCursor().selectedText(), selection)
            self.assertEqual(w.log.verticalScrollBar().value(), position)
            self.assertEqual(w.copy_button.text(), "Copied")
            w.language.setCurrentIndex(1)
            self.assertEqual(w.copy_button.text(), "已复制")
            w.copy_button.click()
            clipboard.return_value.setText.assert_called_with(w.log.toPlainText())
            self.assertIn("准备编译工具", w.log.toPlainText())
        w.log.clear()
        self.assertFalse(w.copy_button.isEnabled())
        self.assertEqual(w.copy_button.text(), "复制日志")
        w.detail.click()
        self.qt.processEvents()
        self.assertFalse(w.copy_button.isVisible())
        self.assertEqual(w.size(), size)

    def test_shortcut_opt_out(self):
        w = self.window
        w.desktop_shortcut.click()
        w.language.setCurrentIndex(1)
        self.assertFalse(w.desktop_shortcut.isChecked())
        with patch.object(pipeline, "install"), patch.object(shortcut, "create") as create:
            w.action.click()
            self.assertTrue(w.worker.wait(5000))
            self.qt.processEvents()
            create.assert_not_called()
        self.assertEqual(w.action.text(), msg.PLAY.zh)

    def test_unrelated_shortcut_is_preserved(self):
        w = self.window
        exe = Path(w.out.text()) / pipeline.GAME
        exe.parent.mkdir()
        exe.write_bytes(b"synthetic game")
        link = self.desktop / "KEY.lnk"
        link.write_bytes(b"unrelated")
        with patch.object(pipeline, "install"):
            w.action.click()
            self.assertTrue(w.worker.wait(5000))
            self.qt.processEvents()
        self.assertEqual(link.read_bytes(), b"unrelated")
        self.assertEqual(w.action.text(), msg.PLAY.en)
        self.assertIn("unchanged", w.status.text())

    def test_shortcut_failure_does_not_fail_installation(self):
        w = self.window
        with patch.object(pipeline, "install"), patch.object(shortcut, "create", side_effect=PermissionError("denied")):
            w.action.click()
            self.assertTrue(w.worker.wait(5000))
            self.qt.processEvents()
        self.assertEqual(w.action.text(), msg.PLAY.en)
        self.assertEqual(w.status.text(), msg.SHORTCUT_FAILED.en)
        w.language.setCurrentIndex(1)
        self.assertEqual(w.status.text(), msg.SHORTCUT_FAILED.zh)
        self.assertIn("denied", w.log.toPlainText())

    def test_cleanup_checkbox_click_and_keyboard(self):
        w = self.window
        w.grab()
        box = w.auto_clean
        self.assertTrue(box.isChecked())
        QTest.mouseClick(box, Qt.MouseButton.LeftButton, pos=box.rect().center())
        self.assertFalse(box.isChecked())
        w.language.setCurrentIndex(1)
        self.assertEqual(box.text(), msg.AUTO_CLEAN.zh)
        self.assertFalse(box.isChecked())
        QTest.keyClick(box, Qt.Key.Key_Space)
        self.assertTrue(box.isChecked())

    def test_manual_cleanup_without_image(self):
        w = self.window
        self.assertEqual(w.clean.text(), "Clean build files")
        w.language.setCurrentIndex(1)
        self.assertEqual(w.clean.text(), "清理编译文件")
        with (patch.object(pipeline, "cleanup_target", return_value="D:/Games/KEY/.key-setup"),
              patch.object(w, "show_message", side_effect=[False, True]) as confirm,
              patch.object(pipeline, "clean_build_files") as clean):
            w.clean.click()
            clean.assert_not_called()
            self.assertIn(".key-setup", confirm.call_args.args[1].zh)
            self.assertEqual(confirm.call_args.kwargs["confirm"], msg.DELETE)
            w.clean.click()
            self.assertTrue(w.cleaner.wait(5000))
            self.qt.processEvents()
            clean.assert_called_once_with(app.Path(w.out.text()))
        self.assertTrue(w.inputs.isEnabled())
        self.assertEqual(w.action.text(), "开始安装")
        self.assertEqual(w.status.text(), msg.CLEANED.zh)

    def test_message_dialog(self):
        w = self.window
        for language in (0, 1):
            w.language.setCurrentIndex(language)
            message = msg.CLEAN_CONFIRM.format(path="D:/Games/KEY/.key-setup")
            dialog = MessageDialog(w, msg.CLEAN, message, msg.DELETE)
            dialog.setAttribute(Qt.WidgetAttribute.WA_DontShowOnScreen)
            dialog.show()
            self.qt.processEvents()
            self.assertEqual(dialog.findChild(Card).heading.text(), msg.CLEAN[language])
            body = dialog.findChild(QTextEdit)
            self.assertEqual(body.toPlainText(), message[language])
            self.assertEqual(body.verticalScrollBar().maximum(), 0)
            cancel, delete = dialog.findChildren(FabricButton)
            self.assertEqual(cancel.text(), msg.CANCEL[language])
            self.assertEqual(delete.text(), msg.DELETE[language])
            self.assertEqual(cancel.size(), delete.size())
            self.assertTrue(cancel.isDefault())
            QTest.keyClick(dialog, Qt.Key.Key_Return)
            self.assertFalse(dialog.isVisible())
            self.assertEqual(dialog.result(), QDialog.DialogCode.Rejected)
            dialog.show()
            delete.click()
            self.assertEqual(dialog.result(), QDialog.DialogCode.Accepted)

            error = "<b>error</b> " + "x" * 1000
            warning = MessageDialog(w, msg.SETUP_FAILED, error)
            warning.grab()
            body = warning.findChild(QTextEdit)
            self.assertEqual(body.toPlainText(), error)
            self.assertIsInstance(body.verticalScrollBar(), YarnScrollBar)
            self.assertEqual(body.horizontalScrollBar().maximum(), 0)
            self.assertGreater(body.verticalScrollBar().maximum(), 0)
            ok = warning.findChild(FabricButton)
            self.assertEqual(ok.text(), msg.OK[language])
            self.assertEqual(ok.size(), cancel.size())


if __name__ == "__main__":
    unittest.main()
