# SPDX-License-Identifier: GPL-3.0-only
"""Create a Windows Shell link for the installed game."""

import os
from pathlib import Path
from tempfile import TemporaryDirectory

from PyQt6.QtCore import QFile, QStandardPaths


def create(exe: Path, desktop: Path | None = None) -> Path:
    if desktop is None:
        location = QStandardPaths.writableLocation(QStandardPaths.StandardLocation.DesktopLocation)
        if not location:
            raise FileNotFoundError("Windows desktop folder unavailable")
        desktop = Path(location)
    exe = exe.resolve(strict=True)
    link = desktop / "KEY.lnk"
    if os.path.lexists(link):
        # Preserve custom arguments on upgrades and never overwrite someone else's link.
        if link.is_file() and not link.is_symlink() and Path(QFile(link.as_posix()).symLinkTarget()) == exe:
            return link
        raise FileExistsError(str(link))

    # QFile.link sets the working directory to the executable's parent on Windows.
    with TemporaryDirectory(dir=desktop) as temp:
        staged = Path(temp) / link.name
        source = QFile(exe.as_posix())
        if not source.link(staged.as_posix()):
            raise OSError(source.errorString())
        if Path(QFile(staged.as_posix()).symLinkTarget()) != exe:
            raise OSError("Unexpected shortcut target")
        staged.rename(link)
    return link
