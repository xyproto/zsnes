#!/bin/bash
set -u
BIN=${1:?debug-hooks build of zsnes}
ROM=${2:?a rom}
if [ ! -f "$ROM" ]; then
  echo "rewindcycle: $ROM absent (ROM fetch skipped?); skipping"
  exit 0
fi
home=$(mktemp -d)
trap 'rm -rf "$home"' EXIT

run() {
  env HOME="$home" XDG_CONFIG_HOME="$home/.config" \
    SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy "$@" \
    timeout -k 2 60 "$BIN" -v 0 -m -ds "$ROM" 2>&1 | grep -o 'hash=[0-9a-f]*' | head -1
}

run ZSNES_STATE_HASH=2 > /dev/null
sed -i 's/^KeyRewind=.*/KeyRewind=200/' "$home/.config/zsnes/zsnesl.cfg"

straight=$(run ZSNES_STATE_HASH=270)
rewound=$(run ZSNES_HOTKEY="rewind:300" ZSNES_STATE_HASH=390)
if [ -z "$straight" ]; then
  echo "FAIL: the game did not run"
  exit 1
elif [ "$straight" != "$rewound" ]; then
  echo "FAIL: straight $straight, rewound ${rewound:-crashed}"
  exit 1
fi
echo "PASS: a rewound game plays on like one that never was"
