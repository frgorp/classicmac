(() => {
  'use strict';

  // Classic Macintosh ADB virtual keycodes mapped from DOM KeyboardEvent.code
  const CODE_TO_MAC_VK = {
    KeyA: 0x00, KeyS: 0x01, KeyD: 0x02, KeyF: 0x03, KeyH: 0x04, KeyG: 0x05,
    KeyZ: 0x06, KeyX: 0x07, KeyC: 0x08, KeyV: 0x09, KeyB: 0x0B, KeyQ: 0x0C,
    KeyW: 0x0D, KeyE: 0x0E, KeyR: 0x0F, KeyY: 0x10, KeyT: 0x11,
    Digit1: 0x12, Digit2: 0x13, Digit3: 0x14, Digit4: 0x15, Digit6: 0x16,
    Digit5: 0x17, Equal: 0x18, Digit9: 0x19, Digit7: 0x1A, Minus: 0x1B,
    Digit8: 0x1C, Digit0: 0x1D, BracketRight: 0x1E, KeyO: 0x1F, KeyU: 0x20,
    BracketLeft: 0x21, KeyI: 0x22, KeyP: 0x23, Enter: 0x24, KeyL: 0x25,
    KeyJ: 0x26, Quote: 0x27, KeyK: 0x28, Semicolon: 0x29, Backslash: 0x2A,
    Comma: 0x2B, Slash: 0x2C, KeyN: 0x2D, KeyM: 0x2E, Period: 0x2F,
    Tab: 0x30, Space: 0x31, Backquote: 0x32, Backspace: 0x33, Escape: 0x35,
    MetaLeft: 0x37, MetaRight: 0x37, ShiftLeft: 0x38, ShiftRight: 0x38,
    CapsLock: 0x39, AltLeft: 0x3A, AltRight: 0x3A, ControlLeft: 0x3B, ControlRight: 0x3B,
    NumpadDecimal: 0x41, NumpadMultiply: 0x43, NumpadAdd: 0x45, NumLock: 0x47,
    NumpadDivide: 0x4B, NumpadEnter: 0x4C, NumpadSubtract: 0x4E, NumpadEqual: 0x51,
    Numpad0: 0x52, Numpad1: 0x53, Numpad2: 0x54, Numpad3: 0x55, Numpad4: 0x56,
    Numpad5: 0x57, Numpad6: 0x58, Numpad7: 0x59, Numpad8: 0x5B, Numpad9: 0x5C,
    F5: 0x60, F6: 0x61, F7: 0x62, F3: 0x63, F8: 0x64, F9: 0x65, F11: 0x67,
    F10: 0x6D, F12: 0x6F, Insert: 0x72, Home: 0x73, PageUp: 0x74, Delete: 0x75,
    F4: 0x76, End: 0x77, F2: 0x78, PageDown: 0x79, F1: 0x7A,
    ArrowLeft: 0x7B, ArrowRight: 0x7C, ArrowDown: 0x7D, ArrowUp: 0x7E
  };

  const WALLPAPER_FILES = [
    'California Sunset.jpg',
    'Classic Blue Swirl.jpg',
    'Happy Mac Pattern.jpg',
    'Platinum Circuit.jpg',
    'Retro 6-Color Stripes.jpg',
    'Zen Pebbles.jpg'
  ];

  const MAC_AUDIO_RATE = 44100;

  const dom = {
    shell: document.getElementById('app-shell'),
    housing: document.getElementById('monitor-housing'),
    viewport: document.getElementById('canvas-viewport'),
    canvas: document.getElementById('mac-screen'),
    bootOverlay: document.getElementById('boot-overlay'),
    bootMessage: document.getElementById('boot-message'),
    bootBar: document.getElementById('boot-bar'),
    dropOverlay: document.getElementById('drop-overlay'),
    telemetryPill: document.getElementById('telemetry-pill'),
    statusText: document.getElementById('status-text'),
    perfReadout: document.getElementById('perf-readout'),
    persistState: document.getElementById('persist-state'),
    fileInput: document.getElementById('file-input'),
    btnOpen: document.getElementById('btn-open'),
    selLaunch: document.getElementById('sel-launch'),
    selDisplay: document.getElementById('sel-display'),
    selArch: document.getElementById('sel-arch'),
    btnCrt: document.getElementById('btn-crt'),
    btnAudio: document.getElementById('btn-audio'),
    btnStop: document.getElementById('btn-stop'),
    btnReset: document.getElementById('btn-reset'),
    btnFullscreen: document.getElementById('btn-fullscreen'),
    btnSaveDisk: document.getElementById('btn-save-disk')
  };

  const ctx2d = dom.canvas.getContext('2d', { alpha: false });
  let mod = null;
  let imgData = null;
  let imgW = 0;
  let imgH = 0;
  let rafId = 0;
  let lastTickMs = 0;
  let fpsCounter = 0;
  let fpsWindowStart = 0;
  let liveFps = 60;
  let uiUpdateAt = 0;

  // Input state
  let mouseDown = false;
  let lastClickTime = 0;
  let lastClickX = -999;
  let lastClickY = -999;
  const heldMacVks = new Set();

  // Audio state (44.1 kHz Web Audio mixer with linear resampling if host AudioContext is 48 kHz)
  let audioCtx = null;
  let audioNode = null;
  let audioMuted = false;
  let audioWasmPtr = 0;
  let audioWasmCap = 0;
  let audioTempIn = null;

  // Persistence state
  let idbfsReady = false;
  let syncInFlight = false;

  function setBootProgress(pct, msg) {
    if (dom.bootBar) dom.bootBar.style.width = `${Math.max(5, Math.min(100, pct))}%`;
    if (msg && dom.bootMessage) dom.bootMessage.textContent = msg;
  }

  function withCString(str, fn) {
    const len = mod.lengthBytesUTF8(str) + 1;
    const ptr = mod._malloc(len);
    try {
      mod.stringToUTF8(str, ptr, len);
      return fn(ptr);
    } finally {
      mod._free(ptr);
    }
  }

  function ensureDir(path) {
    try {
      mod.FS.mkdirTree(path);
    } catch (_) {
      // Directory already exists
    }
  }

  function setupWebAudio() {
    if (audioCtx) {
      if (audioCtx.state === 'suspended') {
        audioCtx.resume().catch(() => {});
      }
      return;
    }
    const AudioCtx = window.AudioContext || window.webkitAudioContext;
    if (!AudioCtx) return;

    try {
      audioCtx = new AudioCtx({ sampleRate: MAC_AUDIO_RATE });
    } catch (_) {
      audioCtx = new AudioCtx();
    }

    const bufFrames = 1024;
    const node = audioCtx.createScriptProcessor(bufFrames, 0, 1);
    const outRate = audioCtx.sampleRate || MAC_AUDIO_RATE;
    const ratio = MAC_AUDIO_RATE / outRate;

    node.onaudioprocess = (ev) => {
      const out = ev.outputBuffer.getChannelData(0);
      if (!mod || audioMuted) {
        out.fill(0);
        return;
      }
      const needSrc = Math.max(1, Math.ceil(out.length * ratio) + 2);
      if (needSrc > audioWasmCap) {
        if (audioWasmPtr) mod._free(audioWasmPtr);
        audioWasmCap = needSrc + 128;
        audioWasmPtr = mod._malloc(audioWasmCap * 4);
        audioTempIn = new Float32Array(audioWasmCap);
      }

      if (Math.abs(outRate - MAC_AUDIO_RATE) < 1) {
        mod._cm_audio_mix(audioWasmPtr, out.length);
        const view = new Float32Array(mod.HEAPF32.buffer, audioWasmPtr, out.length);
        out.set(view);
      } else {
        const srcCount = Math.max(2, Math.round(out.length * ratio));
        mod._cm_audio_mix(audioWasmPtr, srcCount);
        const src = new Float32Array(mod.HEAPF32.buffer, audioWasmPtr, srcCount);
        audioTempIn.set(src);
        for (let i = 0; i < out.length; ++i) {
          const pos = i * ratio;
          const idx = Math.min(srcCount - 2, Math.floor(pos));
          const frac = pos - idx;
          out[i] = audioTempIn[idx] * (1 - frac) + audioTempIn[idx + 1] * frac;
        }
      }
    };

    node.connect(audioCtx.destination);
    audioNode = node;
    if (audioCtx.state === 'suspended') {
      audioCtx.resume().catch(() => {});
    }
  }

  function unlockAudioOnce() {
    if (!audioMuted) setupWebAudio();
  }

  function syncIdbfs(populate) {
    if (!mod || !idbfsReady || syncInFlight) return Promise.resolve();
    syncInFlight = true;
    return new Promise((resolve) => {
      mod.FS.syncfs(populate, (err) => {
        syncInFlight = false;
        if (err) {
          dom.persistState.textContent = 'Save Err';
        } else {
          dom.persistState.textContent = populate ? 'IndexedDB Ready' : 'Saved to DB';
        }
        resolve();
      });
    });
  }

  async function initPersistence() {
    try {
      ensureDir('/persist');
      mod.FS.mount(mod.IDBFS, {}, '/persist');
      idbfsReady = true;
      await syncIdbfs(true);
      ensureDir('/persist/vfs');
      withCString('/persist/vfs', (p) => mod._cm_set_vfs_persist_dir(p));
    } catch (_) {
      idbfsReady = false;
      dom.persistState.textContent = 'Session RAM';
    }
  }

  async function fetchIntoMemfs(url, destPath) {
    try {
      const resp = await fetch(url);
      if (!resp.ok) return false;
      const buf = new Uint8Array(await resp.arrayBuffer());
      const slash = destPath.lastIndexOf('/');
      if (slash > 0) ensureDir(destPath.slice(0, slash));
      mod.FS.writeFile(destPath, buf);
      return true;
    } catch (_) {
      return false;
    }
  }

  async function preloadStaticAssets() {
    ensureDir('/wallpapers');
    ensureDir('/mac_apps');
    ensureDir('/drops');

    const tasks = WALLPAPER_FILES.map((name) =>
      fetchIntoMemfs(`wallpapers/${encodeURIComponent(name)}`, `/wallpapers/${name}`)
    );
    tasks.push(fetchIntoMemfs('mac_apps/IronCrusade_40K.pef', '/mac_apps/IronCrusade_40K.pef'));
    await Promise.all(tasks);
    if (mod) {
      mod._cm_rediscover_apps();
    }
  }

  function fitCanvasToViewport() {
    if (!dom.viewport || imgW <= 0 || imgH <= 0) return;
    const vw = dom.viewport.clientWidth;
    const vh = dom.viewport.clientHeight;
    if (vw <= 0 || vh <= 0) return;
    let scale = Math.min(vw / imgW, vh / imgH);
    // Snap to exact 1:1 / integer scale when close so 1px Chicago/Geneva bitmap fonts stay razor-sharp
    const intScale = Math.floor(scale);
    if (intScale >= 1 && (scale - intScale) / scale < 0.14) {
      scale = intScale;
    }
    const cssW = Math.max(1, Math.floor(imgW * scale));
    const cssH = Math.max(1, Math.floor(imgH * scale));
    dom.canvas.style.width = `${cssW}px`;
    dom.canvas.style.height = `${cssH}px`;
    dom.canvas.style.imageRendering = (scale >= 1.0) ? 'pixelated' : 'auto';
  }

  function presentFramebuffer() {
    const w = mod._cm_fb_width();
    const h = mod._cm_fb_height();
    const ptr = mod._cm_fb_ptr();
    if (!ptr || w <= 0 || h <= 0) return;

    if (w !== imgW || h !== imgH) {
      imgW = w;
      imgH = h;
      dom.canvas.width = w;
      dom.canvas.height = h;
      imgData = ctx2d.createImageData(w, h);
      fitCanvasToViewport();
    }

    const src = new Uint8ClampedArray(mod.HEAPU8.buffer, ptr, w * h * 4);
    imgData.data.set(src);
    ctx2d.putImageData(imgData, 0, 0);

    const hideCursor = mod._cm_is_cursor_hidden() === 0;
    dom.canvas.classList.toggle('hide-host-cursor', hideCursor);
  }

  function updateTelemetryUI(now) {
    if (now - uiUpdateAt < 250) return;
    uiUpdateAt = now;

    const appKind = mod._cm_is_app_running();
    const activeApp = mod.UTF8ToString(mod._cm_get_active_app()) || 'Mac OS 7.5.5';
    const ramMb = mod._cm_get_ram_mb();
    const mips = mod._cm_get_mips();
    const status = mod.UTF8ToString(mod._cm_get_status());

    if (appKind === 0) {
      dom.telemetryPill.textContent = `Mac OS 7.5.5 · ${ramMb} MB`;
    } else {
      const archLabel = appKind === 2 ? 'PPC' : '68k';
      const mipsStr = mips >= 0.1 ? ` · ${mips.toFixed(1)} MIPS` : '';
      dom.telemetryPill.textContent = `${activeApp} · ${ramMb} MB ${archLabel}${mipsStr}`;
    }
    dom.btnStop.hidden = (appKind === 0);

    if (status) {
      dom.statusText.textContent = status;
    }
    dom.perfReadout.textContent = `${liveFps} FPS · ${imgW}x${imgH}`;
  }

  function frameLoop(now) {
    rafId = requestAnimationFrame(frameLoop);
    if (!mod) return;

    // Pace to ~60 Hz so 120/144 Hz monitors don't double-speed Mac OS animations & games
    if (lastTickMs > 0 && (now - lastTickMs) < 14.5) {
      return;
    }
    lastTickMs = now;

    mod._cm_tick();
    presentFramebuffer();

    fpsCounter++;
    if (fpsWindowStart === 0) fpsWindowStart = now;
    if (now - fpsWindowStart >= 1000) {
      liveFps = Math.round((fpsCounter * 1000) / (now - fpsWindowStart));
      fpsCounter = 0;
      fpsWindowStart = now;
    }
    updateTelemetryUI(now);
  }

  function clientToMacCoords(clientX, clientY) {
    const rect = dom.canvas.getBoundingClientRect();
    const w = imgW || dom.canvas.width || 1024;
    const h = imgH || dom.canvas.height || 684;
    const relX = (clientX - rect.left) / Math.max(1, rect.width);
    const relY = (clientY - rect.top) / Math.max(1, rect.height);
    return {
      x: Math.max(0, Math.min(w - 1, Math.floor(relX * w))),
      y: Math.max(0, Math.min(h - 1, Math.floor(relY * h)))
    };
  }

  function keyEventToMacAscii(ev) {
    switch (ev.key) {
      case 'Enter': return 13;
      case 'Backspace': return 8;
      case 'Delete': return 127;
      case 'Escape': return 27;
      case 'Tab': return 9;
      case 'ArrowLeft': return 28;
      case 'ArrowRight': return 29;
      case 'ArrowUp': return 30;
      case 'ArrowDown': return 31;
      case 'Home': return 1;
      case 'End': return 4;
      case 'PageUp': return 11;
      case 'PageDown': return 12;
      default:
        if (ev.key && ev.key.length === 1) {
          const code = ev.key.charCodeAt(0);
          if (code >= 0x20 && code <= 0x7E) return code;
        }
        return 0;
    }
  }

  function releaseAllHeldKeys() {
    if (!mod) return;
    for (const vk of heldMacVks) {
      mod._cm_set_key_map_bit(vk, 0);
      mod._cm_key_up(0, vk);
    }
    heldMacVks.clear();
  }

  async function mountDroppedFiles(fileList) {
    if (!mod || !fileList || fileList.length === 0) return;
    unlockAudioOnce();
    ensureDir('/drops');

    let mountedCount = 0;
    for (let i = 0; i < fileList.length; ++i) {
      const file = fileList[i];
      const safeName = file.name.replace(/[/\\]/g, '_');
      const vfsPath = `/drops/${safeName}`;
      const bytes = new Uint8Array(await file.arrayBuffer());
      mod.FS.writeFile(vfsPath, bytes);
      const autoLaunch = (i === fileList.length - 1) ? 1 : 0;
      const ok = withCString(vfsPath, (p) => mod._cm_mount_file(p, autoLaunch));
      if (ok) mountedCount++;
    }

    presentFramebuffer();
    const status = mod.UTF8ToString(mod._cm_get_status());
    if (status) dom.statusText.textContent = status;
    else if (mountedCount > 0) dom.statusText.textContent = `Mounted ${mountedCount} file(s).`;
    dom.canvas.focus();
  }

  function bindCanvasEvents() {
    dom.canvas.addEventListener('contextmenu', (ev) => {
      ev.preventDefault();
      if (!mod) return;
      unlockAudioOnce();
      const pt = clientToMacCoords(ev.clientX, ev.clientY);
      mod._cm_mouse_right_click(pt.x, pt.y);
    });

    dom.canvas.addEventListener('mousedown', (ev) => {
      if (ev.button !== 0 || !mod) return;
      ev.preventDefault();
      dom.canvas.focus();
      unlockAudioOnce();

      const pt = clientToMacCoords(ev.clientX, ev.clientY);
      const now = performance.now();
      const isDbl = (now - lastClickTime <= 420) &&
                    Math.abs(pt.x - lastClickX) <= 6 &&
                    Math.abs(pt.y - lastClickY) <= 6;
      lastClickTime = isDbl ? 0 : now;
      lastClickX = pt.x;
      lastClickY = pt.y;
      mouseDown = true;

      const shift = ev.shiftKey ? 1 : 0;
      const cmd = (ev.metaKey || ev.ctrlKey) ? 1 : 0;
      mod._cm_mouse_down(pt.x, pt.y, shift, cmd, isDbl ? 1 : 0);
    });

    window.addEventListener('mousemove', (ev) => {
      if (!mod) return;
      if (!mouseDown && ev.target !== dom.canvas) return;
      const pt = clientToMacCoords(ev.clientX, ev.clientY);
      mod._cm_mouse_move(pt.x, pt.y, mouseDown ? 1 : 0);
    });

    window.addEventListener('mouseup', (ev) => {
      if (ev.button !== 0 || !mouseDown || !mod) return;
      mouseDown = false;
      const pt = clientToMacCoords(ev.clientX, ev.clientY);
      mod._cm_mouse_up(pt.x, pt.y);
    });

    dom.canvas.addEventListener('wheel', (ev) => {
      if (!mod) return;
      ev.preventDefault();
      const delta = ev.deltaY > 0 ? -1 : (ev.deltaY < 0 ? 1 : 0);
      if (delta !== 0) mod._cm_mouse_wheel(delta);
    }, { passive: false });

    // Touch tap/drag support on tablets
    dom.canvas.addEventListener('touchstart', (ev) => {
      if (!mod || ev.touches.length === 0) return;
      ev.preventDefault();
      unlockAudioOnce();
      const t = ev.touches[0];
      const pt = clientToMacCoords(t.clientX, t.clientY);
      mouseDown = true;
      mod._cm_mouse_down(pt.x, pt.y, 0, 0, 0);
    }, { passive: false });

    dom.canvas.addEventListener('touchmove', (ev) => {
      if (!mod || ev.touches.length === 0) return;
      ev.preventDefault();
      const t = ev.touches[0];
      const pt = clientToMacCoords(t.clientX, t.clientY);
      mod._cm_mouse_move(pt.x, pt.y, 1);
    }, { passive: false });

    dom.canvas.addEventListener('touchend', (ev) => {
      if (!mod || !mouseDown) return;
      ev.preventDefault();
      mouseDown = false;
      const t = ev.changedTouches[0];
      const pt = clientToMacCoords(t.clientX, t.clientY);
      mod._cm_mouse_up(pt.x, pt.y);
    }, { passive: false });

    // Keyboard routing (both real-time GetKeys KeyMap AND Event Queue keyDown/keyUp)
    window.addEventListener('keydown', (ev) => {
      if (!mod) return;
      const activeTag = document.activeElement ? document.activeElement.tagName : '';
      if (activeTag === 'SELECT' || activeTag === 'INPUT' || activeTag === 'TEXTAREA') return;
      if (ev.code === 'F12' || ((ev.ctrlKey || ev.metaKey) && ev.shiftKey && ev.code === 'KeyI')) return;

      unlockAudioOnce();
      const macVk = CODE_TO_MAC_VK[ev.code];
      const ascii = keyEventToMacAscii(ev);
      const isControlNav = (
        ev.code === 'Space' || ev.code === 'Tab' || ev.code === 'Backspace' ||
        ev.code === 'ArrowUp' || ev.code === 'ArrowDown' ||
        ev.code === 'ArrowLeft' || ev.code === 'ArrowRight'
      );
      if (isControlNav || ev.metaKey || ev.ctrlKey) {
        ev.preventDefault();
      }

      if (macVk !== undefined) {
        mod._cm_set_key_map_bit(macVk, 1);
        heldMacVks.add(macVk);
      }

      // Sync browser clipboard on Cmd/Ctrl+V before delivering keyDown
      const cmd = (ev.metaKey || ev.ctrlKey) ? 1 : 0;
      const shift = ev.shiftKey ? 1 : 0;
      if (cmd && ev.code === 'KeyV' && navigator.clipboard && navigator.clipboard.readText) {
        navigator.clipboard.readText().then((txt) => {
          withCString(txt || '', (p) => mod._cm_clipboard_set(p));
          mod._cm_key_down(ascii || 118, macVk !== undefined ? macVk : 0x09, shift, 1);
        }).catch(() => {
          mod._cm_key_down(ascii || 118, macVk !== undefined ? macVk : 0x09, shift, 1);
        });
        return;
      }

      if (ascii !== 0 || macVk !== undefined) {
        mod._cm_key_down(ascii, macVk !== undefined ? macVk : 0xFF, shift, cmd);
      }

      if (cmd && (ev.code === 'KeyC' || ev.code === 'KeyX') && navigator.clipboard && navigator.clipboard.writeText) {
        const copied = mod.UTF8ToString(mod._cm_clipboard_get());
        if (copied) navigator.clipboard.writeText(copied).catch(() => {});
      }
    });

    window.addEventListener('keyup', (ev) => {
      if (!mod) return;
      const macVk = CODE_TO_MAC_VK[ev.code];
      const ascii = keyEventToMacAscii(ev);
      if (macVk !== undefined) {
        mod._cm_set_key_map_bit(macVk, 0);
        heldMacVks.delete(macVk);
        mod._cm_key_up(ascii, macVk);
      }
    });

    window.addEventListener('blur', releaseAllHeldKeys);

    // Full-window drag-and-drop
    let dragDepth = 0;
    window.addEventListener('dragenter', (ev) => {
      ev.preventDefault();
      dragDepth++;
      dom.dropOverlay.hidden = false;
    });
    window.addEventListener('dragover', (ev) => {
      ev.preventDefault();
      if (ev.dataTransfer) ev.dataTransfer.dropEffect = 'copy';
    });
    window.addEventListener('dragleave', (ev) => {
      ev.preventDefault();
      dragDepth = Math.max(0, dragDepth - 1);
      if (dragDepth === 0) dom.dropOverlay.hidden = true;
    });
    window.addEventListener('drop', (ev) => {
      ev.preventDefault();
      dragDepth = 0;
      dom.dropOverlay.hidden = true;
      if (ev.dataTransfer && ev.dataTransfer.files && ev.dataTransfer.files.length > 0) {
        mountDroppedFiles(ev.dataTransfer.files);
      }
    });
  }

  function bindToolbarEvents() {
    dom.btnOpen.addEventListener('click', () => {
      unlockAudioOnce();
      dom.fileInput.value = '';
      dom.fileInput.click();
    });

    dom.fileInput.addEventListener('change', () => {
      if (dom.fileInput.files && dom.fileInput.files.length > 0) {
        mountDroppedFiles(dom.fileInput.files);
      }
    });

    dom.selLaunch.addEventListener('change', async () => {
      const val = dom.selLaunch.value;
      dom.selLaunch.value = '';
      if (!val || !mod) return;
      unlockAudioOnce();

      if (val.startsWith('ext:')) {
        const fname = val.slice(4);
        const target = `/mac_apps/${fname}`;
        try {
          mod.FS.stat(target);
        } catch (_) {
          dom.statusText.textContent = `Fetching ${fname}...`;
          await fetchIntoMemfs(`mac_apps/${encodeURIComponent(fname)}`, target);
        }
        withCString(target, (p) => mod._cm_mount_file(p, 1));
      } else if (val.startsWith('ppc:')) {
        withCString(val.slice(4), (p) => mod._cm_launch_ppc_demo(p));
      } else if (val.startsWith('68k:')) {
        withCString(val.slice(4), (p) => mod._cm_launch_68k_app(p));
      }
      presentFramebuffer();
      dom.canvas.focus();
    });

    dom.selDisplay.addEventListener('change', () => {
      if (!mod) return;
      const [res, mode] = dom.selDisplay.value.split(':');
      const [wStr, hStr] = res.split('x');
      const w = parseInt(wStr, 10) || 1024;
      const h = parseInt(hStr, 10) || 684;
      if (mode === 'color') {
        mod._cm_set_color_mode(1);
      } else if (mode === 'mono-paper') {
        mod._cm_set_color_mode(0);
        mod._cm_set_phosphor(2);
      } else {
        mod._cm_set_color_mode(0);
        mod._cm_set_phosphor(0);
      }
      mod._cm_set_resolution(w, h);
      presentFramebuffer();
      dom.canvas.focus();
    });

    dom.selArch.addEventListener('change', () => {
      if (!mod) return;
      mod._cm_set_arch_pref(parseInt(dom.selArch.value, 10) || 0);
      dom.canvas.focus();
    });

    dom.btnCrt.addEventListener('click', () => {
      const enabled = !dom.shell.classList.contains('crt-enabled');
      dom.shell.classList.toggle('crt-enabled', enabled);
      dom.btnCrt.setAttribute('aria-pressed', enabled ? 'true' : 'false');
      dom.canvas.focus();
    });

    dom.btnAudio.addEventListener('click', () => {
      audioMuted = !audioMuted;
      if (!audioMuted) setupWebAudio();
      if (mod) mod._cm_audio_set_muted(audioMuted ? 1 : 0);
      dom.btnAudio.textContent = audioMuted ? 'Sound: Off' : 'Sound: On';
      dom.btnAudio.setAttribute('aria-pressed', audioMuted ? 'true' : 'false');
      dom.canvas.focus();
    });

    dom.btnStop.addEventListener('click', () => {
      if (!mod) return;
      mod._cm_stop_app();
      presentFramebuffer();
      dom.canvas.focus();
    });

    dom.btnReset.addEventListener('click', () => {
      if (!mod) return;
      unlockAudioOnce();
      mod._cm_reset(0, 0);
      presentFramebuffer();
      dom.canvas.focus();
    });

    dom.btnFullscreen.addEventListener('click', () => {
      if (document.fullscreenElement) {
        document.exitFullscreen().catch(() => {});
      } else if (dom.housing.requestFullscreen) {
        dom.housing.requestFullscreen().catch(() => {});
      }
      dom.canvas.focus();
    });

    dom.btnSaveDisk.addEventListener('click', () => {
      syncIdbfs(false);
    });

    window.addEventListener('beforeunload', () => {
      if (idbfsReady && mod && !syncInFlight) {
        mod.FS.syncfs(false, () => {});
      }
    });

    // Periodic background flush to IndexedDB every 30s
    window.setInterval(() => {
      if (idbfsReady && mod && !syncInFlight) {
        syncIdbfs(false);
      }
    }, 30000);
  }

  async function applyQueryLaunchParams() {
    const params = new URLSearchParams(window.location.search);
    const demo = params.get('demo');
    if (!demo || !mod) return;

    if (demo === 'iron-crusade' || demo === 'ironcrusade') {
      await fetchIntoMemfs('mac_apps/IronCrusade_40K.pef', '/mac_apps/IronCrusade_40K.pef');
      withCString('/mac_apps/IronCrusade_40K.pef', (p) => mod._cm_mount_file(p, 1));
    } else if (demo.startsWith('68k:')) {
      withCString(demo.slice(4), (p) => mod._cm_launch_68k_app(p));
    } else {
      withCString(demo, (p) => mod._cm_launch_ppc_demo(p));
    }
    presentFramebuffer();
  }

  async function boot() {
    const params = new URLSearchParams(window.location.search);
    const fastBoot = params.get('fast') === '1' || params.has('demo');
    const mono = params.get('mono') === '1';
    let initW = 1024;
    let initH = 684;
    const resParam = params.get('res');
    if (resParam && /^\d+x\d+$/.test(resParam)) {
      const parts = resParam.split('x');
      initW = Math.max(512, parseInt(parts[0], 10));
      initH = Math.max(342, parseInt(parts[1], 10));
    }

    bindCanvasEvents();
    bindToolbarEvents();
    if (typeof ResizeObserver === 'function' && dom.viewport) {
      new ResizeObserver(() => fitCanvasToViewport()).observe(dom.viewport);
    }
    window.addEventListener('resize', fitCanvasToViewport);
    setBootProgress(20, 'Downloading WebAssembly core...');

    if (window.location.protocol === 'file:') {
      setBootProgress(100, 'Serve web/dist/ over HTTP (e.g. make wasm-serve or GitHub Pages) — browsers block fetch() of .wasm from file://.');
      return;
    }

    if (typeof window.createClassicMacModule !== 'function') {
      setBootProgress(100, 'classicmac.js not found — build web/dist first.');
      return;
    }

    try {
      mod = await window.createClassicMacModule({
        locateFile: (path) => path
      });
    } catch (err) {
      setBootProgress(100, `Failed to load WebAssembly: ${err && err.message ? err.message : err}`);
      return;
    }

    setBootProgress(58, 'Mounting virtual disk & wallpapers...');
    await Promise.all([initPersistence(), preloadStaticAssets()]);

    setBootProgress(86, 'Booting Mac OS 7.5.5...');
    mod._cm_init(initW, initH, mono ? 0 : 1, fastBoot ? 1 : 0);
    if (mono) {
      dom.selDisplay.value = '512x342:mono-crt';
    }
    await applyQueryLaunchParams();
    presentFramebuffer();

    setBootProgress(100, 'Ready');
    dom.bootOverlay.classList.add('is-hidden');
    window.classicMac = {
      module: mod,
      mountBytes: (filename, uint8Array, autoLaunch = true) => {
        ensureDir('/drops');
        const path = `/drops/${filename.replace(/[/\\]/g, '_')}`;
        mod.FS.writeFile(path, uint8Array);
        const ok = withCString(path, (p) => mod._cm_mount_file(p, autoLaunch ? 1 : 0));
        presentFramebuffer();
        return ok === 1;
      },
      launchPPCDemo: (name) => withCString(name, (p) => mod._cm_launch_ppc_demo(p)) === 1,
      launch68kApp: (name) => withCString(name, (p) => mod._cm_launch_68k_app(p)) === 1,
      stopApp: () => mod._cm_stop_app(),
      getStatus: () => mod.UTF8ToString(mod._cm_get_status()),
      getActiveApp: () => mod.UTF8ToString(mod._cm_get_active_app()),
      getRamMB: () => mod._cm_get_ram_mb(),
      getMips: () => mod._cm_get_mips()
    };

    dom.canvas.focus();
    rafId = requestAnimationFrame(frameLoop);
  }

  boot();
})();
