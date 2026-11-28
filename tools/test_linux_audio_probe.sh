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
pactl list short sinks
APPIMAGE_EXTRACT_AND_RUN=1 "$image" --audio-probe-selftest >app.log 2>&1 & game=$!
# Observe the output before the external tone so that it cannot account for the game signal.
for i in {1..100}; do
  report="$HOME/Downloads/Oracles-audio-test.txt"
  if test -f "$report" && grep -q frames_submitted "$report"; then break; fi
  sleep .1
done
pactl list short sinks
timeout .5 parec --device=probe_output.monitor --rate=48000 --channels=1 --format=s16le --latency-msec=20 > capture.pcm || test "$?" = 124
wait "$game" || { cat app.log; cat "$report"; exit 1; }
cat "$report"
grep -Eq '^driver=(pipewire|pulseaudio)$' "$report"
grep -q 'external tone exit=0' "$report"
grep -Eq 'frames_submitted=[1-9][0-9]* peak=1200' "$report"
python3 - <<'PY'
from array import array
from pathlib import Path
samples = array("h", Path("capture.pcm").read_bytes())
assert samples and max(map(abs, samples)) > 100, "No game signal at the virtual output before the external tone"
print("Captured game signal before the external tone; peak =", max(map(abs, samples)))
PY
