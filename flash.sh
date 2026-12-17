#!/usr/bin/env bash
# Build and flash the plant assistant boards.
#
# Usage:
#   ./flash.sh uno       compile + upload the Arduino Uno (sensors, pump)
#   ./flash.sh k10       compile + upload the UNIHIKER K10 (screen, voice, Telegram, AI)
#   ./flash.sh all       both (needed after changing libraries/PlantProtocol)
#   ./flash.sh monitor   show what the Uno is measuring (Ctrl+C to stop)
#   ./flash.sh test      run all host unit tests
#   ./flash.sh voice     regenerate the plant's voice lines (then run: ./flash.sh k10)
#   ./flash.sh ports     list connected boards
#
# Which board to flash after editing:
#   plant_k10/* (including config.h)  -> k10
#   plant_node/plant_node.ino         -> uno
#   libraries/PlantProtocol/*         -> all
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

UNO_FQBN="arduino:avr:uno"
K10_FQBN="UNIHIKER:esp32:k10"
# Stable per-board paths: /dev/ttyACM0/1 can swap after replugging.
UNO_PORT="/dev/serial/by-id/usb-DFRobot_www.dfrobot.com__0043_434393431343516151B0-if00"
K10_PORT="/dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_DC:B4:D9:03:36:4C-if00"
K10_PLATFORM_FIX="$HOME/.arduino15/packages/UNIHIKER/hardware/esp32/0.0.5/platform.local.txt"

die() {
  echo "Error: $*" >&2
  exit 1
}

require_port() {
  local port="$1" name="$2"
  [[ -e "$port" ]] || die "$name not found at $port. Is it plugged in? Run: ./flash.sh ports"
}

flash_uno() {
  require_port "$UNO_PORT" "Arduino Uno"
  echo "==> Compiling Uno (plant_node)"
  arduino-cli compile -b "$UNO_FQBN" "$ROOT/plant_node"
  echo "==> Uploading Uno"
  arduino-cli upload -b "$UNO_FQBN" -p "$UNO_PORT" "$ROOT/plant_node"
}

flash_k10() {
  require_port "$K10_PORT" "UNIHIKER K10"
  [[ -f "$K10_PLATFORM_FIX" ]] ||
    die "missing $K10_PLATFORM_FIX (the UNIHIKER package was reinstalled). Recreate it before flashing the K10."
  echo "==> Compiling K10 (plant_k10), this takes 1-3 minutes"
  arduino-cli compile -b "$K10_FQBN" "$ROOT/plant_k10"
  echo "==> Uploading K10"
  arduino-cli upload -b "$K10_FQBN" -p "$K10_PORT" "$ROOT/plant_k10"
}

monitor_uno() {
  require_port "$UNO_PORT" "Arduino Uno"
  echo "==> Uno readings (Ctrl+C to stop)"
  stty -F "$UNO_PORT" 9600 raw -echo -hupcl
  cat "$UNO_PORT"
}

run_tests() {
  local out
  out="$(mktemp -d)"
  trap 'rm -rf "$out"' RETURN
  local failed=0
  cd "$ROOT/plant_k10/test"
  for src in *_test.cpp; do
    local bin="$out/${src%.cpp}"
    printf '%-28s ' "${src%.cpp}"
    if ! g++ -std=c++17 -Wall -Wextra -I.. -I../../libraries/PlantProtocol/src \
      -I../../libraries/ArduinoJson/src "$src" -o "$bin" || ! "$bin"; then
      failed=1
    fi
  done
  [[ $failed -eq 0 ]] || die "some tests failed"
}

regenerate_voice() {
  local tools="$ROOT/plant_k10/tools"
  [[ -x "$tools/.venv/bin/python" ]] ||
    die "voice tool not set up. Run: cd $tools && python3 -m venv .venv && .venv/bin/pip install edge-tts==7.4.2"
  (cd "$tools" && .venv/bin/python gen_voice.py)
  echo "==> Voice regenerated. Flash it with: ./flash.sh k10"
}

case "${1:-}" in
  uno) flash_uno ;;
  k10) flash_k10 ;;
  all) flash_uno && flash_k10 ;;
  monitor) monitor_uno ;;
  test) run_tests ;;
  voice) regenerate_voice ;;
  ports) arduino-cli board list; ls -l /dev/serial/by-id/ 2>/dev/null || true ;;
  *) sed -n '2,16p' "$0" | sed 's/^# \{0,1\}//'; exit 1 ;;
esac
