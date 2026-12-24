"""Check the SDK's DS window, the TWL overlay and the ARM7 stack."""
from pathlib import Path
import os
import subprocess

tool = Path(os.environ["WONDERFUL_TOOLCHAIN"]) / "toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-nm"

def table(core):
    listing = subprocess.check_output([tool, f"player/build/arm{core}.elf"], text=True)
    return {row[2]:int(row[0],16) for line in listing.splitlines() if len(row:=line.split())==3}

seven, nine = table(7), table(9)
room = seven["__sp_usr"] - seven["__end__"]
reserve = 0x2380000 - nine["__end__"]
assert room >= 16384 and reserve >= 8192
# Decoders and the drawer live in the DSi-only area. What is left up to the
# end of main RAM has to hold a song of 8 MiB for USB (experiments/usb).
assert nine["__twl_end__"] < 0x2760000
for name in ("Wifi_ConnectWfcAP","link_session","link_request","mbedtls_ssl_handshake","session"):
    assert nine["__end__"] <= nine[name] < nine["__twl_end__"], name
assert nine["session"] % 32 == 0
print("ARM7 gap to stack top:",room,"bytes")
print("ARM9 DS link window remaining:",reserve,"bytes, TWL static end:",hex(nine["__twl_end__"]),
      "room above:",0x3000000 - nine["__twl_end__"])
print("ARM9 network libraries, worker code and aligned transfer buffer in TWL area")
