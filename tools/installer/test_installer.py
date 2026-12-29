# SPDX-License-Identifier: GPL-3.0-only
"""Windows-only installation and upgrade tests. No disc image, SDK, Qt or network required."""

from io import BytesIO
from pathlib import Path
from string import Formatter
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
from zipfile import ZipFile

import pipeline
import build_messages
import setup_messages
from pipeline import build, GAME
from build_task import BuildTask, Stopped
from test_build import digest, export, runtime_files, streamline_pin, DLSS, FST, IMAGES, MAPPING


def slow_build(image, work, cache, downloads, status, log):
    (downloads / "partial").write_bytes(b"incomplete")
    # Simulate a silent compiler child holding an output file open.
    code = "import time; f=open('busy.obj', 'wb'); print('ready', flush=True); time.sleep(20)"
    with subprocess.Popen([sys.executable, "-c", code], cwd=work, stdout=subprocess.PIPE,
                          creationflags=build.NO_WINDOW) as child:
        if child.stdout.readline().strip() != b"ready":
            raise RuntimeError("Could not start fixture")
        status(3)
        child.wait()


def staged_build(image, work, cache, downloads, status, log):
    stage = work / "stage"
    export(stage / "disc/DATA")
    (stage / GAME).write_bytes(b"updated")
    runtime_files(stage / "dlss")
    status(5)
    log("staged")


class MessageTests(unittest.TestCase):
    def test_translations_have_matching_named_fields(self):
        def fields(text):
            return {name for _, name, _, _ in Formatter().parse(text) if name is not None}

        for catalog in (build_messages, setup_messages):
            for name, value in vars(catalog).items():
                if not name.isupper():
                    continue
                messages = (value,) if isinstance(value, build_messages.Message) else value
                for message in messages:
                    with self.subTest(catalog=catalog.__name__, name=name, message=message):
                        self.assertIsInstance(message, build_messages.Message)
                        self.assertTrue(message.en.strip() and message.zh.strip())
                        keys = fields(message.en)
                        self.assertEqual(keys, fields(message.zh))
                        self.assertTrue(all(key.isidentifier() for key in keys))
                        message.format(**dict.fromkeys(keys, "test"))

    def test_nested_messages_keep_each_language_and_literal_paths(self):
        image = Path("游戏 {demo}.iso")
        step = build_messages.EXTRACT.format(image=image)
        stage = setup_messages.STAGE.format(number=1, count=5, step=step)
        self.assertEqual(stage.en, f"1/5   Extracting {image}")
        self.assertEqual(stage.zh, f"1/5   解包 {image}")
        self.assertEqual(str(stage), stage.zh)


