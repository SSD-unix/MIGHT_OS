#!/bin/sh
set -eu

cd "$(dirname "$0")/../build"
make ../browser/browser.elf ../user/wm/wm.elf
