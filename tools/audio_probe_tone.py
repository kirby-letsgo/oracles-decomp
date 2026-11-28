"""Write a short, quiet test chime for the independent audio client."""
import math
import struct
import sys
import wave

with wave.open(sys.argv[1], "wb") as out:
    out.setparams((1, 2, 48000, 0, "NONE", ""))
    for i in range(24000):
        envelope = min(1, i / 480, (23999 - i) / 480)
        out.writeframesraw(struct.pack("<h", round(1600 * envelope * math.sin(2 * math.pi * 660 * i / 48000))))
