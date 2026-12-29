# SPDX-License-Identifier: GPL-3.0-only
import hashlib
from io import BytesIO
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
from zipfile import ZipFile

import build
import package


def digest(data):
    return hashlib.sha256(data).hexdigest()


# files/a/b and files/c exercise entering and leaving a directory.
FST = (struct.pack(">12I", 0x1000000, 0, 4, 0x1000000, 0, 3, 2, 0, 1, 4, 0, 2)
       + b"a\0b\0c\0")
MAPPING = b"80004000 first\n800040AC second\n"
IMAGES = {
    ".WBFS": b"WBFSsynthetic",
    ".Iso": b"RK5E01".ljust(24, b"\0") + b"\x5d\x1c\x9e\xa3",
    ".RVZ": b"RVZ\x01synthetic",
}
DLSS = {name: b"synthetic:" + name.encode() for name in build.PACKAGES["streamline"]["runtime"]}


def runtime_files(directory):
    directory.mkdir(parents=True, exist_ok=True)
    for name, content in DLSS.items():
        (directory / name).write_bytes(content)


def streamline_pin():
    return dict(build.PACKAGES["streamline"], runtime={name: digest(content) for name, content in DLSS.items()})


def export(data):
    (data / "sys").mkdir(parents=True)
    (data / "files/a").mkdir(parents=True)
    (data / "sys/boot.bin").write_bytes(b"RK5E01".ljust(0x440, b"\0"))
    (data / "sys/fst.bin").write_bytes(FST)
    (data / "sys/main.dol").write_bytes(b"dol")
    (data / "files/a/b").write_bytes(b"b")
    (data / "files/c").write_bytes(b"cc")
    for name in ("sys/bi2.bin", "sys/apploader.img", "ticket.bin", "tmd.bin"):
        (data / name).write_bytes(b"x")


