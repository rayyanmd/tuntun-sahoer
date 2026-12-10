#!/usr/bin/env bash
# Regenerates the Indonesian voice clips in data/audio/ (16 kHz mono 16-bit WAV).
# Needs macOS (say + afconvert) with the "Damayanti" voice installed.
# Names must match kAllClips in lib/ts_core/src/phrase.cpp.
# You can replace any file with your own recording of the same name and format.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="$ROOT/data/audio"
VOICE="${VOICE:-Damayanti}"
RATE="${RATE:-190}"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$OUT"

CLIPS=(
  "awas_halangan|awas, ada halangan"
  "depan_ada_orang|di depan ada orang"
  "awas_ada_mobil|awas, ada mobil"
  "awas_ada_motor|awas, ada motor"
  "tidak_ada|tidak ada apa-apa"
  "n0|nol"
  "n1|satu"
  "n2|dua"
  "n3|tiga"
  "n4|empat"
  "n5|lima"
  "n6|enam"
  "n7|tujuh"
  "n8|delapan"
  "n9|sembilan"
  "koma|koma"
  "meter|meter"
  "jarak_tidak_terbaca|jarak tidak terbaca"
  "sensor_error|sensor jarak bermasalah"
  "siap|siap"
  # Optional clips (floor-tilt drop-off & Edge Impulse stairs mode):
  # "awas|awas"
  # "turunan|turunan"
  # "tangga|tangga"
  # "naik|naik"
  # "turun|turun"
)

for entry in "${CLIPS[@]}"; do
  name="${entry%%|*}"
  text="${entry#*|}"
  say -v "$VOICE" -r "$RATE" -o "$TMP/clip.aiff" "$text"
  afconvert -f WAVE -d LEI16@16000 -c 1 "$TMP/clip.aiff" "$TMP/clip.wav"
  python3 -I "$ROOT/tools/process_voice.py" "$TMP/clip.wav" "$OUT/$name.wav"  # louder, clearer on a small speaker
  echo "  $name.wav  ($text)"
done
echo "Done: ${#CLIPS[@]} clips in $OUT"
