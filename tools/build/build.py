# SPDX-License-Identifier: GPL-3.0-only
"""从美版 RK5E01 Rev 0 的 Wii 光盘镜像构建 Windows x64 游戏。"""

import argparse
from contextvars import ContextVar
import hashlib
from http.client import HTTPException
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
from typing import NamedTuple
from urllib.request import urlopen
from zipfile import BadZipFile, ZipFile

ROOT = Path(__file__).resolve().parents[2]
PACKAGES = json.loads(Path(__file__).with_name("packages.json").read_text(encoding="utf-8"))
DOL_HASH = "a73cd2f5b1768268451aa28efa649bcf95461b25a481fc4b6cd053c941cf9079"
FST_HASH = "bb3820045ddac06b1c84fc356f25e2ea7340bd9ed9f8e3b98608422846fcfeb2"
MAP_HASH = "501451661f4bdfd9e6056c3efc02944d6ab44df3c3b5cd6e9b554a522d0fc757"
NO_WINDOW = getattr(subprocess, "CREATE_NO_WINDOW", 0)
IMAGE_HEADERS = {
    ".wbfs": (0, b"WBFS"),
    ".iso": (0x18, b"\x5d\x1c\x9e\xa3"),
    ".rvz": (0, b"RVZ\x01"),
}
IMAGE_FORMATS = "、".join(IMAGE_HEADERS)


class Message(NamedTuple):
    en: str
    zh: str

    def __str__(self):
        # The command line stays in Chinese. Setup renders both variants on the GUI thread.
        return self.zh


# The setup worker can forward progress without redirecting stdout for the entire process.
progress_sink = ContextVar("progress_sink", default=None)


def report(message: Message, status: Message | None = None) -> None:
    sink = progress_sink.get()
    if sink is None:
        print(message, flush=True)
    else:
        sink(message, status)


def download(name: str, target: Path) -> None:
    package = PACKAGES[name]
    url = package["url"]
    digest = hashlib.sha512() if "sha512" in package else hashlib.sha256()
    report(Message(f"Downloading {url}", f"下载 {url}"), Message(f"Downloading {name}…", f"正在下载 {name}…"))
    with urlopen(url, timeout=90) as response, target.open("xb") as output:
        while block := response.read(1024 * 1024):
            digest.update(block)
            output.write(block)
    if digest.hexdigest() != package[digest.name]:
        raise ValueError(Message(f"Checksum verification failed for {name}. Please try again.",
                                 f"{name} 下载校验失败，请重新运行"))


def usable(name: str, exe: Path) -> bool:
    if not exe.is_file():
        return False
    if name == "llvm-mingw":
        return exe.with_name("x86_64-w64-mingw32-clang++.exe").is_file()
    if name == "cmake":
        version = subprocess.check_output([exe, "--version"], creationflags=NO_WINDOW)
        match = re.search(rb"cmake version (\d+)\.(\d+)", version)
        return bool(match and tuple(map(int, match.groups())) >= (3, 25))
    if name == "dotnet":
        sdks = subprocess.check_output([exe, "--list-sdks"], creationflags=NO_WINDOW)
        return any(line.startswith(b"8.") for line in sdks.splitlines())
    return True


def tool(name: str, local: Path) -> Path:
    """Prefer the project tool, then PATH. Publish only a verified, complete package."""
    directory = local / name
    entry = Path(PACKAGES[name]["exe"])
    exe = directory / entry
    if usable(name, exe):
        return exe
    if directory.exists():
        raise ValueError(Message(f"{name} is incomplete or incompatible. Move this folder and retry: {directory}",
                                 f"{directory} 中的 {name} 不完整或版本不符，请先移走该目录"))
    system = shutil.which(entry.name)
    if system and usable(name, Path(system)):
        return Path(system).resolve()

    with TemporaryDirectory(dir=local) as temp:
        stage = Path(temp)
        archive = stage / "package"
        download(name, archive)
        unpacked = stage / "out"
        if name == "dolphin":
            sevenzip = stage / "7zr.exe"
            download("sevenzip", sevenzip)
            subprocess.run([sevenzip, "x", archive, f"-o{unpacked}", "-y"], check=True, creationflags=NO_WINDOW)
        else:
            with ZipFile(archive) as package:
                package.extractall(unpacked)
        # LLVM-MinGW, CMake and Dolphin wrap their files in a single directory.
        if not (unpacked / entry).is_file():
            children = list(unpacked.iterdir())
            if len(children) == 1:
                unpacked = children[0]
        if not usable(name, unpacked / entry):
            raise ValueError(Message(f"Could not find a working {entry} after extracting {name}.",
                                     f"{name} 解压后未找到可用的 {entry}"))
        unpacked.rename(directory)
    return exe


