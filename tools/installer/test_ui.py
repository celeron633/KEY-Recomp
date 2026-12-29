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
        def install(image, out, status, log):
            status(2)
            pipeline.build.report(Message("Tool download", "工具下载"), Message("Downloading", "正在下载"))
            log("[5/5] Linking")

        w = self.window
        with patch.object(pipeline, "install", side_effect=install):
            w.start()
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


if __name__ == "__main__":
    unittest.main()
