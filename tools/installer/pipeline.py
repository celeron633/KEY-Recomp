# SPDX-License-Identifier: GPL-3.0-only
"""Build from a private Wii disc image and install only the validated runtime package."""

import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

if not getattr(sys, "frozen", False):
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "build"))
import build
import package
from build import Message

GAME = "key_recomp.exe"
TRANSLATOR = "translator/Translator.Cli.exe"
BUNDLE = Path(__file__).with_name("source.zip")
STEPS = (
    Message("Extract and verify the disc", "解包并校验光盘"),
    Message("Set up build tools", "准备编译工具"),
    Message("Translate and compile the game", "翻译并编译游戏"),
    Message("Create the game package", "生成本地运行包"),
    Message("Verify and install the package", "校验并安装运行包"),
)


def tool_cache() -> Path:
    version = hashlib.sha256(json.dumps(build.PACKAGES, sort_keys=True).encode()).hexdigest()[:10]
    return Path(os.environ["LOCALAPPDATA"]) / "KEY-Recomp" / "tools" / version


def check_path(path: Path, directory: bool) -> None:
    try:
        info = path.lstat()
    except FileNotFoundError:
        return
    if (info.st_file_attributes & stat.FILE_ATTRIBUTE_REPARSE_POINT
            or not (stat.S_ISDIR if directory else stat.S_ISREG)(info.st_mode)):
        raise ValueError(Message(f"Check this path for a link or unexpected file type: {path}",
                                 f"目标类型不符或为链接，请检查 {path}"))


def check_destination(out: Path, cache: Path) -> None:
    if not out.is_absolute() or out == Path(out.anchor):
        raise ValueError(Message("Choose a game folder using its full path. Drive roots cannot be used.",
                                 "请选择独立的游戏文件夹，不能使用磁盘根目录。"))
    check_path(out, True)
    if out.resolve().is_relative_to(cache.resolve()) or cache.resolve().is_relative_to(out.resolve()):
        raise ValueError(Message("Choose an installation folder that does not overlap the tool cache.",
                                 "安装目录不能与工具缓存重叠。"))
    if not out.exists():
        return
    check_path(out / GAME, False)
    check_path(out / "disc", True)
    check_path(out / "disc/DATA", True)
    if (out / GAME).is_file() and (out / "disc/DATA").is_dir():
        return
    if any(p.name.lower() not in {"saves", "local", "captures"} for p in out.iterdir()):
        raise ValueError(Message("Choose an empty folder or an existing KEY-Recomp installation.",
                                 "请选择空目录或已有 KEY-Recomp 安装目录，避免覆盖其他文件。"))


def publish(stage: Path, out: Path, files: list[Path]) -> None:
    # Check every parent before moving anything. A junction inside disc could lead into saves.
    directories = sorted({p for name in files for p in name.parents if p != Path(".")}, key=lambda p: len(p.parts))
    for name in directories:
        check_path(out / name, True)
    for name in files:
        check_path(out / name, False)

    backup = out / ".key-backup"
    backup.mkdir()
    changed = []
    created = []
    try:
        for name in directories:
            if not (out / name).exists():
                (out / name).mkdir()
                created.append(out / name)
        for name in files:
            target = out / name
            old = backup / name
            if target.exists():
                old.parent.mkdir(parents=True, exist_ok=True)
                target.rename(old)
            changed.append(name)
            (stage / name).rename(target)
    except OSError:
        # Leave backups outside the temporary workspace if a second I/O error blocks rollback.
        failed = []
        for name in reversed(changed):
            try:
                old = backup / name
                if old.exists():
                    old.replace(out / name)
                else:
                    (out / name).unlink(missing_ok=True)
            except OSError:
                failed.append(name)
        for directory in reversed(created):
            try:
                directory.rmdir()
            except OSError:
                failed.append(directory)
        if failed:
            raise RuntimeError(Message(f"Could not restore {failed[0]}. Keep the backup and check {backup}.",
                                       f"还原失败，请保留备份并检查 {backup}（{failed[0]}）"))
        shutil.rmtree(backup)
        raise
    shutil.rmtree(backup)


def install_package(archive: Path, stage: Path, out: Path) -> None:
    with ZipFile(archive) as bundle:
        for name in bundle.namelist():
            if (name != GAME and not name.startswith("disc/DATA/")) or any(
                    part in ("", ".", "..") or part.endswith((".", " ")) or "\\" in part or ":" in part
                    for part in name.split("/")):
                raise ValueError(Message(f"Unexpected path in the package: {name}", f"运行包包含意外路径：{name}"))
        bundle.extractall(stage)
    if not (stage / GAME).stat().st_size:
        raise ValueError(Message("The game executable is missing from the package.", "运行包缺少游戏程序。"))
    files = build.validate_disc(stage / "disc/DATA")
    publish(stage, out, [Path(GAME), *(p.relative_to(stage) for p in files)])


def unpack_source(root: Path) -> str:
    with ZipFile(BUNDLE) as source:
        source.extractall(root)
        revision = source.comment.decode("ascii")
    build.validate_map(root)
    return revision


def install(image: Path, out: Path, status, log) -> None:
    build.validate_image(image)
    cache = tool_cache()
    # The fixed directory doubles as an exclusive lock. Never clean a previous run's files.
    work = out / ".key-setup"
    if (out / ".key-backup").exists() or work.exists():
        raise ValueError(Message("Setup is running or was interrupted. Check the .key-setup and .key-backup folders.",
                                 "安装正在进行或上次安装中断，请检查 .key-setup 和 .key-backup 目录。"))
    check_destination(out, cache.parent)
    out.mkdir(parents=True, exist_ok=True)
    cache.mkdir(parents=True, exist_ok=True)
    work.mkdir()
    try:
        status(1)
        revision = unpack_source(work)
        log(f"KEY-Recomp {revision[:8]}   ·   {work}")
        build.prepare_disc(work, image, cache)
        status(2)
        cmake, env = build.build_environment(cache, work / TRANSLATOR)
        status(3)
        build.compile_game(work, cmake, env, log)
        status(4)
        archive = package.package(work, revision)
        shutil.rmtree(work / "disc")
        status(5)
        install_package(archive, work / "stage", out)
    finally:
        shutil.rmtree(work)


def self_test() -> None:
    """Exercise the bundled translator and the actual project template without a disc."""
    with TemporaryDirectory() as directory:
        root = Path(directory).resolve()
        unpack_source(root)
        for folder in ("disc", "generated", "build", "local", "saves", "captures"):
            if (root / folder).exists():
                raise ValueError(f"安装器包含本地目录：{folder}")
        template = (root / "runtime/game/rk5e01.yml.in").read_text(encoding="utf-8")
        fixture = root / "disc/DATA/sys/main.dol"
        fixture.parent.mkdir(parents=True)
        fixture.write_bytes(b"synthetic input for emit-native-index")
        template = template.replace(build.DOL_HASH, hashlib.sha256(fixture.read_bytes()).hexdigest())
        config = root / "project.yml"
        config.write_text(template.replace("@PROJECT_SOURCE_DIR@", root.as_posix()).replace(
            "@mapping@", (root / "prebuilt/RK5E01-functions.txt").as_posix()), encoding="utf-8")
        output = root / "index.json"
        subprocess.run([root / TRANSLATOR, "emit-native-index", "--project", config, "--out", output],
                       cwd=root, creationflags=build.NO_WINDOW, check=True)
        if len(json.loads(output.read_bytes())["effects"]) != 29:
            raise ValueError("原生函数索引校验失败。")
