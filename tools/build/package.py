# SPDX-License-Identifier: GPL-3.0-only
"""将已构建的游戏和本地光盘数据打包到 build/key_recomp-xxxxx.zip。"""

import argparse
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZIP_DEFLATED, ZipFile

import build
import build_messages as msg


def package(root: Path, revision: str | None = None) -> Path:
    output = root / "build"
    game = output / "rk5/key_recomp.exe"
    if not game.is_file() or not game.stat().st_size:
        raise ValueError(msg.MISSING_GAME.format(game=game))
    if revision is None:
        revision = subprocess.check_output(["git", "rev-parse", "--verify", "HEAD"], cwd=root, text=True).strip()
    target = output / f"key_recomp-{revision[:5]}.zip"
    files = build.validate_disc(root / "disc/DATA")
    build.report(msg.PACKAGING.format(game=game.name, count=len(files), target=target))
    with TemporaryDirectory(dir=output) as temp:
        archive = Path(temp) / target.name
        with ZipFile(archive, "w", compression=ZIP_DEFLATED, compresslevel=1) as zip_file:
            zip_file.write(game, game.name)
            for path in files:
                zip_file.write(path, path.relative_to(root).as_posix())
        archive.replace(target)
    return target


if __name__ == "__main__":
    argparse.ArgumentParser(description=__doc__).parse_args()
    try:
        print(f"打包完成：{package(build.ROOT)}")
    except subprocess.CalledProcessError:
        sys.exit("打包失败：无法读取 Git HEAD，请在已有提交的 Git 仓库中运行")
    except (OSError, ValueError) as error:
        sys.exit(f"打包失败：{error}")
    except KeyboardInterrupt:
        sys.exit("打包已中止")
