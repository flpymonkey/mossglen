#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
OUT_DIR="$SCRIPT_DIR/../public/wasm"

mkdir -p "$OUT_DIR"

echo "Compiling Mossglen C++ firmware (sim.cpp + renderer.cpp + emu_main.cpp) to WebAssembly..."

em++ -O2 \
  -std=c++17 \
  -DMOSSGLEN_EPD_SSD1683=0 \
  -I"$SCRIPT_DIR/shim" \
  -I"$ROOT_DIR/firmware/include" \
  "$ROOT_DIR/firmware/src/sim.cpp" \
  "$ROOT_DIR/firmware/src/renderer.cpp" \
  "$SCRIPT_DIR/emu_main.cpp" \
  -s MODULARIZE=1 \
  -s EXPORT_NAME="createMossglenWasm" \
  -s EXPORTED_FUNCTIONS='["_emu_init","_emu_button","_emu_serial_cmd","_emu_tick","_emu_get_fb","_emu_set_buzzer","_emu_get_state_json","_emu_get_save_size","_malloc","_free"]' \
  -s EXPORTED_RUNTIME_METHODS='["ccall","cwrap","UTF8ToString","stringToUTF8","lengthBytesUTF8","HEAPU8"]' \
  -s ALLOW_MEMORY_GROWTH=1 \
  -s INITIAL_MEMORY=16777216 \
  -s ENVIRONMENT=web \
  -o "$OUT_DIR/mossglen.js"

echo "Built: $OUT_DIR/mossglen.js and $OUT_DIR/mossglen.wasm"
ls -lh "$OUT_DIR/mossglen.js" "$OUT_DIR/mossglen.wasm"
