"""Copies the libraries that need changing to run on a Mac into build/."""
import re
import shutil
import sys
from pathlib import Path

tft, core, out = map(Path, sys.argv[1:])

# TFT_eSPI: the same drawing code, but font tables hold 64-bit pointers here.
shutil.rmtree(out / "tft", ignore_errors=True)
shutil.copytree(tft, out / "tft", ignore=shutil.ignore_patterns("examples", "Tools", "User_Setups/*"))
if (tft / "User_Setups/User_Custom_Fonts.h").exists():
    (out / "tft/User_Setups").mkdir(exist_ok=True)
    shutil.copy(tft / "User_Setups/User_Custom_Fonts.h", out / "tft/User_Setups")
for name in ("TFT_eSPI.cpp", "Extensions/Sprite.cpp"):
    p = out / "tft" / name
    s = p.read_text()
    s, a = re.subn(r"uint32_t flash_address", "uintptr_t flash_address", s)
    s, b = re.subn(r"flash_address = pgm_read_dword\(&chrtbl_f16\[uniCode\]\);",
                   "flash_address = (uintptr_t)chrtbl_f16[uniCode];", s)
    s, c = re.subn(r"flash_address = pgm_read_dword\( \(const void\*\)\(pgm_read_dword\( "
                   r"&\(fontdata\[font\]\.chartbl \) \) \+ uniCode\*sizeof\(void \*\)\) \);",
                   "flash_address = (uintptr_t)((const uint8_t* const*)fontdata[font].chartbl)[uniCode];", s)
    if not (a and b and c):
        sys.exit(f"{name} isn't the version of TFT_eSPI this expects (found {a}, {b}, {c}): update prepare.py")
    p.write_text(s)

(out / "core").mkdir(parents=True, exist_ok=True)
for f in ("WString", "Print", "Stream", "IPAddress"):
    shutil.copy(core / f"{f}.cpp", out / "core")
    shutil.copy(core / f"{f}.h", out / "core")
for f in ("Printable.h", "Client.h", "stdlib_noniso.c", "stdlib_noniso.h", "WCharacter.h"):
    shutil.copy(core / f, out / "core")
