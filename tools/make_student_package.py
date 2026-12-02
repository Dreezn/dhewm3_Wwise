#!/usr/bin/env python3
"""Builds the student package from the current build (PROJECT_NOTES.md S-143).

Output: build/student_package/dhewm3_Wwise_student.zip (git-ignored: it holds binaries).
No Doom 3 data, no audio, no banks, no Wwise project: the lists below are the whole content,
and the script stops when another file type or a license key ends up in it.

Usage: python tools/make_student_package.py
"""
import glob
import pathlib
import shutil
import sys
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
BUILD = ROOT / "build" / "RelWithDebInfo"
SRC = ROOT / "tools" / "student_package"
OUT = ROOT / "build" / "student_package"
NAME = "dhewm3_Wwise_student"

BINARIES = """dhewm3.exe base.dll SDL2.dll OpenAL32.dll libcurl-4.dll libjpeg-8.dll libogg-0.dll
libvorbis-0.dll libvorbisenc-2.dll libvorbisfile-3.dll zlib1.dll""".split()
# Microsoft's redistributable runtime, so students need not install it
RUNTIME = "msvcp140.dll vcruntime140.dll vcruntime140_1.dll".split()
REDIST = "C:/Program Files/Microsoft Visual Studio/2022/*/VC/Redist/MSVC/*/x64/Microsoft.VC*.CRT"
ALLOWED = {".exe", ".dll", ".bat", ".txt", ".script", ".sndshd", ".mtr"}


def put(path, content):
    """Writes a text file with Windows line ends."""
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes("\r\n".join(content.splitlines()).encode("ascii", "replace") + b"\r\n")


def main():
    top = OUT / NAME
    if top.exists():
        shutil.rmtree(top)
    game = top / "game"
    game.mkdir(parents=True)

    for name in BINARIES:
        shutil.copy2(BUILD / name, game / name)
    redist = sorted(glob.glob(REDIST))
    if not redist:
        sys.exit("no Visual C++ redistributable folder: " + REDIST)
    for name in RUNTIME:
        shutil.copy2(pathlib.Path(redist[-1]) / name, game / name)

    for path in SRC.glob("*.bat"):
        put(top / path.name, path.read_text(encoding="ascii"))
    effects = (SRC / "effects_none.txt").read_text(encoding="ascii").strip()
    put(top / "README.txt", (SRC / "README.txt").read_text(encoding="ascii").replace("@EFFECTS@", effects))
    put(top / "COPYING.txt", (ROOT / "dhewm3" / "COPYING.txt").read_text(encoding="utf-8", errors="replace"))
    put(game / "base" / "wwise" / "Windows" / "banks.txt", (SRC / "banks.txt").read_text(encoding="ascii"))
    shutil.copytree(ROOT / "mods" / "flashlight", game / "mods" / "flashlight",
                    ignore=shutil.ignore_patterns("mounted_flashlight.txt"))

    files = sorted(p for p in top.rglob("*") if p.is_file())
    for path in files:
        if path.suffix.lower() not in ALLOWED:
            sys.exit(f"unexpected file in the package: {path}")
        if b"License" + b"Key" in path.read_bytes():
            sys.exit(f"license key property found in {path}")

    target = OUT / (NAME + ".zip")
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as z:
        for path in files:
            z.write(path, path.relative_to(OUT))
    print(f"{target}: {len(files)} files, {target.stat().st_size / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
