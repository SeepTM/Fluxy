"""Validate the delivered portable ZIP without launching the application."""
import hashlib
import struct
from pathlib import Path
import zipfile

archives = list(Path("deployment").glob("*windows64.zip")) + list(Path("deployment").glob("Fluxy-*-Windows-x64.zip"))
if len(archives) != 1:
    raise SystemExit(f"Expected one Windows x64 ZIP, found {archives}")
archive = archives[0]
with zipfile.ZipFile(archive) as package:
    damaged = package.testzip()
    if damaged:
        raise SystemExit(f"ZIP CRC check failed: {damaged}")
    names = set(package.namelist())
    if any(n.lower().endswith((".cmd", ".bat", ".lnk")) for n in names):
        raise SystemExit("Portable builds must launch Fluxy.exe directly")
    root = "Fluxy/" if "Fluxy/Fluxy.exe" in names else "nekobox/"
    names = {n[len(root):] for n in names if n.startswith(root)}
    required = {
        "Fluxy.exe", "nekobox_core.exe", "xray.exe",
        "Qt6Core.dll", "Qt6Gui.dll", "Qt6Widgets.dll",
        "platforms/qwindows.dll", "libcronet.dll",
        "srslist.json", "public/languages.txt", "WinDivert.dll", "WinDivert64.sys",
    }
    if "libstdc++-6.dll" not in names:
        required.update({"msvcp140.dll", "vcruntime140.dll"})
    missing = required - names
    if missing:
        raise SystemExit(f"Portable archive is missing: {sorted(missing)}")
    for name in required:
        if package.getinfo(root + name).file_size == 0:
            raise SystemExit(f"Empty required file: {name}")
    for name in names:
        if name.lower().endswith((".exe", ".dll")):
            with package.open(root + name) as binary:
                if binary.read(2) != b"MZ":
                    raise SystemExit(f"Invalid executable header: {name}")
    for name in ("Fluxy.exe", "nekobox_core.exe", "xray.exe"):
        with package.open(root + name) as binary:
            binary.seek(0x3C)
            pe_offset = struct.unpack("<I", binary.read(4))[0]
            binary.seek(pe_offset)
            if binary.read(4) != b"PE\0\0" or binary.read(2) != b"\x64\x86":
                raise SystemExit(f"Expected Windows x64 executable: {name}")
with archive.open("rb") as source:
    digest = hashlib.file_digest(source, "sha256").hexdigest()
archive.with_suffix(archive.suffix + ".sha256").write_text(
    f"{digest}  {archive.name}\n", encoding="ascii"
)
print(f"Verified {archive}: SHA-256 {digest}")