@patch.multiple(build, DOL_HASH=digest(b"dol"), FST_HASH=digest(FST), MAP_HASH=digest(MAPPING))
class BuildTests(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.local = self.root / "local"
        self.local.mkdir()
        self.mapping = self.root / "prebuilt/RK5E01-functions.txt"
        self.mapping.parent.mkdir()
        self.mapping.write_bytes(MAPPING)
        self.data = self.root / "disc/DATA"
        self.image = self.root / "测试 game.WBFS"
        self.image.write_bytes(IMAGES[".WBFS"])

    def test_reject_invalid_images_before_downloading(self):
        with patch.object(build, "tool") as tool:
            for suffix, data in [(".iso", IMAGES[".WBFS"]), (".iso", b"RK5E01"), (".rvz", b"RVZ\0"),
                                 (".wbfs", IMAGES[".RVZ"]), (".zip", IMAGES[".WBFS"])]:
                with self.subTest(suffix=suffix, data=data):
                    image = self.image.with_suffix(suffix)
                    image.write_bytes(data)
                    with self.assertRaises(ValueError):
                        build.prepare_disc(self.root, image)
            tool.assert_not_called()
        self.assertFalse(self.data.exists())

    def test_first_build_and_reuse(self):
        def run(command, **kwargs):
            self.assertTrue(kwargs["check"])
            if command[1] == "extract":
                self.assertEqual(command[2:5], ["-i", self.image.resolve(), "-o"])
                self.assertIn("-g", command)
                export(Path(command[5]) / "DATA")
            else:
                self.assertEqual(command[1:], ["--workflow", "--preset", "game"])
                self.assertEqual(kwargs["cwd"], self.root)

        with (patch.object(build, "ROOT", self.root),
              patch.object(build, "tool", side_effect=lambda name, local: local / name),
              patch.object(build, "download") as fetch,
              patch.object(subprocess, "run", side_effect=run) as process):
            with patch("sys.argv", ["build.py", str(self.image)]):
                build.main()
            self.assertFalse((self.local / self.mapping.name).exists())
            with patch("sys.argv", ["build.py", "--prepare-only"]):
                build.main()
            self.assertEqual(process.call_count, 2)
            fetch.assert_not_called()

    def test_failed_export_is_not_published(self):
        def partial(command, **kwargs):
            data = Path(command[5]) / "DATA"
            export(data)
            (data / "files/c").write_bytes(b"c")

        with (patch.object(build, "tool", return_value="DolphinTool.exe"),
              patch.object(subprocess, "run", side_effect=partial),
              self.assertRaisesRegex(ValueError, "资源")):
            build.prepare_disc(self.root, self.image)
        self.assertEqual(list(self.data.parent.iterdir()), [])

    def test_reject_wrong_revision_and_damaged_files(self):
        export(self.data)
        cases = {
            "sys/boot.bin": b"RK5E01\0\1".ljust(0x440, b"\0"),
            "sys/main.dol": b"other",
            "sys/fst.bin": b"other",
            "files/a/b": b"",
            "ticket.bin": None,
        }
        for name, replacement in cases.items():
            with self.subTest(name=name):
                path = self.data / name
                original = path.read_bytes()
                if replacement is None:
                    path.unlink()
                else:
                    path.write_bytes(replacement)
                with self.assertRaises(ValueError):
                    build.validate_disc(self.data)
                path.write_bytes(original)

    def test_failed_build_does_not_launch_game(self):
        export(self.data)
        with (patch.object(build, "ROOT", self.root), patch("sys.argv", ["build.py", "--run"]),
              patch.object(build, "build_environment", return_value=("cmake", {})),
              patch.object(subprocess, "run", side_effect=subprocess.CalledProcessError(1, ["cmake"])) as run,
              self.assertRaises(subprocess.CalledProcessError)):
            build.main()
        run.assert_called_once()

    def test_existing_inputs_are_protected(self):
        export(self.data)
        with self.assertRaisesRegex(ValueError, "已存在"):
            build.prepare_disc(self.root, self.image)
        build.validate_disc(self.data)

    def test_package_runtime_files(self):
        export(self.data)
        game = self.root / "build/rk5/key_recomp.exe"
        game.parent.mkdir(parents=True)
        game.write_bytes(b"game")
        expected = {"key_recomp.exe": b"game"}
        expected.update({path.relative_to(self.root).as_posix(): path.read_bytes()
                         for path in self.data.rglob("*") if path.is_file()})
        for name in ("disc/DATA/files/a/extra", "local/settings.json", "saves/RK5E01/sram.bin",
                     "captures/boot.bmp", "build/rk5/build.ninja"):
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"private")
        with patch.object(subprocess, "check_output", return_value="012abcde" * 5 + "\n") as git:
            archive = package.package(self.root)
        git.assert_called_once_with(["git", "rev-parse", "--verify", "HEAD"], cwd=self.root, text=True)
        self.assertEqual(archive, self.root / "build/key_recomp-012ab.zip")
        with ZipFile(archive) as result:
            self.assertCountEqual(result.namelist(), expected.keys())
            for name, content in expected.items():
                self.assertEqual(result.read(name), content)

    def test_package_failure_preserves_previous_zip(self):
        with self.assertRaisesRegex(ValueError, "key_recomp.exe"):
            package.package(self.root)
        game = self.root / "build/rk5/key_recomp.exe"
        game.parent.mkdir(parents=True)
        game.write_bytes(b"game")
        archive = self.root / "build/key_recomp-aaaaa.zip"
        archive.write_bytes(b"previous")
        with patch.object(subprocess, "check_output", return_value="a" * 40):
            with self.assertRaisesRegex(ValueError, "光盘"):
                package.package(self.root)
            export(self.data)
            with patch.object(ZipFile, "write", side_effect=OSError), self.assertRaises(OSError):
                package.package(self.root)
        self.assertEqual(archive.read_bytes(), b"previous")
        self.assertCountEqual(archive.parent.iterdir(), [archive, game.parent])

    def test_package_streamline_release_only(self):
        export(self.data)
        binary = self.root / "build/rk5"
        runtime_files(binary / "dlss")
        (binary / "key_recomp.exe").write_bytes(b"game")
        (binary / "dlss/debug.dll").write_bytes(b"unlisted")
        cache = binary / "CMakeCache.txt"
        with patch.dict(build.PACKAGES, streamline=streamline_pin()):
            for enabled in (None, True, False):
                if enabled is not None:
                    cache.write_text("GX_STREAMLINE_SDK:PATH=" + ("C:/SDK" if enabled else ""))
                with ZipFile(package.package(self.root, "12345")) as archive:
                    actual = {name[5:]: archive.read(name) for name in archive.namelist() if name.startswith("dlss/")}
                self.assertEqual(actual, {} if enabled is False else DLSS)

    def test_missing_or_damaged_runtime_keeps_previous_package(self):
        export(self.data)
        binary = self.root / "build/rk5"
        binary.mkdir(parents=True)
        (binary / "key_recomp.exe").write_bytes(b"game")
        (binary / "CMakeCache.txt").write_text("GX_STREAMLINE_SDK:PATH=C:/SDK")
        archive = self.root / "build/key_recomp-12345.zip"
        archive.write_bytes(b"previous")
        with patch.dict(build.PACKAGES, streamline=streamline_pin()):
            with self.assertRaisesRegex(ValueError, "DLSS"):
                package.package(self.root, "12345")
            for name in DLSS:
                runtime_files(binary / "dlss")
                path = binary / "dlss" / name
                path.unlink()
                with self.assertRaisesRegex(ValueError, name):
                    package.package(self.root, "12345")
                path.write_bytes(b"tampered")
                with self.assertRaisesRegex(ValueError, name):
                    package.package(self.root, "12345")
        self.assertEqual(archive.read_bytes(), b"previous")

    def test_prebuilt_map_is_required_and_read_only(self):
        (self.local / self.mapping.name).write_bytes(MAPPING)
        self.mapping.write_bytes(MAPPING.replace(b"\n", b"\r\n"))
        build.validate_map(self.root)
        self.mapping.write_bytes(b"custom")
        with self.assertRaises(ValueError):
            build.validate_map(self.root)
        self.assertEqual(self.mapping.read_bytes(), b"custom")
        self.mapping.unlink()
        with self.assertRaises(ValueError):
            build.validate_map(self.root)

    def test_checked_tool_install_and_reuse(self):
        archive = BytesIO()
        with ZipFile(archive, "w") as package:
            package.writestr("wrapper/ninja.exe", b"tool")
        pin = dict(build.PACKAGES["ninja"], sha256=digest(archive.getvalue()))
        with (patch.dict(build.PACKAGES, ninja=pin), patch("shutil.which", return_value=None),
              patch.object(build, "urlopen", side_effect=[BytesIO(b"broken"), archive]) as fetch):
            with self.assertRaisesRegex(ValueError, "校验失败"):
                build.tool("ninja", self.local)
            self.assertFalse((self.local / "ninja").exists())
            archive.seek(0)
            exe = build.tool("ninja", self.local)
            self.assertEqual(exe.read_bytes(), b"tool")
            self.assertEqual(build.tool("ninja", self.local), exe)
            self.assertEqual(fetch.call_count, 2)


if __name__ == "__main__":
    unittest.main()
