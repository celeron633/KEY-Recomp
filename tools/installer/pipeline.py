# SPDX-License-Identifier: GPL-3.0-only
"""Build from a private Wii disc image and install only the validated runtime package."""

from contextlib import contextmanager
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
import build_messages as build_msg
import package
import setup_messages as msg

GAME = "key_recomp.exe"
ICON = "assets/KEY.ico"
TRANSLATOR = "translator/Translator.Cli.exe"
BUNDLE = Path(__file__).with_name("source.zip")
WORKSPACE = ".key-setup"
MARKER = ".key-recomp-workspace"
MARKER_CONTENT = b"KEY-Recomp"


def tool_cache() -> Path:
    # The SDK archive has its own content key. Do not invalidate the compiler
    # and disc tools when adding or updating just Streamline.
    tools = {k: v for k, v in build.PACKAGES.items() if k != "streamline"}
    version = hashlib.sha256(json.dumps(tools, sort_keys=True).encode()).hexdigest()[:10]
    return Path(os.environ["LOCALAPPDATA"]) / "KEY-Recomp" / "tools" / version


def check_path(path: Path, directory: bool) -> None:
    try:
        info = path.lstat()
    except FileNotFoundError:
        return
    if (info.st_file_attributes & stat.FILE_ATTRIBUTE_REPARSE_POINT
            or not (stat.S_ISDIR if directory else stat.S_ISREG)(info.st_mode)):
        raise ValueError(msg.INVALID_PATH.format(path=path))


def check_root(out: Path, cache: Path) -> None:
    if not out.is_absolute():
        raise ValueError(msg.INVALID_FOLDER)
    check_path(out, True)
    root, tools = out.resolve(), cache.resolve()
    if root == Path(root.anchor):
        raise ValueError(msg.INVALID_FOLDER)
    if root.is_relative_to(tools) or tools.is_relative_to(root):
        raise ValueError(msg.CACHE_OVERLAP)


def check_destination(out: Path, cache: Path) -> None:
    check_root(out, cache)
    if not out.exists():
        return
    check_path(out / GAME, False)
    check_path(out / "disc", True)
    check_path(out / "disc/DATA", True)
    if (out / GAME).is_file() and (out / "disc/DATA").is_dir():
        return
    if any(p.name.lower() not in {"saves", "local", "captures"} for p in out.iterdir()):
        raise ValueError(msg.FOLDER_NOT_EMPTY)


def publish(stage: Path, out: Path, files: list[Path], before_publish=None) -> None:
    # Check every parent before moving anything. A junction inside disc could lead into saves.
    directories = sorted({p for name in files for p in name.parents if p != Path(".")}, key=lambda p: len(p.parts))
    for name in directories:
        check_path(out / name, True)
    for name in files:
        check_path(out / name, False)

    if before_publish:
        before_publish()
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
            raise RuntimeError(msg.RESTORE_FAILED.format(file=failed[0], backup=backup))
        shutil.rmtree(backup)
        raise
    shutil.rmtree(backup)


def extract_package(archive: Path, stage: Path) -> None:
    allowed = {GAME, *("dlss/" + name for name in build.PACKAGES["streamline"]["runtime"])}
    seen = set()
    with ZipFile(archive) as bundle:
        for name in bundle.namelist():
            if name in seen or (name not in allowed and not name.startswith("disc/DATA/")) or any(
                    part in ("", ".", "..") or part.endswith((".", " ")) or "\\" in part or ":" in part
                    for part in name.split("/")):
                raise ValueError(msg.UNEXPECTED_PATH.format(name=name))
            seen.add(name)
        if GAME not in seen:
            raise ValueError(msg.MISSING_EXE)
        if allowed - seen:
            raise ValueError(build_msg.INVALID_DLSS.format(path=min(allowed - seen)))
        bundle.extractall(stage)
    if not (stage / GAME).stat().st_size:
        raise ValueError(msg.MISSING_EXE)


def unpack_source(root: Path) -> str:
    with ZipFile(BUNDLE) as source:
        source.extractall(root)
        revision = source.comment.decode("ascii")
    build.validate_map(root)
    return revision


@contextmanager
def workspace_lock(out: Path):
    # Windows releases the lock on process exit, including an interrupted setup.
    lock = out / ".key-setup.lock"
    try:
        fd = os.open(lock, os.O_CREAT | os.O_EXCL | os.O_RDWR | os.O_TEMPORARY)
    except (FileExistsError, PermissionError) as error:
        if not os.path.lexists(lock):
            raise
        raise ValueError(msg.WORKSPACE_BUSY) from error
    try:
        yield
    finally:
        os.close(fd)


def cleanup_target(out: Path) -> Path:
    check_root(out, tool_cache().parent)
    work = out / WORKSPACE
    check_path(work, True)
    if not work.exists():
        raise ValueError(msg.NO_BUILD_FILES)
    if os.path.lexists(out / ".key-backup"):
        raise ValueError(msg.BACKUP_PRESENT)
    if work.resolve(strict=True) != out.resolve(strict=True) / WORKSPACE:
        raise ValueError(msg.INVALID_PATH.format(path=work))
    return work


def inspect_tree(folder: Path) -> None:
    # Reject links and user images before deleting any files.
    with os.scandir(folder) as entries:
        for item in entries:
            if item.stat(follow_symlinks=False).st_file_attributes & stat.FILE_ATTRIBUTE_REPARSE_POINT:
                raise ValueError(msg.INVALID_PATH.format(path=item.path))
            if item.is_dir(follow_symlinks=False):
                inspect_tree(Path(item.path))
            elif Path(item.name).suffix.lower() in build.IMAGE_HEADERS:
                raise ValueError(msg.UNKNOWN_WORKSPACE.format(path=item.path))