def build_environment(local: Path, translator: Path | None = None) -> tuple[Path, dict[str, str]]:
    tools = {name: tool(name, local) for name in ("cmake", "ninja", "llvm-mingw")}
    if translator is None:
        tools["dotnet"] = tool("dotnet", local)
    paths = [str(exe.parent) for exe in tools.values()]
    env = dict(os.environ, PATH=os.pathsep.join([*paths, os.environ["PATH"]]), DOTNET_CLI_TELEMETRY_OPTOUT="1")
    if translator is None:
        env["DOTNET_ROOT"] = str(tools["dotnet"].parent)
    else:
        env["KEY_TRANSLATOR"] = translator.as_posix()
    return tools["cmake"], env


def validate_disc(data: Path) -> list[Path]:
    """校验解包分区，返回运行时所需的系统文件和 FST 资源。"""
    files = []
    for name in ("sys/boot.bin", "sys/bi2.bin", "sys/apploader.img", "sys/main.dol",
                 "sys/fst.bin", "ticket.bin", "tmd.bin"):
        path = data / name
        if not path.is_file() or not path.stat().st_size:
            raise ValueError(Message(f"Missing or empty disc file: {path}", f"光盘文件缺失或为空：{path}"))
        files.append(path)
    boot = (data / "sys/boot.bin").read_bytes()
    if len(boot) != 0x440 or boot[:8] != b"RK5E01\0\0":
        raise ValueError(Message("Please use an unmodified US disc image (RK5E01 Rev 0).",
                                 "需要未修改的美版 RK5E01 Rev 0，请检查光盘版本"))
    if hashlib.sha256((data / "sys/main.dol").read_bytes()).hexdigest() != DOL_HASH:
        raise ValueError(Message("main.dol does not match RK5E01 Rev 0.", "main.dol 与 RK5E01 Rev 0 不匹配"))

    # Dolphin can leave a partial export. Walk only the known Rev 0 file table.
    fst = (data / "sys/fst.bin").read_bytes()
    if hashlib.sha256(fst).hexdigest() != FST_HASH:
        raise ValueError(Message("fst.bin does not match RK5E01 Rev 0.", "fst.bin 与 RK5E01 Rev 0 不匹配"))
    count = struct.unpack_from(">I", fst, 8)[0]
    directories = [(count, data / "files")]
    for index in range(1, count):
        while index == directories[-1][0]:
            directories.pop()
        node, _, size = struct.unpack_from(">III", fst, index * 12)
        start = count * 12 + (node & 0xffffff)
        path = directories[-1][1] / fst[start:fst.index(b"\0", start)].decode("ascii")
        if node >> 24:
            directories.append((size, path))
            continue
        if not path.is_file() or path.stat().st_size != size:
            raise ValueError(Message(f"Missing or incorrectly sized game file: {path}", f"游戏资源缺失或大小错误：{path}"))
        files.append(path)
    return files


def validate_image(image: Path) -> None:
    """Check the container before downloading tools. validate_disc checks the actual game."""
    suffix = image.suffix.lower()
    if suffix not in IMAGE_HEADERS or not image.is_file():
        formats = ", ".join(IMAGE_HEADERS)
        raise ValueError(Message(f"Choose a US RK5E01 Rev 0 disc image ({formats}).",
                                 f"请选择美版 RK5E01 Rev 0 光盘镜像（{IMAGE_FORMATS}）。"))
    offset, magic = IMAGE_HEADERS[suffix]
    with image.open("rb") as stream:
        stream.seek(offset)
        if stream.read(len(magic)) != magic:
            kind = suffix[1:].upper()
            raise ValueError(Message(f"Invalid {kind} header. Check the image format and file extension.",
                                     f"{kind} 文件头无效，请检查镜像格式和扩展名。"))