@patch.multiple(build, DOL_HASH=digest(b"dol"), FST_HASH=digest(FST), MAP_HASH=digest(MAPPING))
class InstallerTests(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.image = self.root / "自己的 光盘.WBFS"
        self.image.write_bytes(IMAGES[".WBFS"])
        self.out = self.root / "中文 game's folder"
        self.cache = self.root / "cache/tools"
        sdk = BytesIO()
        with ZipFile(sdk, "w") as archive:
            for name, data in DLSS.items():
                archive.writestr("license.txt" if name == "streamline.license.txt" else "bin/x64/" + name, data)
            for name in ("sl.h", "sl_dlss.h", "sl_security.h", "sl_core_api.h"):
                archive.writestr("include/" + name, b"header")
            archive.writestr("bin/x64/development/sl.dlss.dll", b"debug")
            archive.writestr("bin/x64/unrelated.dll", b"extra")
        self.sdk = sdk.getvalue()
        pin = dict(streamline_pin(), sha256=digest(self.sdk))
        source = self.root / "source.zip"
        with ZipFile(source, "w") as archive:
            archive.comment = b"abcde" * 8
            archive.writestr("CMakePresets.json", b"{}")
            archive.writestr("prebuilt/RK5E01-functions.txt", MAPPING)
            archive.writestr(pipeline.TRANSLATOR, b"translator")
        for mock in (patch.object(pipeline, "BUNDLE", source),
                     patch.object(pipeline, "tool_cache", return_value=self.cache),
                     patch.dict(build.PACKAGES, streamline=pin),
                     patch.object(build, "urlopen", side_effect=lambda *a, **kw: BytesIO(self.sdk)),
                     patch.object(build, "tool", side_effect=self.fake_tool)):
            mock.start()
            self.addCleanup(mock.stop)

    def fake_tool(self, name, local):
        self.assertEqual(local, self.cache)
        self.assertIn(name, {"cmake", "ninja", "llvm-mingw", "dolphin"})
        return local / name

    def install(self, binary=b"game", *, auto_clean=True):
        def extract(command, **kwargs):
            self.assertEqual(command[1:4], ["extract", "-i", self.image.resolve()])
            export(Path(command[5]) / "DATA")

        def compile_game(root, cmake, env, log):
            self.assertEqual(Path(env["KEY_TRANSLATOR"]).read_bytes(), b"translator")
            sdk = Path(env["GX_STREAMLINE_SDK"])
            self.assertTrue((sdk / "include/sl_core_api.h").is_file())
            self.assertFalse((sdk / "bin/x64/development").exists())
            self.assertFalse((sdk / "bin/x64/unrelated.dll").exists())
            game = root / "build/rk5" / GAME
            game.parent.mkdir(parents=True)
            game.write_bytes(binary)
            runtime_files(game.parent / "dlss")

        stages = []
        with (patch.object(subprocess, "run", side_effect=extract),
              patch.object(subprocess, "check_output", side_effect=AssertionError("unexpected Git invocation")),
              patch.object(build, "compile_game", side_effect=compile_game)):
            pipeline.install(self.image, self.out, stages.append, print, auto_clean=auto_clean)
        self.assertEqual(stages, [1, 2, 3, 4, 5])
        self.assertEqual((self.out / ".key-setup").exists(), not auto_clean)
        self.assertFalse((self.out / ".key-setup.lock").exists())
        self.assertFalse((self.out / ".key-backup").exists())

    def test_keep_and_clean_build_files(self):
        self.install(auto_clean=False)
        work = self.out / ".key-setup"
        self.assertTrue((work / "build/key_recomp-abcde.zip").is_file())
        keep = [self.out / "saves/RK5E01/game.bin", self.out / "local/settings.json",
                self.out / "captures/frame.bmp", self.cache / "tool.exe"]
        for path in keep:
            path.parent.mkdir(exist_ok=True, parents=True)
            path.write_bytes(b"private")
        with self.assertRaises(ValueError):
            self.install()
        pipeline.clean_build_files(self.out)
        self.assertFalse(work.exists())
        self.assertEqual((self.out / GAME).read_bytes(), b"game")
        build.validate_disc(self.out / "disc/DATA")
        for path in keep:
            self.assertEqual(path.read_bytes(), b"private")
        self.install(b"updated")

    def test_stop_terminates_compiler_and_allows_retry(self):
        self.install()
        cached = {p.name: p.read_bytes() for p in self.cache.iterdir()}
        save = self.out / "saves/progress"
        save.parent.mkdir()
        save.write_bytes(b"private")
        task = BuildTask()
        stages = []

        def stop(step):
            stages.append(step)
            self.assertTrue(task.stop())

        with patch.object(pipeline, "prepare", slow_build), self.assertRaises(Stopped):
            pipeline.install(self.image, self.out, stop, print, task=task)
        self.assertEqual(stages, [3])
        self.assertFalse((self.out / ".key-setup").exists())
        self.assertFalse((self.out / ".key-setup.lock").exists())
        self.assertEqual({p.name: p.read_bytes() for p in self.cache.iterdir()}, cached)
        self.assertEqual((self.out / GAME).read_bytes(), b"game")
        self.assertEqual(save.read_bytes(), b"private")

        events = []
        retry = BuildTask(lambda: events.append(retry.stop()))
        with patch.object(pipeline, "prepare", staged_build):
            pipeline.install(self.image, self.out, events.append, events.append, task=retry)
        self.assertEqual(events, [5, "staged", False])
        self.assertEqual((self.out / GAME).read_bytes(), b"updated")
        self.assertEqual(save.read_bytes(), b"private")

    def test_stop_before_publish_keeps_old_files_and_respects_cleanup_option(self):
        self.install()
        task = BuildTask()
        validate = build.validate_disc

        def stop(data):
            files = validate(data)
            task.stop()
            return files

        with (patch.object(pipeline, "prepare", staged_build), patch.object(build, "validate_disc", side_effect=stop),
              self.assertRaises(Stopped)):
            pipeline.install(self.image, self.out, print, print, task=task, auto_clean=False)
        self.assertEqual((self.out / GAME).read_bytes(), b"game")
        self.assertFalse((self.out / ".key-backup").exists())
        self.assertTrue((self.out / ".key-setup/stage" / GAME).is_file())
        pipeline.clean_build_files(self.out)

    def test_cleanup_requires_inactive_recognized_workspace(self):
        self.out.mkdir()
        work = self.out / ".key-setup"
        with pipeline.build_workspace(self.out, False, print):
            with self.assertRaisesRegex(ValueError, "安装正在进行"):
                pipeline.clean_build_files(self.out)
            self.assertTrue(work.is_dir())
        for path in (self.out / ".key-backup", work / "personal.txt", work / "build/user.iso"):
            path.parent.mkdir(exist_ok=True)
            path.write_bytes(b"private")
            with self.assertRaises(ValueError):
                pipeline.clean_build_files(self.out)
            self.assertEqual(path.read_bytes(), b"private")
            path.unlink()
        (work / pipeline.MARKER).unlink()
        with self.assertRaises(ValueError):
            pipeline.clean_build_files(self.out)
        pipeline.unpack_source(work)
        pipeline.clean_build_files(self.out)
        self.assertFalse(work.exists())

    def test_cleanup_after_failure_and_locked_file(self):
        with self.assertRaisesRegex(ValueError, GAME):
            self.install(b"", auto_clean=False)
        work = self.out / ".key-setup"
        with (work / "build/rk5" / GAME).open("rb"), self.assertRaises(PermissionError):
            pipeline.clean_build_files(self.out)
        self.assertTrue((work / pipeline.MARKER).exists())
        pipeline.clean_build_files(self.out)
        self.assertFalse(work.exists())
        self.install()

    def test_cleanup_refuses_junctions(self):
        self.install(auto_clean=False)
        save = self.out / "saves/game.bin"
        save.parent.mkdir()
        save.write_bytes(b"private")
        subprocess.run(["powershell.exe", "-NoProfile", "-Command",
                        "New-Item -ItemType Junction -Path '.key-setup/build/link' -Target (Resolve-Path saves) | Out-Null"],
                       cwd=self.out, check=True)
        with self.assertRaisesRegex(ValueError, "链接"):
            pipeline.clean_build_files(self.out)
        self.assertEqual(save.read_bytes(), b"private")
        self.assertTrue((self.out / ".key-setup/build/rk5" / GAME).is_file())

    def test_install_each_image_format(self):
        for suffix, data in IMAGES.items():
            with self.subTest(suffix=suffix):
                self.image = self.image.with_suffix(suffix)
                self.image.write_bytes(data)
                self.install(binary=suffix.encode())
                self.assertEqual((self.out / GAME).read_bytes(), suffix.encode())
                self.assertEqual(self.image.read_bytes(), data)

    def test_install_and_upgrade(self):
        self.install()
        self.assertCountEqual([p.name for p in self.out.iterdir()], [GAME, "disc", "dlss"])
        self.assertEqual({p.name: p.read_bytes() for p in (self.out / "dlss").iterdir()}, DLSS)
        (self.out / "dlss/sl.common.dll").write_bytes(b"old")
        files = ["saves/RK5E01/sram.bin", "saves/RK5E01/sram.bin:meta", "local/settings.json",
                 "captures/boot.bmp", "disc/DATA/files/a/extra", "dlss/extra.txt"]
        for name in files:
            path = self.out / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"private")
        save = self.out / files[0]
        before = save.stat()
        (self.out / "disc/DATA/files/c").write_bytes(b"old")
        self.install(b"new game")
        self.assertEqual((self.out / GAME).read_bytes(), b"new game")
        self.assertEqual((self.out / "dlss/sl.common.dll").read_bytes(), DLSS["sl.common.dll"])
        self.assertEqual((self.out / "disc/DATA/files/c").read_bytes(), b"cc")
        self.assertEqual(self.image.read_bytes(), b"WBFSsynthetic")
        for name in files:
            self.assertEqual((self.out / name).read_bytes(), b"private")
        self.assertEqual(save.stat().st_ino, before.st_ino)
        self.assertEqual(save.stat().st_mtime_ns, before.st_mtime_ns)

    def test_sdk_download_is_verified_and_cache_is_checked_before_reuse(self):
        with patch.object(build, "urlopen", side_effect=[BytesIO(b"bad"), BytesIO(self.sdk),
                                                        BytesIO(self.sdk)]) as fetch:
            with self.assertRaisesRegex(ValueError, "校验失败"):
                self.install()
            self.assertFalse((self.out / GAME).exists())
            self.assertEqual(list(self.cache.iterdir()), [])
            self.install()
            self.install()
            self.assertEqual(fetch.call_count, 2)
            next(self.cache.glob("streamline-*.zip")).write_bytes(b"damaged cache")
            self.install()
            self.assertEqual(fetch.call_count, 3)

    def test_upgrade_legacy_and_rollback_locked_dll(self):
        export(self.out / "disc/DATA")
        (self.out / GAME).write_bytes(b"legacy")
        self.install()
        old = self.out / "dlss/sl.interposer.dll"
        old.write_bytes(b"old")
        with (self.out / "dlss/nvngx_dlss.dll").open("rb"), self.assertRaises(PermissionError):
            self.install(b"new")
        self.assertEqual(old.read_bytes(), b"old")
        self.assertEqual((self.out / GAME).read_bytes(), b"game")
        self.assertFalse((self.out / ".key-backup").exists())

    def test_bad_staged_runtime_cannot_replace_existing_game(self):
        self.install()

        def damaged(*args):
            staged_build(*args)
            (args[1] / "stage/dlss/sl.common.dll").write_bytes(b"invalid")

        with patch.object(pipeline, "prepare", damaged), self.assertRaisesRegex(ValueError, "sl.common.dll"):
            self.install(b"new")
        self.assertEqual((self.out / GAME).read_bytes(), b"game")
        self.assertEqual((self.out / "dlss/sl.common.dll").read_bytes(), DLSS["sl.common.dll"])

    def test_locked_resource_rolls_back_previous_version(self):
        self.install()
        (self.out / "dlss/sl.dlss.dll").write_bytes(b"previous runtime")
        original = self.out / "disc/DATA/files/a/b"
        original.write_bytes(b"old")
        with (self.out / "disc/DATA/files/c").open("rb"), self.assertRaises(PermissionError):
            self.install(b"new")
        self.assertEqual((self.out / GAME).read_bytes(), b"game")
        self.assertEqual(original.read_bytes(), b"old")
        self.assertEqual((self.out / "dlss/sl.dlss.dll").read_bytes(), b"previous runtime")
        self.assertFalse((self.out / ".key-setup").exists())
        self.assertFalse((self.out / ".key-backup").exists())

    def test_failed_package_does_not_touch_existing_install(self):
        self.install()
        with self.assertRaisesRegex(ValueError, GAME):
            self.install(b"")
        self.assertEqual((self.out / GAME).read_bytes(), b"game")
        self.assertFalse((self.out / ".key-setup").exists())

    def test_reject_unrelated_directory_and_interrupted_workspace(self):
        self.out.mkdir()
        for name in ("other.txt", ".key-setup", ".key-backup"):
            path = self.out / name
            path.write_bytes(b"private")
            with self.assertRaises(ValueError):
                self.install()
            self.assertEqual(path.read_bytes(), b"private")
            path.unlink()
        with self.assertRaises(ValueError):
            pipeline.check_destination(self.cache.parent, self.cache)
        self.image.write_bytes(b"other")
        with self.assertRaisesRegex(ValueError, "WBFS"):
            self.install()

    def test_reject_nested_junction_to_saves(self):
        self.install()
        protected = self.out / "saves"
        protected.mkdir()
        save = protected / "b"
        save.write_bytes(b"private")
        folder = self.out / "disc/DATA/files/a"
        folder.rename(folder.with_name("original"))
        subprocess.run(["powershell.exe", "-NoProfile", "-Command",
                        "New-Item -ItemType Junction -Path 'disc/DATA/files/a' -Target (Resolve-Path saves) | Out-Null"],
                       cwd=self.out, check=True)
        with self.assertRaisesRegex(ValueError, "链接"):
            self.install(b"new")
        self.assertEqual(save.read_bytes(), b"private")
        self.assertEqual((self.out / GAME).read_bytes(), b"game")

    def test_reject_unexpected_zip_paths(self):
        for name in ("saves/game", "disc/DATA/../../saves/game", "disc/DATA/a:stream", "dlss/extra.dll",
                     "dlss/development/sl.dlss.dll", "dlss/../sl.common.dll", "DLSS/sl.common.dll"):
            archive = self.root / "bad.zip"
            with ZipFile(archive, "w") as bundle:
                bundle.writestr(name, b"bad")
            with self.assertRaisesRegex(ValueError, "意外路径"):
                pipeline.extract_package(archive, self.root / "stage")
            self.assertFalse(self.out.exists())

    def test_missing_runtime_refused_before_extraction(self):
        archive = self.root / "incomplete.zip"
        with ZipFile(archive, "w") as bundle:
            bundle.writestr(GAME, b"game")
            for name, data in DLSS.items():
                if name != "sl.dlss.dll":
                    bundle.writestr("dlss/" + name, data)
        with self.assertRaisesRegex(ValueError, "sl.dlss.dll"):
            pipeline.extract_package(archive, self.root / "stage")
        self.assertFalse((self.root / "stage").exists())

    def test_reject_runtime_junction_before_replacing_game(self):
        export(self.out / "disc/DATA")
        (self.out / GAME).write_bytes(b"previous")
        protected = self.out / "saves"
        protected.mkdir()
        subprocess.run(["powershell.exe", "-NoProfile", "-Command",
                        "New-Item -ItemType Junction -Path 'dlss' -Target (Resolve-Path saves) | Out-Null"],
                       cwd=self.out, check=True)
        with self.assertRaisesRegex(ValueError, "链接"):
            self.install()
        self.assertFalse(list(protected.iterdir()))
        self.assertEqual((self.out / GAME).read_bytes(), b"previous")


if __name__ == "__main__":
    unittest.main()
