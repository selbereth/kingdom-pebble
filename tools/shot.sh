#!/bin/bash
# usage: tools/shot.sh NAME [button ...]   (buttons: up down select back; e.g. "select down down select")
# Presses the buttons on the emery emulator (0.5s apart), then saves shots/NAME.png
. ~/.config/pebble/env.sh
cd "$(dirname "$0")/.."
name=$1; shift
for b in "$@"; do pebble emu-button click "$b" --emulator ${PLAT:-emery} >/dev/null 2>&1; sleep 0.6; done
pebble screenshot --no-open --emulator ${PLAT:-emery} shots/$name.png 2>&1 | grep -i "saved\|error"
