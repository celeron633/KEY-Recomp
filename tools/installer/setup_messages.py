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
OK = Message("OK", "确定")
CANCEL = Message("Cancel", "取消")
DELETE = Message("Delete", "删除")

INSTALL = Message("Install", "开始安装")
INSTALLING = Message("Installing…", "安装中…")
STOP = Message("Stop", "停止")
STOPPING = Message("Stopping…", "正在停止…")
STOPPED = Message("Installation stopped.", "安装已停止。")
WORKER_EXITED = Message("The build process exited unexpectedly.", "构建进程意外退出。")
FINALIZING = Message("Finishing installation…", "正在完成安装…")
RETRY = Message("Try again", "重新安装")
PLAY = Message("Play", "启动游戏")
OPEN_FOLDER = Message("Open folder", "打开目录")
SHOW_LOG = Message("Show log", "展开日志")
HIDE_LOG = Message("Hide log", "收起日志")
LOG_TITLE = Message("Detailed log", "详细日志")
COPY_LOG = Message("Copy log", "复制日志")
COPIED = Message("Copied", "已复制")
AUTO_CLEAN = Message("Remove build files after setup", "安装结束后清理编译文件")
DESKTOP_SHORTCUT = Message("Create desktop shortcut", "创建桌面快捷方式")
SHORTCUT_READY = Message("Desktop shortcut: {path}", "桌面快捷方式：{path}")
SHORTCUT_CONFLICT = Message("An unrelated desktop item already exists at {path}. It was left unchanged.",
                            "桌面上已有其他同名项目，已保留原文件：{path}")
SHORTCUT_FAILED = Message("Game installed. Could not create KEY.lnk. See the log for details.",
                          "游戏已安装，未能创建 KEY.lnk。请查看日志。")
CLEAN = Message("Clean build files", "清理编译文件")
CLEAN_CONFIRM = Message("Delete this temporary folder and its contents, including any local package?\n\n{path}\n\n"
                        "Close any other setup windows first. Your game, saves and tool cache will stay in place.",
                        "确定删除以下临时目录及其内容（包括本地运行包）吗？\n\n{path}\n\n"
                        "请先关闭其他安装器。已安装的游戏、存档和工具缓存会保留。")
CLEANING = Message("Cleaning build files…", "正在清理编译文件…")
CLEANED = Message("Build files removed.", "编译文件已清理。")
CLEAN_FAILED = Message("Could not clean build files", "无法清理编译文件")
NO_BUILD_FILES = Message("No build files found in the selected folder.", "所选安装目录中没有待清理的编译文件。")
BUILD_FILES_KEPT = Message("Build files kept in {path}. Clean them before reinstalling.",
                           "编译文件已保留在 {path}，重新安装前请先清理。")
UNKNOWN_WORKSPACE = Message("This folder contains unrecognized files. Nothing was deleted. Check {path}.",
                            "无法确认目录内容，未删除任何文件。请检查 {path}。")
BACKUP_PRESENT = Message("An installation backup exists. Check .key-backup and recover your files first.",
                         "检测到安装备份，请先检查 .key-backup 并恢复文件。")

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
WORKSPACE_BUSY = Message("Setup is running or build files remain. When setup stops, choose Clean build files.",
                         "安装正在进行或存在上次的编译文件。请在安装结束后点击“清理编译文件”。")
