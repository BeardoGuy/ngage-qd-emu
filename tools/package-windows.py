#!/usr/bin/env python3
"""Package the Windows executable, license notices and corresponding source."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile
import zipfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--dependencies", type=Path, help="dependency source directory (default: BUILD/_deps)")
    args = parser.parse_args()

    root = Path(__file__).resolve().parent.parent
    build = args.build.resolve(strict=True)
    deps = (args.dependencies or build / "_deps").resolve(strict=True)
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)

    notices = {
        "SDL3.txt": "sdl3-src/LICENSE.txt",
        "AaruFormat.txt": "aaruformat-src/LICENSE",
        "BLAKE3-Apache.txt": "aaruformat-src/3rdparty/BLAKE3/LICENSE_A2",
        "BLAKE3-LLVM.txt": "aaruformat-src/3rdparty/BLAKE3/LICENSE_A2LLVM",
        "BLAKE3-CC0.txt": "aaruformat-src/3rdparty/BLAKE3/LICENSE_CC0",
        "FLAC-Xiph.txt": "aaruformat-src/3rdparty/flac/COPYING.Xiph",
        "FLAC-LGPL.txt": "aaruformat-src/3rdparty/flac/COPYING.LGPL",
        "FLAC-GPL.txt": "aaruformat-src/3rdparty/flac/COPYING.GPL",
        "FLAC-FDL.txt": "aaruformat-src/3rdparty/flac/COPYING.FDL",
        "LZMA.txt": "aaruformat-src/3rdparty/lzma-21.03beta/DOC/lzma.txt",
        "uthash.txt": "aaruformat-src/3rdparty/uthash/LICENSE",
        "xxHash.txt": "aaruformat-src/3rdparty/xxHash/LICENSE",
        "zstd.txt": "aaruformat-src/3rdparty/zstd/LICENSE",
    }

    with tempfile.TemporaryDirectory(prefix="ngage-qd-emu-package-", dir=output) as temp:
        temp = Path(temp)
        binary = temp / "N-GAGE-QD-emu-windows-x64.zip"
        source = temp / "N-GAGE-QD-emu-windows-x64-source.zip"

        with zipfile.ZipFile(binary, "w", zipfile.ZIP_DEFLATED) as archive:
            archive.write(build / "N-GAGE-QD-emu.exe", "N-GAGE-QD-emu.exe")
            if (build / "launcher.exe").is_file():
                archive.write(build / "launcher.exe", "launcher.exe")
            for name in ("README.md", "LICENSE.md"):
                archive.write(root / name, name)
            for name, rel in notices.items():
                path = deps / rel
                if path.is_file():
                    archive.write(path, "licenses/" + name)

        subprocess.run(
            ["git", "-C", str(root), "archive", "--format=zip", "--output=" + str(source), "HEAD"],
            check=True,
        )
        aaru = deps / "aaruformat-src"
        if (aaru / "CMakeLists.txt").is_file():
            with zipfile.ZipFile(source, "a", zipfile.ZIP_DEFLATED, allowZip64=True) as archive:
                for directory, dirs, files in os.walk(aaru):
                    dirs[:] = [name for name in dirs if name != ".git"]
                    for name in files:
                        if name != ".git":
                            path = Path(directory) / name
                            archive.write(path, (Path("third-party/aaruformat") / path.relative_to(aaru)).as_posix())

        binary.replace(output / binary.name)
        source.replace(output / source.name)
    print("Created Windows binary and source archives in", output)


if __name__ == "__main__":
    main()
