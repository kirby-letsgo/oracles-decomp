#!/usr/bin/env bash
# Run under dbus-run-session on a Linux runner with PipeWire, WirePlumber and pipewire-pulse.
set -eu
image=$1
work=$(mktemp -d)
export XDG_RUNTIME_DIR="$work/runtime" XDG_CONFIG_HOME="$work/config" HOME="$work/home"
mkdir -p -m 700 "$XDG_RUNTIME_DIR" "$XDG_CONFIG_HOME" "$HOME/Downloads"
echo 'XDG_DOWNLOAD_DIR="$HOME/Downloads"' > "$XDG_CONFIG_HOME/user-dirs.dirs"
cd "$work"
pipewire >pipewire.log 2>&1 & server=$!
wireplumber >wireplumber.log 2>&1 & manager=$!
pipewire-pulse >pulse.log 2>&1 & pulse=$!
trap 'kill "$manager" "$pulse" "$server" 2>/dev/null || true' EXIT
for i in {1..50}; do pactl info >/dev/null 2>&1 && break; sleep .2; done
pactl load-module module-null-sink sink_name=probe_output
pactl set-default-sink probe_output
sleep 7
pactl list short sinks | tee before.txt
grep -q SUSPENDED before.txt
APPIMAGE_EXTRACT_AND_RUN=1 "$image" --audio-probe-selftest >app.log 2>&1 & game=$!
# Observe the output before the external tone so that it cannot account for the game signal.
for i in {1..100}; do
  report="$HOME/Downloads/Oracles-audio-test.txt"
  if test -f "$report" && grep -q frames_submitted "$report"; then break; fi
  sleep .1
done
pactl list short sinks | tee during.txt
grep -q RUNNING during.txt
timeout 5 parec --device=probe_output.monitor --rate=48000 --channels=1 --format=s16le --latency-msec=20 > capture.pcm || test "$?" = 124
wait "$game" || { cat app.log; cat "$report"; exit 1; }
cat app.log
cat "$report"
grep -Eq '^driver=(pipewire|pulseaudio)$' "$report"
grep -q 'external tone exit=0' "$report"
grep -Eq 'frames_submitted=[1-9][0-9]* peak=1200' "$report"
python3 - <<'PY'
from array import array
from pathlib import Path
import math
samples = array("h", Path("capture.pcm").read_bytes())
assert len(samples) > 48000 * 3, "Monitor capture cut short"
assert max(map(abs, samples[:24000])) > 100, "No game signal at the output before the external tone"
# The SDL stream plays a square wave near 480 Hz. Detect the independent 660 Hz chime.
size = 4800
def tone_level(start):
    block = samples[start:start + size]
    angle = 2 * math.pi * 660 / 48000
    x = sum(a * math.cos(angle * i) for i, a in enumerate(block))
    y = sum(a * math.sin(angle * i) for i, a in enumerate(block))
    return 2 * math.hypot(x, y) / size
levels = [tone_level(start) for start in range(0, len(samples) - size, size)]
assert max(levels) > max(100, 3 * levels[0]), "External tone missing at output"
assert max(map(abs, samples[-24000:])) > 100, "Game signal stopped after the chime"
print("Recorded SDL signal before and after the independent chime; chime amplitude =", round(max(levels)))
PY
