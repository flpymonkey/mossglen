# Mossglen Web Demo (CrowPanel 4.2" E-Paper Emulator)

Interactive browser emulator for **Mossglen** that compiles and runs the real ESP32-S3 C++ firmware (`firmware/src/sim.cpp` and `firmware/src/renderer.cpp`) in WebAssembly, complete with an emulated **Elecrow CrowPanel 4.2" (400×300)** 1-bit e-paper display, physical 3-way rotary switch, MENU/EXIT tactile buttons (with 900ms long-press full refresh), piezo buzzer audio, LittleFS `localStorage` persistence, and a 115200-baud USB serial console.

## Deploy to Vercel

1. Push this repository (or the `web-demo/` folder) to GitHub.
2. In [Vercel](https://vercel.com/new), import `flpymonkey/mossglen`.
3. Set **Root Directory** to `web-demo`.
4. Leave **Framework Preset** as `Vite` (`npm run build` → `dist/`).
5. Click **Deploy** — the precompiled `public/wasm/mossglen.wasm` and `public/wasm/mossglen.js` are included so Vercel requires no C++ or Emscripten toolchain during deployment.

## Local Development

```bash
cd web-demo
npm install
npm run dev
```

## Recompiling the C++ Firmware to WebAssembly

If you modify `firmware/src/sim.cpp` or `firmware/src/renderer.cpp`, rebuild the WASM bundle with Emscripten (`em++`):

```bash
cd web-demo
npm run build:wasm
```
