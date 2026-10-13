#!/usr/bin/env python3
"""One second of a 440 Hz sine, 16 kHz mono 16-bit: audio with no speech in it
(spec 065, the helper must answer it with no line)."""
import math
import struct
import sys
import wave

path = sys.argv[1] if len(sys.argv) > 1 else "tone-1s.wav"
with wave.open(path, "wb") as out:
    out.setnchannels(1)
    out.setsampwidth(2)
    out.setframerate(16000)
    out.writeframes(b"".join(struct.pack("<h", int(8000 * math.sin(2 * math.pi * 440 * i / 16000))) for i in range(16000)))