def prepare_disc(root: Path, image: Path | None, local: Path | None = None) -> None:
    data = root / "disc/DATA"
    if image is None:
        if not data.is_dir():
            raise ValueError(f"未找到 disc/DATA，请传入美版 RK5E01 Rev 0 光盘镜像（{IMAGE_FORMATS}）")
        validate_disc(data)
        return
    if data.exists():
        raise ValueError(Message("disc/DATA already exists. Omit the image path to reuse it or move it before extracting.",
                                 "disc/DATA 已存在。复用时请省略镜像路径，重新解包请先移走该目录"))

    validate_image(image)
    dolphin = tool("dolphin", local or root / "local")
    report(Message(f"Extracting {image}", f"解包 {image}"),
           Message("Extracting and verifying the disc…", "正在解包并校验光盘…"))
    data.parent.mkdir(exist_ok=True)
    with TemporaryDirectory(dir=data.parent) as temp:
        subprocess.run([dolphin, "extract", "-i", image.resolve(), "-o", temp, "-g", "-q"],
                       check=True, creationflags=NO_WINDOW)
        exported = Path(temp) / "DATA"
        validate_disc(exported)
        exported.rename(data)


def validate_map(root: Path) -> None:
    path = root / "prebuilt/RK5E01-functions.txt"
    contents = path.read_bytes().replace(b"\r\n", b"\n") if path.is_file() else b""
    if hashlib.sha256(contents).hexdigest() != MAP_HASH:
        raise ValueError(Message(f"Missing or invalid function map: {path}", f"函数映射缺失或校验失败，请从仓库恢复 {path}"))


def compile_game(root: Path, cmake: Path, env: dict[str, str], log=None) -> Path:
    command = [cmake, "--workflow", "--preset", "game"]
    if log is None:
        subprocess.run(command, cwd=root, env=env, check=True)
    else:
        with subprocess.Popen(command, cwd=root, env=env, creationflags=NO_WINDOW,
                              stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, encoding="utf-8", errors="replace") as process:
            for line in process.stdout:
                log(line.rstrip())
        if process.returncode:
            raise subprocess.CalledProcessError(process.returncode, command)
    return root / "build/rk5/key_recomp.exe"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", nargs="?", type=Path, help=f"首次解包的镜像路径（{IMAGE_FORMATS}），省略时复用 disc/DATA")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--prepare-only", action="store_true", help="只校验随附映射、准备光盘和工具链")
    mode.add_argument("--run", action="store_true", help="构建成功后启动游戏")
    args = parser.parse_args()
    local = ROOT / "local"
    local.mkdir(exist_ok=True)
    validate_map(ROOT)
    prepare_disc(ROOT, args.image)
    print("RK5E01 Rev 0 光盘和函数映射检查通过，准备工具链", flush=True)
    cmake, env = build_environment(local)
    if args.prepare_only:
        print("准备完成。省略 --prepare-only 和镜像路径即可构建。")
        return
    game = compile_game(ROOT, cmake, env)
    print(f"构建完成：{game}", flush=True)
    if args.run:
        subprocess.run([game], cwd=ROOT, check=True)


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as error:
        program = Path(error.cmd[0]).name
        if error.returncode == 0xC0000135 and program.lower() == "dolphintool.exe":
            sys.exit("DolphinTool 缺少 DLL，请检查 Visual C++ x64 运行库，见 docs/build/README.md")
        sys.exit(f"{program} 执行失败，退出码 {error.returncode}，请查看上方输出")
    except (OSError, ValueError, HTTPException, BadZipFile) as error:
        sys.exit(f"构建失败：{error}")
    except KeyboardInterrupt:
        sys.exit("构建已中止")
