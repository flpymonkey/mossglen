const STORAGE_KEY = 'mossglen_littlefs_v3';
const EPD_W = 400;
const EPD_H = 300;

// Warm e-paper pigment palette (matches physical CrowPanel 4.2" reflective e-ink)
const PAPER_RGB = [230, 227, 214]; // #e6e3d6
const INK_RGB   = [26, 27, 24];    // #1a1b18

let wasmModule = null;
let audioCtx = null;
let soundEnabled = true;
let ghostBuffer = new Float32Array(EPD_W * EPD_H).fill(1.0); // 1.0 = paper, 0.0 = ink

const canvas = document.getElementById('epd-canvas');
const ctx = canvas.getContext('2d');
const imageData = ctx.createImageData(EPD_W, EPD_H);

const flashOverlay = document.getElementById('epd-flash-overlay');
const bootOverlay = document.getElementById('boot-overlay');
const pwrLed = document.getElementById('pwr-led');
const refreshStatus = document.getElementById('refresh-status');
const serialOutput = document.getElementById('serial-output');
const serialDrawer = document.getElementById('serial-drawer');
const serialForm = document.getElementById('serial-form');
const serialInput = document.getElementById('serial-input');
const btnSound = document.getElementById('btn-sound');
const soundLabel = document.getElementById('sound-label');
const btnConsoleToggle = document.getElementById('btn-console-toggle');

// Piezo buzzer synthesizer (Web Audio API square-wave pulse matching Arduino tone())
function playPiezoTone(freq, durMs) {
  if (!soundEnabled || !freq || !durMs) return;
  try {
    if (!audioCtx) {
      const Ctx = window.AudioContext || window.webkitAudioContext;
      if (!Ctx) return;
      audioCtx = new Ctx();
    }
    if (audioCtx.state === 'suspended') {
      audioCtx.resume();
    }
    const osc = audioCtx.createOscillator();
    const gain = audioCtx.createGain();
    osc.type = 'triangle';
    osc.frequency.setValueAtTime(freq, audioCtx.currentTime);
    gain.gain.setValueAtTime(0.055, audioCtx.currentTime);
    gain.gain.exponentialRampToValueAtTime(0.001, audioCtx.currentTime + durMs / 1000);
    osc.connect(gain);
    gain.connect(audioCtx.destination);
    osc.start();
    osc.stop(audioCtx.currentTime + durMs / 1000 + 0.01);
  } catch {
    // Ignore autoplay errors before user gesture
  }
}

function appendSerial(text) {
  if (!serialOutput) return;
  serialOutput.textContent += text;
  if (serialOutput.textContent.length > 24000) {
    serialOutput.textContent = serialOutput.textContent.slice(-18000);
  }
  serialOutput.scrollTop = serialOutput.scrollHeight;
}

function bytesToBase64(bytes) {
  let bin = '';
  for (let i = 0; i < bytes.length; i++) bin += String.fromCharCode(bytes[i]);
  return btoa(bin);
}

function base64ToBytes(b64) {
  const bin = atob(b64);
  const out = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
  return out;
}

function pulseBusyLed(ms = 220) {
  pwrLed.classList.add('busy');
  clearTimeout(pulseBusyLed._t);
  pulseBusyLed._t = setTimeout(() => pwrLed.classList.remove('busy'), ms);
}

function renderFramebuffer(isFullRefresh) {
  if (!wasmModule) return;
  const fbPtr = wasmModule._emu_get_fb();
  const fb = wasmModule.HEAPU8.subarray(fbPtr, fbPtr + EPD_W * EPD_H);
  const dst = imageData.data;

  // Authentic e-paper ghosting: partial updates retain ~4.5% residual ink until full refresh
  for (let i = 0; i < EPD_W * EPD_H; i++) {
    const target = fb[i] ? 1.0 : 0.0;
    let level;
    if (isFullRefresh) {
      level = target;
      ghostBuffer[i] = target;
    } else {
      level = target === 1.0
        ? Math.min(1.0, 0.955 + ghostBuffer[i] * 0.045)
        : 0.0;
      ghostBuffer[i] = target === 0.0 ? 0.0 : Math.min(1.0, ghostBuffer[i] * 0.55 + 0.45);
    }

    const r = Math.round(INK_RGB[0] + (PAPER_RGB[0] - INK_RGB[0]) * level);
    const g = Math.round(INK_RGB[1] + (PAPER_RGB[1] - INK_RGB[1]) * level);
    const b = Math.round(INK_RGB[2] + (PAPER_RGB[2] - INK_RGB[2]) * level);
    const p = i * 4;
    dst[p] = r;
    dst[p + 1] = g;
    dst[p + 2] = b;
    dst[p + 3] = 255;
  }

  if (isFullRefresh) {
    pulseBusyLed(420);
    flashOverlay.classList.remove('flashing');
    void flashOverlay.offsetWidth;
    flashOverlay.classList.add('flashing');
    setTimeout(() => ctx.putImageData(imageData, 0, 0), 170);
  } else {
    pulseBusyLed(140);
    ctx.putImageData(imageData, 0, 0);
  }

  syncHudState();
}

