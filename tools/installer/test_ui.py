# SPDX-License-Identifier: GPL-3.0-only
"""Test the installer UI without displaying windows or running a game build."""

import unittest
from unittest.mock import patch

from PyQt6.QtCore import Qt
from PyQt6.QtTest import QTest

import app
import pipeline
import setup_messages as msg
from build_messages import Message


class LanguageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.qt = app.QApplication([])
        cls.qt.setStyle("Fusion")

    def setUp(self):
        self.window = app.Window()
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
        w.on_output("[42/100] Building CXX")
        w.toggle_log()
        for language, title, detail in [(1, "编译游戏", "收起日志"), (0, "Compiling", "Hide log")]:
            w.language.setCurrentIndex(language)
            self.assertIn(title, w.status.text())
            self.assertTrue(w.status.text().startswith(f"3/{len(msg.STEPS)}"))
            self.assertIn("42 / 100", w.status.text())
            self.assertEqual((w.bar.value(), w.bar.maximum()), (42, 100))
            self.assertTrue(w.steps[2].text().startswith("●"))
            self.assertEqual(w.detail.text(), detail)
            self.assertIn(msg.STEPS[2][language], w.log.toPlainText())
            self.assertIn("[42/100] Building CXX", w.log.toPlainText())

    def test_invalid_input_and_retry(self):
        w = self.window
        with patch.object(app.QMessageBox, "warning") as warning:
            for language, error, button in [(0, "Choose a US", "Try again"), (1, "请选择美版", "重新安装")]:
                w.language.setCurrentIndex(language)
                w.start()
                self.assertTrue(w.worker.wait(5000))
                self.qt.processEvents()
                self.assertIn(error, warning.call_args.args[2])
                self.assertIn(error, w.log.toPlainText())
                self.assertEqual(w.action.text(), button)
                self.assertTrue(w.inputs.isEnabled())

    def test_worker_log_and_completion(self):
        def install(image, out, status, log, *, auto_clean):
            self.assertFalse(auto_clean)
            status(2)
            pipeline.build.report(Message("Tool download", "工具下载"), Message("Downloading", "正在下载"))
            log("[5/5] Linking")

        w = self.window
        self.assertTrue(w.auto_clean.isChecked())
        w.auto_clean.setChecked(False)
        with patch.object(pipeline, "install", side_effect=install):
            w.start()
            self.assertFalse(w.clean.isEnabled())
            self.assertTrue(w.worker.wait(5000))
            self.qt.processEvents()
        self.assertEqual(w.action.text(), "Play")
        self.assertIn("Tool download", w.log.toPlainText())
        w.language.setCurrentIndex(1)
        self.assertIn("工具下载", w.log.toPlainText())
        self.assertNotIn("Tool download", w.log.toPlainText())
        self.assertEqual(w.open.text(), "打开目录")
        self.assertEqual(w.action.text(), "启动游戏")
        self.assertTrue(all(label.text().startswith("✓") for label in w.steps))
        self.assertTrue(w.clean.isEnabled())
        self.assertFalse(w.auto_clean.isChecked())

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
        answers = [app.QMessageBox.StandardButton.No, app.QMessageBox.StandardButton.Yes]
        with (patch.object(pipeline, "cleanup_target", return_value="D:/Games/KEY/.key-setup"),
              patch.object(app.QMessageBox, "question", side_effect=answers) as confirm,
              patch.object(pipeline, "clean_build_files") as clean):
            w.clean.click()
            clean.assert_not_called()
            self.assertIn(".key-setup", confirm.call_args.args[2])
            w.clean.click()
            self.assertTrue(w.cleaner.wait(5000))
            self.qt.processEvents()
            clean.assert_called_once_with(app.Path(w.out.text()))
        self.assertTrue(w.inputs.isEnabled())
        self.assertEqual(w.action.text(), "开始安装")
        self.assertEqual(w.status.text(), msg.CLEANED.zh)


if __name__ == "__main__":
    unittest.main()
