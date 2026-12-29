# SPDX-License-Identifier: GPL-3.0-only
"""English and Simplified Chinese wording for setup. Keep both variants together."""

from build_messages import Message


TITLE = Message("KEY-Recomp Setup", "KEY-Recomp 安装程序")
SUBTITLE = Message("Game setup   ·   US RK5E01 Rev 0   ·   Windows x64",
                   "游戏安装   ·   美版 RK5E01 Rev 0   ·   Windows x64")
LANGUAGE = Message("Language", "语言")
DISC_IMAGE = Message("Disc image", "光盘镜像")
DISC_HINT = Message("Use a disc image you legally dumped from your own Wii disc.",
                    "请使用自己合法导出的原版 Wii 光盘镜像。")
IMAGE_PLACEHOLDER = Message("Select a disc image ({formats})", "选择镜像（{formats}）")
INSTALL_FOLDER = Message("Install folder", "安装位置")
FOLDER_HINT = Message("Choose a writable NTFS folder. Updates keep your saves and settings.",
                      "请选用可写的 NTFS 目录。更新会保留存档和设置。")
BROWSE = Message("Browse…", "浏览…")
CHOOSE_IMAGE = Message("Choose a disc image", "选择光盘镜像")
IMAGE_FILTER = Message("Wii disc images", "Wii 光盘镜像")
CHOOSE_FOLDER = Message("Choose an install folder", "选择安装位置")
FOOTER = Message("Setup needs internet access. Close the game before updating.",
                 "安装时需联网下载依赖。更新前请退出游戏。")

INSTALL = Message("Install", "开始安装")
INSTALLING = Message("Installing…", "安装中…")
RETRY = Message("Try again", "重新安装")
PLAY = Message("Play", "启动游戏")
OPEN_FOLDER = Message("Open folder", "打开目录")
SHOW_LOG = Message("Show log", "展开日志")
HIDE_LOG = Message("Hide log", "收起日志")

PROGRESS = Message("Installation progress", "安装进度")
READY = Message("Ready to install", "等待安装")
CHECKING = Message("Checking the disc image…", "正在检查光盘镜像…")
STEPS = (
    Message("Extract and verify the disc", "解包并校验光盘"),
    Message("Set up build tools", "准备编译工具"),
    Message("Translate and compile the game", "翻译并编译游戏"),
    Message("Create the game package", "生成本地运行包"),
    Message("Verify and install the package", "校验并安装运行包"),
)
STAGE = Message("{number}/{count}   {step}", "{number}/{count}   {step}")
COMPILING = Message("Compiling    {done} / {total}", "编译游戏    {done} / {total}")
COMPLETE = Message("Installation complete. Ready to play!", "安装完成，可以开始游戏了。")
WAIT = Message("Please wait for setup to finish before closing this window.", "请等待安装完成后再关闭窗口。")

SETUP_FAILED = Message("Setup failed", "安装未完成")
CHECK_LOG = Message("Setup failed. See the log for details.", "安装未完成，请查看日志。")
OPEN_FAILED = Message("Could not open folder", "无法打开目录")
LAUNCH_FAILED = Message("Could not start the game", "启动失败")
MISSING_DLL = Message("A DLL is missing. Check the Microsoft Visual C++ x64 runtime.",
                      "缺少运行库。请检查 Microsoft Visual C++ x64 运行库。")
TOOL_FAILED = Message("{tool} exited with code {code}. See the log for details.",
                      "{tool} 执行失败，退出码 {code}。请查看日志。")
DOWNLOAD_FAILED = Message("Download failed. Check your internet connection and try again.",
                          "下载失败，请检查网络连接后重试。")
ACCESS_DENIED = Message("Access denied. Close the game and check that the folder is writable.",
                        "访问被拒绝。请退出游戏，并确认目录可写。")
OTHER_ERROR = Message("See the log for details.\n{error}", "请查看日志。\n{error}")

INVALID_PATH = Message("Check this path for a link or unexpected file type: {path}",
                       "目标类型不符或为链接，请检查 {path}")
INVALID_FOLDER = Message("Choose a game folder using its full path. Drive roots cannot be used.",
                         "请选择独立的游戏文件夹，不能使用磁盘根目录。")
CACHE_OVERLAP = Message("Choose an installation folder that does not overlap the tool cache.",
                        "安装目录不能与工具缓存重叠。")
FOLDER_NOT_EMPTY = Message("Choose an empty folder or an existing KEY-Recomp installation.",
                           "请选择空目录或已有 KEY-Recomp 安装目录，避免覆盖其他文件。")
RESTORE_FAILED = Message("Could not restore {file}. Keep the backup and check {backup}.",
                         "还原失败，请保留备份并检查 {backup}（{file}）")
UNEXPECTED_PATH = Message("Unexpected path in the package: {name}", "运行包包含意外路径：{name}")
MISSING_EXE = Message("The game executable is missing from the package.", "运行包缺少游戏程序。")
WORKSPACE_BUSY = Message("Setup is running or was interrupted. Check the .key-setup and .key-backup folders.",
                         "安装正在进行或上次安装中断，请检查 .key-setup 和 .key-backup 目录。")