function syncHudState() {
  if (!wasmModule) return;
  try {
    const jsonPtr = wasmModule._emu_get_state_json();
    const state = JSON.parse(wasmModule.UTF8ToString(jsonPtr));
    refreshStatus.textContent = `UC8276C · PARTIAL ${state.partialCount}/8`;

    document.querySelectorAll('[data-weather]').forEach((btn) => {
      const w = btn.getAttribute('data-weather').toUpperCase();
      btn.classList.toggle('active', w === state.weather);
    });
  } catch {
    // Ignore transient parse errors
  }
}

function pressButton(btnIdx, isLong = false) {
  if (!wasmModule) return;
  wasmModule._emu_button(btnIdx, isLong ? 1 : 0);
}

function sendSerialCmd(cmd) {
  if (!wasmModule || !cmd.trim()) return;
  appendSerial(`> ${cmd.trim()}\n`);
  wasmModule.ccall('emu_serial_cmd', null, ['string'], [cmd.trim()]);
}

function flashButtonVisual(el) {
  if (!el) return;
  el.classList.add('is-active');
  setTimeout(() => el.classList.remove('is-active'), 110);
}

// Host callbacks consumed by C++ EM_JS bridge
window.__mossglenHost = {
  onSerialLog(msg) {
    appendSerial(msg);
  },
  onTone(freq, durMs) {
    playPiezoTone(freq, durMs);
  },
  onFrameReady(isFullRefresh) {
    renderFramebuffer(isFullRefresh);
  },
  onStorageSave(bytes) {
    try {
      localStorage.setItem(STORAGE_KEY, bytesToBase64(bytes));
    } catch {
      // Ignore private browsing quota errors
    }
  },
  onStorageReset() {
    try {
      localStorage.removeItem(STORAGE_KEY);
    } catch {
      // Ignore
    }
  },
};

