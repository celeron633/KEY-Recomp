# SPDX-License-Identifier: GPL-3.0-only
"""Messages shared by the standalone build scripts and the Windows installer."""

from typing import NamedTuple


class Message(NamedTuple):
    en: str
    zh: str

    def __str__(self):
        # Console output stays in Chinese. The GUI chooses a language at display time.
        return self.zh

    def format(self, **values):
        def render(index):
            args = {key: value[index] if isinstance(value, Message) else value for key, value in values.items()}
            return self[index].format(**args)

        return Message(render(0), render(1))


DOWNLOAD = Message("Downloading {url}", "下载 {url}")
DOWNLOADING = Message("Downloading {name}…", "正在下载 {name}…")
CHECKSUM_FAILED = Message("Checksum verification failed for {name}. Please try again.",
                          "{name} 下载校验失败，请重新运行")
INVALID_TOOL = Message("{name} is incomplete or incompatible. Move this folder and retry: {directory}",
                       "{directory} 中的 {name} 不完整或版本不符，请先移走该目录")
MISSING_TOOL = Message("Could not find a working {entry} after extracting {name}.",
                       "{name} 解压后未找到可用的 {entry}")
STREAMLINE = Message("Preparing NVIDIA Streamline for DLSS and DLAA", "正在准备 NVIDIA Streamline，启用 DLSS 和 DLAA")
INVALID_DLSS = Message("Missing or invalid DLSS runtime file. Rebuild with the pinned Streamline SDK. File: {path}",
                       "DLSS 运行库缺失或校验失败，请使用指定版本的 Streamline SDK 重新构建。文件为 {path}")

CHOOSE_IMAGE = Message("Choose a US RK5E01 Rev 0 disc image ({formats}).",
                       "请选择美版 RK5E01 Rev 0 光盘镜像（{formats}）。")
INVALID_HEADER = Message("Invalid {kind} header. Check the image format and file extension.",
                         "{kind} 文件头无效，请检查镜像格式和扩展名。")
DISC_EXISTS = Message("disc/DATA already exists. Omit the image path to reuse it or move it before extracting.",
                      "disc/DATA 已存在。复用时请省略镜像路径，重新解包请先移走该目录")
EXTRACT = Message("Extracting {image}", "解包 {image}")
EXTRACTING = Message("Extracting and verifying the disc…", "正在解包并校验光盘…")
MISSING_DISC_FILE = Message("Missing or empty disc file: {path}", "光盘文件缺失或为空：{path}")
WRONG_REVISION = Message("Please use an unmodified US disc image (RK5E01 Rev 0).",
                         "需要未修改的美版 RK5E01 Rev 0，请检查光盘版本")
WRONG_FILE = Message("{name} does not match RK5E01 Rev 0.", "{name} 与 RK5E01 Rev 0 不匹配")
INVALID_RESOURCE = Message("Missing or incorrectly sized game file: {path}", "游戏资源缺失或大小错误：{path}")
INVALID_MAP = Message("Missing or invalid function map: {path}", "函数映射缺失或校验失败，请从仓库恢复 {path}")

MISSING_GAME = Message("The game executable is missing or empty: {game}",
                       "缺少可执行文件或文件为空：{game}，请先运行 python tools/build/build.py")
PACKAGING = Message("Packaging {game} and {count} disc files into {target}",
                    "正在打包 {game} 和 {count} 个光盘文件到 {target}")
