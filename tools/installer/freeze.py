# SPDX-License-Identifier: GPL-3.0-only
"""Create and smoke-test the Windows x64 installer without a game image."""

import json
import os
from pathlib import Path
import platform
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

import pipeline

ROOT = Path(__file__).resolve().parents[2]
OUTPUT = ROOT / "build/installer"
NAME = "KEY-Recomp-Setup"
SOURCES = ["CMakeLists.txt", "CMakePresets.json", "LICENSE", pipeline.ICON, "gx", "runtime", "prebuilt",
           "third_party/fsr1", "third_party/wiicompiled", "tools/gx_audit"]
EXTENSIONS = {".cpp", ".h", ".cmake", ".inc", ".in", ".rc", ".manifest", ".ico", ".md", ".cs", ".csproj", ".txt"}


def bundle_sources(path: Path, cli: Path, packages: Path) -> None:
    tracked = subprocess.check_output(["git", "ls-files", "-z", "--", *SOURCES], cwd=ROOT)
    with ZipFile(path, "w") as bundle:
        bundle.comment = subprocess.check_output(["git", "rev-parse", "--verify", "HEAD"], cwd=ROOT).strip()
        for name in tracked.decode("utf-8").split("\0"):
            file = Path(name)
            if not name or "tests" in file.parts:
                continue
            if file.suffix not in EXTENSIONS and file.name not in {"LICENSE", "NOTICE", "LICENSE.Aurora", "CMakePresets.json"}:
                raise ValueError(f"请检查新增安装器输入：{name}")
            bundle.write(ROOT / name, name)
        for file in cli.iterdir():
            if file.suffix in {".exe", ".dll", ".json"}:
                bundle.write(file, f"translator/{file.name}")
        deps = json.loads((cli / "Translator.Cli.deps.json").read_bytes())
        runtime = next(key for key in deps["libraries"] if key.startswith("runtimepack.Microsoft.NETCore.App.Runtime."))
        for file in ("LICENSE.TXT", "THIRD-PARTY-NOTICES.TXT"):
            bundle.write(packages / runtime.removeprefix("runtimepack.").lower() / file, f"translator/{file}")
        bundle.write(ROOT / "tools/installer/NOTICE", "translator/NOTICE")


def main() -> None:
    if sys.platform != "win32" or sys.maxsize < 2**32 or platform.machine().lower() not in {"amd64", "x86_64"}:
        sys.exit("请使用 Windows x64 Python。")
    OUTPUT.mkdir(parents=True, exist_ok=True)
    (ROOT / "local").mkdir(exist_ok=True)
    packages = OUTPUT / "nuget"
    with TemporaryDirectory(dir=OUTPUT) as directory:
        work = Path(directory)
        dotnet = pipeline.build.tool("dotnet", ROOT / "local")
        cli = work / "cli"
        project = ROOT / "third_party/wiicompiled/translator/src/Translator.Cli/Translator.Cli.csproj"
        subprocess.run([dotnet, "publish", project, "-c", "Release", "-r", "win-x64", "--self-contained",
                        "--artifacts-path", work / "sdk", "-o", cli, "--nologo"],
                       env=dict(os.environ, NUGET_PACKAGES=str(packages), DOTNET_CLI_TELEMETRY_OPTOUT="1"),
                       cwd=ROOT, check=True)
        source = work / "source.zip"
        bundle_sources(source, cli, packages)
        subprocess.run([sys.executable, "-m", "PyInstaller", "--noconfirm", "--windowed", "--onefile",
                        "--noupx", "--name", NAME, "--icon", ROOT / pipeline.ICON,
                        "--paths", ROOT / "tools/build", "--add-data", f"{source}:.",
                        "--add-data", f"{ROOT / pipeline.ICON}:assets",
                        "--add-data", f"{ROOT / 'assets/Kirbys_Epic_Yarn_Concept-Art.png'}:assets",
                        "--add-data", f"{ROOT / 'tools/build/packages.json'}:.",
                        "--workpath", work, "--specpath", work, "--distpath", work,
                        ROOT / "tools/installer/app.py"], cwd=ROOT, check=True)
        exe = work / f"{NAME}.exe"
        try:
            subprocess.run([exe, "--self-test"], cwd=work, timeout=90, check=True)
        except subprocess.CalledProcessError:
            if (work / "self-test.log").exists():
                print((work / "self-test.log").read_text(encoding="utf-8"))
            raise
        exe.replace(OUTPUT / exe.name)
        print(f"已验证 {OUTPUT / exe.name} ({(OUTPUT / exe.name).stat().st_size / 1048576:.1f} MiB)")


if __name__ == "__main__":
    main()
