#!/usr/bin/env python3
"""Records the voice's clips with Kokoro (Apache 2.0, runs offline) -> firmware/src/voice_clips.h
   pip install kokoro-onnx soundfile
   Model files from https://github.com/thewh1teagle/kokoro-onnx/releases (model-files-v1.0):
   kokoro-v1.0.int8.onnx and voices-v1.0.bin, in the folder KOKORO_DIR (default ../tts)."""
import os, re, sys
import numpy as np
from kokoro_onnx import Kokoro

D = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(D, "../firmware/src")
MODEL = os.environ.get("KOKORO_DIR", "/home/claude/tts")
VOICE, SPEED, RATE = os.environ.get("VOICE", "af_heart"), 1.0, 16000

ONES = "zero one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen seventeen eighteen nineteen".split()
TENS = "_ _ twenty thirty forty fifty sixty seventy eighty ninety".split()
def words(n):
    if n == 100: return "one hundred"
    if n < 20: return ONES[n]
    return TENS[n // 10] + ("" if n % 10 == 0 else "-" + ONES[n % 10])

ids = open(os.path.join(SRC, "voice_ids.h"), encoding="utf8").read()
phrases = re.findall(r'X\((V_\w+), "([^"]*)"\)', ids)
texts = [words(n) for n in range(101)] + [t for _, t in phrases]

k = Kokoro(os.path.join(MODEL, "kokoro-v1.0.int8.onnx"), os.path.join(MODEL, "voices-v1.0.bin"))

def mulaw(x):  # G.711 mu-law, 8 bit
    x = np.clip(x, -1, 1)
    y = np.sign(x) * np.log1p(255 * np.abs(x)) / np.log1p(255)
    return ((y + 1) / 2 * 255 + 0.5).astype(np.uint8)

def clip(text):
    s, sr = k.create(text, voice=VOICE, speed=SPEED, lang="en-us")
    s = np.asarray(s, dtype=np.float32)
    # trim silence, keep 40 ms either side
    a = np.where(np.abs(s) > 0.01)[0]
    if len(a): s = s[max(0, a[0] - sr // 25): a[-1] + sr // 25]
    n = int(len(s) * RATE / sr)  # resample to 16 kHz
    s = np.interp(np.linspace(0, len(s) - 1, n), np.arange(len(s)), s)
    peak = np.max(np.abs(s)) or 1
    return mulaw(s / peak * 0.9)

# Phrases are only ever added at the end of voice_ids.h, so the clips already in voice_clips.h keep
# their numbers: those are kept as they are, and only the new ones are recorded (ALL=1: every clip).
old = {}
path = os.path.join(SRC, "voice_clips.h")
if os.path.exists(path) and not os.environ.get("ALL"):
    for m in re.finditer(r"static const uint8_t VC(\d+)\[\] = \{([^}]*)\};", open(path).read()):
        old[int(m.group(1))] = np.array([int(v) for v in m.group(2).split(",")], dtype=np.uint8)

out = ["// Made by tools/make_voice.py (Kokoro, voice %s). 16 kHz, 8-bit mu-law. Do not edit." % VOICE,
       "#pragma once", "#include <stdint.h>", "#include \"voice_ids.h\"", ""]
total = 0
for i, t in enumerate(texts):
    c = old[i] if i in old else clip(t)
    total += len(c)
    rows = ",".join(str(int(b)) for b in c)
    out.append(f"static const uint8_t VC{i}[] = {{{rows}}};")
    if i not in old: print(f"{i:3} {len(c) / RATE:4.2f} s  {t}  (new)", file=sys.stderr)
out.append("struct VoiceClip { const uint8_t* data; uint32_t len; };")
out.append("static const VoiceClip VOICE_CLIPS[V_COUNT] = {" + ",".join(f"{{VC{i},sizeof(VC{i})}}" for i in range(len(texts))) + "};")
assert len(texts) == 101 + len(phrases)
open(os.path.join(SRC, "voice_clips.h"), "w").write("\n".join(out) + "\n")
print(total, "bytes,", round(total / RATE, 1), "s", file=sys.stderr)
