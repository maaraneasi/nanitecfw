#!/usr/bin/env python3
"""Write the patch that forces the UI language at every boot: lang_patch.py CODE OUT

Settings loader (mod01): at 0x0307ac0a the saved language (buffer +0x10) is
loaded with ldrb.w r3,[sp,#0x2d8], then stored in the settings. Replace the
load with movs r3,#index; nop.
"""
import sys
from rknano_fw import LANGS

code, out = sys.argv[1], sys.argv[2]
if code not in LANGS:
    sys.exit("unknown UILANG %r; use one of: %s" % (code, " ".join(LANGS)))
with open(out, "w") as f:
    f.write("# force UI language: %s\n1:0307ac0a:%02x2300bf\n" % (code, LANGS.index(code)))