function bindControls() {
  const hwUp = document.getElementById('hw-up');
  const hwConf = document.getElementById('hw-conf');
  const hwDown = document.getElementById('hw-down');
  const hwMenu = document.getElementById('hw-menu');
  const hwExit = document.getElementById('hw-exit');
  const rotaryWheel = document.getElementById('rotary-wheel');

  hwUp.addEventListener('click', () => pressButton(0, false));
  hwConf.addEventListener('click', () => pressButton(1, false));
  hwDown.addEventListener('click', () => pressButton(2, false));
  hwMenu.addEventListener('click', () => pressButton(3, false));

  // Mouse wheel scrolling on the rotary wheel
  let lastWheelAt = 0;
  rotaryWheel.addEventListener('wheel', (e) => {
    e.preventDefault();
    const now = performance.now();
    if (now - lastWheelAt < 120) return;
    lastWheelAt = now;
    if (e.deltaY < 0) {
      flashButtonVisual(hwUp);
      pressButton(0, false);
    } else if (e.deltaY > 0) {
      flashButtonVisual(hwDown);
      pressButton(2, false);
    }
  }, { passive: false });

  // EXIT button with authentic 900ms long-press full refresh
  let exitTimer = null;
  let exitLongFired = false;

  const startExitHold = (e) => {
    e.preventDefault();
    exitLongFired = false;
    hwExit.classList.add('holding');
    exitTimer = setTimeout(() => {
      exitLongFired = true;
      hwExit.classList.remove('holding');
      pressButton(4, true);
    }, 900);
  };

  const endExitHold = () => {
    if (exitTimer) {
      clearTimeout(exitTimer);
      exitTimer = null;
    }
    hwExit.classList.remove('holding');
    if (!exitLongFired) {
      pressButton(4, false);
    }
    exitLongFired = false;
  };

  const cancelExitHold = () => {
    if (exitTimer) {
      clearTimeout(exitTimer);
      exitTimer = null;
    }
    hwExit.classList.remove('holding');
  };

  hwExit.addEventListener('pointerdown', startExitHold);
  hwExit.addEventListener('pointerup', endExitHold);
  hwExit.addEventListener('pointerleave', cancelExitHold);
  hwExit.addEventListener('pointercancel', cancelExitHold);

  // Keyboard shortcuts
  let escHoldTimer = null;
  let escLongFired = false;

  window.addEventListener('keydown', (e) => {
    if (document.activeElement === serialInput) return;
    if (e.metaKey || e.ctrlKey || e.altKey) return;

    if (e.key === 'ArrowUp' || e.key === 'w' || e.key === 'W') {
      e.preventDefault();
      flashButtonVisual(hwUp);
      pressButton(0, false);
    } else if (e.key === 'ArrowDown' || e.key === 's' || e.key === 'S') {
      e.preventDefault();
      flashButtonVisual(hwDown);
      pressButton(2, false);
    } else if (e.key === 'Enter' || e.key === ' ') {
      e.preventDefault();
      flashButtonVisual(hwConf);
      pressButton(1, false);
    } else if (e.key === 'm' || e.key === 'M') {
      e.preventDefault();
      flashButtonVisual(hwMenu);
      pressButton(3, false);
    } else if ((e.key === 'Escape' || e.key === 'Backspace') && !e.repeat) {
      e.preventDefault();
      escLongFired = false;
      hwExit.classList.add('holding');
      escHoldTimer = setTimeout(() => {
        escLongFired = true;
        hwExit.classList.remove('holding');
        pressButton(4, true);
      }, 900);
    }
  });

  window.addEventListener('keyup', (e) => {
    if (document.activeElement === serialInput) return;
    if (e.key === 'Escape' || e.key === 'Backspace') {
      if (escHoldTimer) {
        clearTimeout(escHoldTimer);
        escHoldTimer = null;
      }
      hwExit.classList.remove('holding');
      if (!escLongFired) {
        flashButtonVisual(hwExit);
        pressButton(4, false);
      }
      escLongFired = false;
    }
  });

  // Demo bar controls
  document.getElementById('warp-1h').addEventListener('click', () => sendSerialCmd('jump 1h'));
  document.getElementById('warp-6h').addEventListener('click', () => sendSerialCmd('jump 6h'));
  document.getElementById('warp-1d').addEventListener('click', () => sendSerialCmd('jump 1d'));
  document.getElementById('warp-3d').addEventListener('click', () => sendSerialCmd('jump 3d'));

  document.querySelectorAll('[data-weather]').forEach((btn) => {
    btn.addEventListener('click', () => {
      sendSerialCmd(`weather ${btn.getAttribute('data-weather')}`);
    });
  });

  document.getElementById('btn-step').addEventListener('click', () => sendSerialCmd('step'));
  document.getElementById('btn-refresh').addEventListener('click', () => sendSerialCmd('refresh'));

  // Sound toggle
  btnSound.addEventListener('click', () => {
    soundEnabled = !soundEnabled;
    btnSound.setAttribute('aria-pressed', String(soundEnabled));
    soundLabel.textContent = soundEnabled ? 'Piezo On' : 'Piezo Muted';
    if (wasmModule) wasmModule._emu_set_buzzer(soundEnabled ? 1 : 0);
    if (soundEnabled) playPiezoTone(740, 30);
  });

  // Serial console drawer toggle
  btnConsoleToggle.addEventListener('click', () => {
    const isHidden = serialDrawer.hidden;
    serialDrawer.hidden = !isHidden;
    btnConsoleToggle.setAttribute('aria-expanded', String(isHidden));
    if (isHidden) {
      serialOutput.scrollTop = serialOutput.scrollHeight;
      serialInput.focus();
    }
  });

  document.querySelectorAll('[data-cmd]').forEach((btn) => {
    btn.addEventListener('click', () => sendSerialCmd(btn.getAttribute('data-cmd')));
  });

  document.getElementById('btn-clear-serial').addEventListener('click', () => {
    serialOutput.textContent = '';
  });

  serialForm.addEventListener('submit', (e) => {
    e.preventDefault();
    const cmd = serialInput.value.trim();
    if (!cmd) return;
    serialInput.value = '';
    sendSerialCmd(cmd);
  });
}

async function boot() {
  bindControls();

  try {
    wasmModule = await window.createMossglenWasm({
      locateFile(path) {
        if (path.endsWith('.wasm')) return './wasm/mossglen.wasm';
        return path;
      },
    });

    // Restore saved LittleFS village from browser localStorage if valid
    let savePtr = 0;
    let saveLen = 0;
    try {
      const savedB64 = localStorage.getItem(STORAGE_KEY);
      const expectedSize = wasmModule._emu_get_save_size();
      if (savedB64) {
        const bytes = base64ToBytes(savedB64);
        if (bytes.length === expectedSize) {
          savePtr = wasmModule._malloc(bytes.length);
          wasmModule.HEAPU8.set(bytes, savePtr);
          saveLen = bytes.length;
        }
      }
    } catch {
      // Start fresh on storage error
    }

    wasmModule._emu_init(savePtr, saveLen);
    if (savePtr) wasmModule._free(savePtr);

    bootOverlay.classList.add('hidden');

    // Run firmware main loop tick every 500ms (matches 8s villager motion & 1h real-time progression)
    setInterval(() => {
      if (wasmModule) wasmModule._emu_tick();
    }, 500);
  } catch (err) {
    bootOverlay.textContent = `Boot failed: ${err.message}`;
    console.error(err);
  }
}

boot();