def remove_workspace(work: Path) -> None:
    # Keep the marker until the last file so a cleanup blocked by a lock can be retried.
    check_path(work, True)
    if work.name != WORKSPACE or work.resolve(strict=True) != work.parent.resolve(strict=True) / WORKSPACE:
        raise ValueError(msg.INVALID_PATH.format(path=work))
    for path in list(work.iterdir()):
        if path.name == MARKER:
            continue
        if path.is_dir():
            check_path(path, True)
            shutil.rmtree(path)
        else:
            path.unlink()
    (work / MARKER).unlink(missing_ok=True)
    work.rmdir()


def clean_build_files(out: Path) -> None:
    """Remove only a recognized, idle setup workspace, never the install folder."""
    check_root(out, tool_cache().parent)
    with workspace_lock(out):
        work = cleanup_target(out)
        with ZipFile(BUNDLE) as source:
            allowed = {name.split("/", 1)[0] for name in source.namelist()}
        allowed.update({MARKER, "build", "generated", "disc", "stage"})
        if any(p.name not in allowed for p in work.iterdir()):
            raise ValueError(msg.UNKNOWN_WORKSPACE.format(path=work))
        inspect_tree(work)
        marker = work / MARKER
        if marker.exists():
            if (not marker.is_file() or marker.stat().st_size != len(MARKER_CONTENT)
                    or marker.read_bytes() != MARKER_CONTENT):
                raise ValueError(msg.UNKNOWN_WORKSPACE.format(path=work))
        else:
            # Earlier installers had no marker. Match their translator and verified map.
            if not (work / TRANSLATOR).is_file() or not (work / "CMakePresets.json").is_file():
                raise ValueError(msg.UNKNOWN_WORKSPACE.format(path=work))
            build.validate_map(work)
            marker.write_bytes(MARKER_CONTENT)
        remove_workspace(work)


@contextmanager
def build_workspace(out: Path, auto_clean: bool, log):
    with workspace_lock(out):
        work = out / WORKSPACE
        work.mkdir()
        try:
            (work / MARKER).write_bytes(MARKER_CONTENT)
            yield work
        finally:
            if auto_clean:
                remove_workspace(work)
            else:
                log(msg.BUILD_FILES_KEPT.format(path=work))


def prepare_streamline(work: Path, cache: Path, downloads: Path) -> Path:
    """Cache a verified archive and extract only build headers and the x64 release runtime."""
    pin = build.PACKAGES["streamline"]
    build.report(build_msg.STREAMLINE, build_msg.STREAMLINE)
    archive = cache / f"streamline-{pin['sha256'][:16]}.zip"
    check_path(archive, False)
    if not archive.is_file() or build.sha256(archive) != pin["sha256"]:
        pending = downloads / "streamline.zip"
        build.download("streamline", pending)
        pending.replace(archive)
    sdk = work / "build/streamline"
    with ZipFile(archive) as source:
        members = {"license.txt" if name == "streamline.license.txt" else "bin/x64/" + name
                   for name in pin["runtime"]}
        members.update({"include/sl.h", "include/sl_dlss.h", "include/sl_security.h"})
        contents = set(source.namelist())
        members.update(name for name in contents if name.startswith("include/") and name.endswith(".h")
                       and name == "include/" + Path(name).name)
        for name in members:
            if name not in contents or not source.getinfo(name).file_size:
                raise ValueError(build_msg.MISSING_TOOL.format(name="Streamline", entry=name))
        source.extractall(sdk, members)
    return sdk


def prepare(image: Path, work: Path, cache: Path, downloads: Path, status, log) -> None:
    token = build.download_staging.set(downloads)
    try:
        status(1)
        revision = unpack_source(work)
        log(f"KEY-Recomp {revision[:8]}   ·   {work}")
        build.prepare_disc(work, image, cache)
        status(2)
        cmake, env = build.build_environment(cache, work / TRANSLATOR)
        env["GX_STREAMLINE_SDK"] = prepare_streamline(work, cache, downloads).as_posix()
        status(3)
        build.compile_game(work, cmake, env, log)
        status(4)
        archive = package.package(work, revision, require_dlss=True)
        shutil.rmtree(work / "disc")
        status(5)
        extract_package(archive, work / "stage")
    finally:
        build.download_staging.reset(token)


def install(image: Path, out: Path, status, log, *, auto_clean: bool = True, task=None) -> None:
    build.validate_image(image)
    cache = tool_cache()
    if os.path.lexists(out / ".key-backup"):
        raise ValueError(msg.BACKUP_PRESENT)
    if os.path.lexists(out / WORKSPACE):
        raise ValueError(msg.WORKSPACE_BUSY)
    check_destination(out, cache.parent)
    out.mkdir(parents=True, exist_ok=True)
    cache.mkdir(parents=True, exist_ok=True)
    with build_workspace(out, auto_clean, log) as work:
        with TemporaryDirectory(dir=cache) as downloads:
            args = (image, work, cache, Path(downloads))
            if task is None:
                prepare(*args, status, log)
            else:
                task.run(prepare, args, status, log)
        stage = work / "stage"
        files = build.dlss_files(stage) + build.validate_disc(stage / "disc/DATA")
        publish(stage, out, [Path(GAME), *(p.relative_to(stage) for p in files)], task.commit if task else None)


def self_test(*, status, log) -> None:
    """Exercise the bundled translator and the actual project template without a disc."""
    status(1)
    with TemporaryDirectory() as directory:
        root = Path(directory).resolve()
        log(unpack_source(root))
        if (root / ICON).read_bytes() != (BUNDLE.parent / ICON).read_bytes():
            raise ValueError("Game and setup icons do not match.")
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
        if len(json.loads(output.read_bytes())["effects"]) != 34:
            raise ValueError("原生函数索引校验失败。")
