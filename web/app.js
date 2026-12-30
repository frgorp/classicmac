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

  const APP_LABELS = {
    'iron-crusade': 'Iron Crusade 40K',
    'ironcrusade': 'Iron Crusade 40K',
    'raytrace-ppc': 'Raytracer',
    'mandelbrot-ppc': 'Mandelbrot',
    'cube3d-ppc': '3D Solid Renderer',
    'maze3d-ppc': '3D Maze',
    'plasma-ppc': 'Plasma & Fire Lab',
    'life-ppc': "Conway's Life",
    'synth-ppc': 'Synth & Scope',
    'particles-ppc': 'Particle Physics',
    'graphcalc-ppc': 'Graphing Calc',
    'quickdraw-ppc': 'QuickDraw Showcase',
    'asteroids-ppc': 'Space Rocks',
    'breakout-ppc': 'Brick Breaker',
    'blocks-ppc': 'Falling Blocks',
    'snake-ppc': 'Neon Snake',
    'reversi-ppc': 'Classic Reversi AI',
    'browser-ppc': 'MacWeb',
    '68k:qd': 'QuickDraw',
    '68k:bounce': 'Bounce',
    '68k:moire': 'Moire'
  };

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
    dropTitle: document.getElementById('drop-title'),
    dropModePill: document.getElementById('drop-mode-pill'),
    telemetryPill: document.getElementById('telemetry-pill'),
    statusText: document.getElementById('status-text'),
    perfReadout: document.getElementById('perf-readout'),
    persistState: document.getElementById('persist-state'),
    fileInput: document.getElementById('file-input'),
    btnOpen: document.getElementById('btn-open'),
    btnOpenUrl: document.getElementById('btn-open-url'),
    selLaunch: document.getElementById('sel-launch'),
    selDisplay: document.getElementById('sel-display'),
    selArch: document.getElementById('sel-arch'),
    btnStandalone: document.getElementById('btn-standalone'),
    btnCrt: document.getElementById('btn-crt'),
    btnAudio: document.getElementById('btn-audio'),
    btnStop: document.getElementById('btn-stop'),
    btnReset: document.getElementById('btn-reset'),
    btnFullscreen: document.getElementById('btn-fullscreen'),
    btnSaveDisk: document.getElementById('btn-save-disk'),
    standaloneBar: document.getElementById('standalone-bar'),
    standaloneAppName: document.getElementById('standalone-app-name'),
    standaloneBadge: document.getElementById('standalone-badge'),
    saBtnOpen: document.getElementById('sa-btn-open'),
    saBtnUrl: document.getElementById('sa-btn-url'),
    saBtnSaves: document.getElementById('sa-btn-saves'),
    saBtnCrt: document.getElementById('sa-btn-crt'),
    saBtnAudio: document.getElementById('sa-btn-audio'),
    saBtnFullscreen: document.getElementById('sa-btn-fullscreen'),
    saBtnDesktop: document.getElementById('sa-btn-desktop'),
    saBtnClose: document.getElementById('sa-btn-close'),
    standaloneLauncher: document.getElementById('standalone-launcher'),
    launcherNotice: document.getElementById('launcher-notice'),
    launcherDropzone: document.getElementById('launcher-dropzone'),
    launcherUrlForm: document.getElementById('launcher-url-form'),
    launcherUrlInput: document.getElementById('launcher-url-input'),
    launcherUrlSubmit: document.getElementById('launcher-url-submit'),
    launcherGrid: document.getElementById('launcher-grid'),
    btnBootDesktop: document.getElementById('btn-boot-desktop'),
    btnLauncherSaves: document.getElementById('btn-launcher-saves'),
    urlModal: document.getElementById('url-modal'),
    urlModalForm: document.getElementById('url-modal-form'),
    urlModalInput: document.getElementById('url-modal-input'),
    urlModalStatus: document.getElementById('url-modal-status'),
    urlModalSubmit: document.getElementById('url-modal-submit'),
    urlModalCancel: document.getElementById('url-modal-cancel'),
    urlModalClose: document.getElementById('url-modal-close'),
    urlModalCopy: document.getElementById('url-modal-copy'),
    savesModal: document.getElementById('saves-modal'),
    savesModalClose: document.getElementById('saves-modal-close'),
    savesDurabilityPill: document.getElementById('saves-durability-pill'),
    savesQuotaText: document.getElementById('saves-quota-text'),
    savesBtnPersist: document.getElementById('saves-btn-persist'),
    savesBtnSync: document.getElementById('saves-btn-sync'),
    savesModalStatus: document.getElementById('saves-modal-status'),
    savesList: document.getElementById('saves-list'),
    savesImportInput: document.getElementById('saves-import-input'),
    savesBtnImport: document.getElementById('saves-btn-import'),
    savesBtnExport: document.getElementById('saves-btn-export'),
    savesBtnClear: document.getElementById('saves-btn-clear'),
    savesBtnDone: document.getElementById('saves-btn-done')
  };

  // Presenter state: prefer WebGL1 sharp-bilinear shader (ported from src/shader_pipeline.cpp)
  // so fractional scales / HiDPI DPR never drop or double 1px Chicago/Geneva bitmap font stems!
  let gl = null;
  let glProg = null;
  let glTex = null;
  let glLocMacSize = null;
  let glLocResolution = null;
  let glTexW = 0;
  let glTexH = 0;
  let ctx2d = null;

  let mod = null;
  let imgData = null;
  let imgW = 0;
  let imgH = 0;
  let physW = 0;
  let physH = 0;
  let lastPresentedSeq = -1;
  let rafId = 0;
  let lastTickMs = 0;
  let fpsCounter = 0;
  let fpsWindowStart = 0;
  let liveFps = 60;
  let uiUpdateAt = 0;

  // Hardware-composited native OS cursor cache (zero-latency 120/240 Hz tracking!)
  let hwCursorCanvas = null;
  let hwCursorCtx = null;
  let hwCursorSmallCanvas = null;
  let hwCursorSmallCtx = null;
  let hwCursorSmallImg = null;
  const hwCursorCssCache = new Map();
  let lastCursorGen = -1;
  let lastCursorScale = 0;
  let lastAppliedCursorCss = '';
  let cachedCanvasRect = null;
  let pendingMouseMove = null;

  // Mode state
  let standaloneMode = false;
  let launcherOpen = false;
  let currentStandaloneLabel = '';
  let explicitResParam = null;
  let autoDesktopRes = true;
  let autoResizeTimer = 0;
  let prevAppRunning = 0;
  let fsBarHideTimer = 0;

  function initPresenter() {
    const attrs = {
      alpha: false,
      antialias: false,
      depth: false,
      stencil: false,
      preserveDrawingBuffer: false,
      powerPreference: 'high-performance'
    };
    const ctx = dom.canvas.getContext('webgl', attrs) || dom.canvas.getContext('experimental-webgl', attrs);
    if (ctx) {
      const vsSrc = [
        'attribute vec2 aPos;',
        'varying vec2 vUV;',
        'void main() {',
        '  vUV = vec2(aPos.x * 0.5 + 0.5, 0.5 - aPos.y * 0.5);',
        '  gl_Position = vec4(aPos, 0.0, 1.0);',
        '}'
      ].join('\n');
      const fsSrc = [
        'precision mediump float;',
        'uniform sampler2D uTex;',
        'uniform vec2 uMacSize;',
        'uniform vec2 uResolution;',
        'varying vec2 vUV;',
        'void main() {',
        '  vec2 sampleUV = vUV;',
        '  if (uMacSize.x > 0.0 && uResolution.x > 0.0) {',
        '    vec2 scale = uResolution / uMacSize;',
        '    vec2 p = vUV * uMacSize - 0.5;',
        '    vec2 fl = floor(p);',
        '    vec2 fr = p - fl;',
        '    vec2 smoothFr = clamp((fr - 0.5) * scale + 0.5, 0.0, 1.0);',
        '    sampleUV = clamp((fl + 0.5 + smoothFr) / uMacSize, 0.0, 1.0);',
        '  }',
        '  gl_FragColor = vec4(texture2D(uTex, sampleUV).rgb, 1.0);',
        '}'
      ].join('\n');
      const compile = (type, src) => {
        const s = ctx.createShader(type);
        ctx.shaderSource(s, src);
        ctx.compileShader(s);
        if (!ctx.getShaderParameter(s, ctx.COMPILE_STATUS)) {
          ctx.deleteShader(s);
          return null;
        }
        return s;
      };
      const vs = compile(ctx.VERTEX_SHADER, vsSrc);
      const fs = compile(ctx.FRAGMENT_SHADER, fsSrc);
      if (vs && fs) {
        const prog = ctx.createProgram();
        ctx.attachShader(prog, vs);
        ctx.attachShader(prog, fs);
        ctx.linkProgram(prog);
        ctx.deleteShader(vs);
        ctx.deleteShader(fs);
        if (ctx.getProgramParameter(prog, ctx.LINK_STATUS)) {
          gl = ctx;
          glProg = prog;
          gl.useProgram(glProg);
          const buf = gl.createBuffer();
          gl.bindBuffer(gl.ARRAY_BUFFER, buf);
          gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 1, -1, -1, 1, 1, 1]), gl.STATIC_DRAW);
          const aPos = gl.getAttribLocation(glProg, 'aPos');
          gl.enableVertexAttribArray(aPos);
          gl.vertexAttribPointer(aPos, 2, gl.FLOAT, false, 0, 0);
          glLocMacSize = gl.getUniformLocation(glProg, 'uMacSize');
          glLocResolution = gl.getUniformLocation(glProg, 'uResolution');
          const uTex = gl.getUniformLocation(glProg, 'uTex');
          gl.uniform1i(uTex, 0);
          glTex = gl.createTexture();
          gl.bindTexture(gl.TEXTURE_2D, glTex);
          gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
          gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
          gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
          gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
          gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
          return;
        }
        ctx.deleteProgram(prog);
      }
    }
    ctx2d = dom.canvas.getContext('2d', { alpha: false });
  }

  function computeAutoDesktopSize() {
    const vw = dom.viewport ? dom.viewport.clientWidth : window.innerWidth;
    const vh = dom.viewport ? dom.viewport.clientHeight : (window.innerHeight - 80);
    const w = Math.max(512, Math.min(1600, Math.floor(vw) & ~1));
    const h = Math.max(342, Math.min(1050, Math.floor(vh)));
    return { w, h };
  }

  function maybeApplyAutoDesktopSize() {
    if (!mod || !autoDesktopRes || standaloneMode || mod._cm_is_app_running() !== 0) return;
    const sz = computeAutoDesktopSize();
    if (sz.w !== mod._cm_fb_width() || sz.h !== mod._cm_fb_height()) {
      mod._cm_set_resolution(sz.w, sz.h);
      presentFramebuffer();
    }
  }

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

  // Persistence & remote download state
  let idbfsReady = false;
  let storagePersisted = false;
  let syncInFlight = false;
  let syncQueued = false;
  let syncDebounceTimer = 0;
  let lastObservedPersistSeq = 0;
  let lastSyncedPersistSeq = 0;
  let lastFlushPollMs = 0;
  let clearConfirmArmed = false;
  let activeUrlAbort = null;
  let lastOpenedUrl = '';
  const MAX_REMOTE_BYTES = 128 * 1024 * 1024;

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

  function replaceUrlQuery(queryStr) {
    try {
      if (window.location.protocol === 'file:' || !window.history || !window.history.replaceState) return;
      const base = window.location.pathname;
      const next = queryStr ? `${base}?${queryStr}` : base;
      window.history.replaceState(null, '', next);
    } catch (_) {
      // Ignore history API restrictions
    }
  }

  function parseResParam(raw) {
    if (!raw || !/^\d+x\d+$/.test(raw)) return null;
    const parts = raw.split('x');
    return {
      w: Math.max(512, parseInt(parts[0], 10)),
      h: Math.max(342, parseInt(parts[1], 10))
    };
  }

  function defaultStandaloneSize(spec) {
    if (explicitResParam) return explicitResParam;
    if (spec && spec.startsWith('68k:')) return { w: 512, h: 342 };
    return { w: 640, h: 500 };
  }

  function syncModeClasses() {
    dom.shell.classList.toggle('mode-standalone', standaloneMode);
    dom.shell.classList.toggle('launcher-open', standaloneMode && launcherOpen);
    dom.standaloneLauncher.hidden = !(standaloneMode && launcherOpen);
    dom.saBtnClose.hidden = launcherOpen || !(mod && mod._cm_is_app_running() !== 0);
    if (dom.dropModePill) {
      dom.dropModePill.textContent = standaloneMode
        ? 'Mode: Direct Standalone App (No VM boot)'
        : 'Mode: Mac OS 7.5.5 Desktop';
    }
    if (dom.dropTitle) {
      dom.dropTitle.textContent = standaloneMode
        ? 'Drop Classic Mac App to Run Directly'
        : 'Drop Classic Mac Software to Mount & Launch';
    }
    if (standaloneMode && launcherOpen) {
      dom.standaloneAppName.textContent = 'Direct App Launcher';
      dom.standaloneBadge.textContent = 'Zero-VM HLE';
    }
    fitCanvasToViewport();
  }

  function syncAudioButtons() {
    const label = audioMuted ? 'Sound: Off' : 'Sound: On';
    dom.btnAudio.textContent = label;
    dom.btnAudio.setAttribute('aria-pressed', audioMuted ? 'true' : 'false');
    dom.saBtnAudio.textContent = audioMuted ? 'Muted' : 'Sound';
    dom.saBtnAudio.setAttribute('aria-pressed', audioMuted ? 'true' : 'false');
  }

  function syncCrtButtons(enabled) {
    dom.shell.classList.toggle('crt-enabled', enabled);
    dom.btnCrt.setAttribute('aria-pressed', enabled ? 'true' : 'false');
    dom.saBtnCrt.setAttribute('aria-pressed', enabled ? 'true' : 'false');
  }

  function showLauncherNotice(msg, isError = false) {
    if (!dom.launcherNotice) return;
    dom.launcherNotice.classList.toggle('is-error', Boolean(isError));
    if (msg) {
      dom.launcherNotice.textContent = msg;
      dom.launcherNotice.hidden = false;
    } else {
      dom.launcherNotice.textContent = '';
      dom.launcherNotice.hidden = true;
    }
  }

  function setUrlModalStatus(msg, isError = false) {
    if (!dom.urlModalStatus) return;
    dom.urlModalStatus.classList.toggle('is-error', Boolean(isError));
    if (msg) {
      dom.urlModalStatus.textContent = msg;
      dom.urlModalStatus.hidden = false;
    } else {
      dom.urlModalStatus.textContent = '';
      dom.urlModalStatus.hidden = true;
    }
  }

  function isUrlModalOpen() {
    return Boolean(dom.urlModal && !dom.urlModal.hidden);
  }

  function isSavesModalOpen() {
    return Boolean(dom.savesModal && !dom.savesModal.hidden);
  }

  function setSavesModalStatus(msg, isError = false) {
    if (!dom.savesModalStatus) return;
    dom.savesModalStatus.classList.toggle('is-error', Boolean(isError));
    if (msg) {
      dom.savesModalStatus.textContent = msg;
      dom.savesModalStatus.hidden = false;
    } else {
      dom.savesModalStatus.textContent = '';
      dom.savesModalStatus.hidden = true;
    }
  }

  function openUrlModal(prefill) {
    if (!dom.urlModal) return;
    releaseAllHeldKeys();
    setUrlModalStatus('');
    dom.urlModal.hidden = false;
    if (dom.urlModalInput) {
      dom.urlModalInput.value = prefill !== undefined ? prefill : lastOpenedUrl;
      dom.urlModalInput.focus();
      dom.urlModalInput.select();
    }
  }

  function closeUrlModal() {
    if (activeUrlAbort) {
      activeUrlAbort.abort();
      activeUrlAbort = null;
    }
    if (dom.urlModal) dom.urlModal.hidden = true;
    if (dom.urlModalSubmit) dom.urlModalSubmit.disabled = false;
    if (dom.launcherUrlSubmit) dom.launcherUrlSubmit.disabled = false;
    if (!launcherOpen && dom.canvas) dom.canvas.focus();
  }

  function formatBytes(n) {
    if (n >= 1024 * 1024) return `${(n / (1024 * 1024)).toFixed(1)} MB`;
    if (n >= 1024) return `${Math.round(n / 1024)} KB`;
    return `${n} B`;
  }

  function parseRemoteUrl(rawInput) {
    const trimmed = String(rawInput || '').trim();
    if (!trimmed) throw new Error('Please enter a URL to a Classic Mac binary or archive.');
    let parsed;
    try {
      parsed = new URL(trimmed, window.location.href);
    } catch (_) {
      throw new Error('Invalid URL. Example: https://example.com/MyApp.sit.zip');
    }
    if (parsed.protocol !== 'http:' && parsed.protocol !== 'https:' && parsed.protocol !== 'blob:') {
      throw new Error(`Unsupported URL scheme "${parsed.protocol}" (use http:// or https://).`);
    }
    return parsed;
  }

  function inferFilenameFromUrl(parsedUrl, contentDisposition, explicitName) {
    const sanitize = (raw) => {
      if (!raw) return '';
      let s = String(raw).trim().replace(/^["']|["']$/g, '');
      const slash = Math.max(s.lastIndexOf('/'), s.lastIndexOf('\\'));
      if (slash >= 0) s = s.slice(slash + 1);
      s = s.replace(/[\x00-\x1F\x7F]/g, '').trim();
      return s;
    };
    if (explicitName) {
      const clean = sanitize(explicitName);
      if (clean) return clean;
    }
    if (contentDisposition) {
      const starMatch = /filename\*\s*=\s*(?:UTF-8''|utf-8'')([^;\r\n]+)/i.exec(contentDisposition);
      if (starMatch) {
        try {
          const clean = sanitize(decodeURIComponent(starMatch[1].trim()));
          if (clean) return clean;
        } catch (_) {}
      }
      const plainMatch = /filename\s*=\s*("([^"]+)"|([^;\r\n]+))/i.exec(contentDisposition);
      if (plainMatch) {
        const clean = sanitize(plainMatch[2] || plainMatch[3]);
        if (clean) return clean;
      }
    }
    for (const key of ['file', 'filename', 'download', 'name']) {
      const val = parsedUrl.searchParams.get(key);
      if (val && val.includes('.')) {
        const clean = sanitize(val);
        if (clean) return clean;
      }
    }
    const seg = parsedUrl.pathname.split('/').filter(Boolean).pop() || '';
    if (seg) {
      try {
        const clean = sanitize(decodeURIComponent(seg));
        if (clean) return clean;
      } catch (_) {
        const clean = sanitize(seg);
        if (clean) return clean;
      }
    }
    return 'remote_binary.bin';
  }

  function buildShareUrlForRemote(rawUrl) {
    const base = `${window.location.origin}${window.location.pathname}`;
    const q = new URLSearchParams();
    if (!standaloneMode) q.set('mode', 'desktop');
    q.set('url', rawUrl.trim());
    return `${base}?${q.toString()}`;
  }

  function openStandaloneLauncher(noticeText, updateUrl = true) {
    standaloneMode = true;
    launcherOpen = true;
    currentStandaloneLabel = '';
    showLauncherNotice(noticeText || '');
    dom.bootOverlay.classList.add('is-hidden');
    if (mod) {
      mod._cm_set_single_app_mode(1);
    }
    syncModeClasses();
    if (updateUrl) replaceUrlQuery('mode=app');
  }

  function enterStandaloneRunning(label) {
    standaloneMode = true;
    launcherOpen = false;
    if (label) currentStandaloneLabel = label;
    showLauncherNotice('');
    dom.bootOverlay.classList.add('is-hidden');
    if (mod) {
      mod._cm_set_single_app_mode(1);
      mod._cm_clear_single_app_exit();
    }
    syncModeClasses();
    updateTelemetryUI(performance.now() + 300);
    dom.canvas.focus();
  }

  async function switchToFullDesktop() {
    const appRunning = mod && mod._cm_is_app_running() !== 0;
    const wasOnLauncher = standaloneMode && launcherOpen;
    standaloneMode = false;
    launcherOpen = false;
    showLauncherNotice('');
    if (mod) {
      mod._cm_set_single_app_mode(0);
      if (wasOnLauncher || !appRunning) {
        if (autoDesktopRes) {
          const sz = computeAutoDesktopSize();
          mod._cm_init(sz.w, sz.h, 1, 1);
          dom.selDisplay.value = 'auto:color';
        } else {
          const sz = explicitResParam || { w: 1024, h: 684 };
          mod._cm_init(sz.w, sz.h, 1, 1);
        }
      }
      mountPersistDocsVolume(false);
      presentFramebuffer();
    }
    syncModeClasses();
    replaceUrlQuery('mode=desktop');
    dom.canvas.focus();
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

    const bufFrames = 2048;
    const node = audioCtx.createScriptProcessor(bufFrames, 0, 1);
    const outRate = audioCtx.sampleRate || MAC_AUDIO_RATE;
    const ratio = MAC_AUDIO_RATE / outRate;

    node.onaudioprocess = (ev) => {
      const out = ev.outputBuffer.getChannelData(0);
      if (!mod || audioMuted || (mod._cm_audio_is_active && mod._cm_audio_is_active() === 0)) {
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

  function updatePersistBadge(transientLabel) {
    if (!dom.persistState) return;
    if (transientLabel) {
      dom.persistState.textContent = transientLabel;
      return;
    }
    if (!idbfsReady) {
      dom.persistState.textContent = 'Session RAM';
      return;
    }
    const count = listSavedFiles().length;
    dom.persistState.textContent = count > 0 ? `Saved Files (${count})` : 'App Storage';
  }

  function syncIdbfs(populate) {
    if (!mod || !idbfsReady) return Promise.resolve();
    if (syncInFlight) {
      if (!populate) syncQueued = true;
      return Promise.resolve();
    }
    syncInFlight = true;
    const seqAtStart = mod._cm_persist_seq ? mod._cm_persist_seq() : lastObservedPersistSeq;
    if (!populate) updatePersistBadge('Saving...');
    return new Promise((resolve) => {
      mod.FS.syncfs(populate, (err) => {
        syncInFlight = false;
        if (err) {
          updatePersistBadge('Save Err');
        } else {
          lastSyncedPersistSeq = seqAtStart;
          updatePersistBadge('');
        }
        if (syncQueued) {
          syncQueued = false;
          syncIdbfs(false).then(resolve);
        } else {
          resolve();
        }
      });
    });
  }

  function schedulePersistSync(immediate = false, force = false) {
    if (!mod || !idbfsReady) return;
    const seq = mod._cm_flush_saves
      ? mod._cm_flush_saves()
      : (mod._cm_persist_seq ? mod._cm_persist_seq() : lastObservedPersistSeq);
    lastObservedPersistSeq = seq;
    if (!force && seq === lastSyncedPersistSeq && !syncQueued) return;
    window.clearTimeout(syncDebounceTimer);
    if (immediate) {
      syncIdbfs(false);
    } else {
      updatePersistBadge('Saving...');
      syncDebounceTimer = window.setTimeout(() => {
        syncIdbfs(false);
      }, 250);
    }
  }

  function mountPersistDocsVolume(openWindow = false) {
    if (!mod || !mod._cm_mount_persist_volume) return;
    ensureDir('/persist/Documents');
    withCString('/persist/Documents', (dp) => {
      withCString('Saved Files', (np) => {
        mod._cm_mount_persist_volume(dp, np, openWindow ? 1 : 0);
      });
    });
  }

  async function requestDurableStorage(interactive = false) {
    if (!navigator.storage) return false;
    try {
      if (typeof navigator.storage.persisted === 'function') {
        storagePersisted = await navigator.storage.persisted();
      }
      if (!storagePersisted && typeof navigator.storage.persist === 'function') {
        storagePersisted = await navigator.storage.persist();
      }
      if (interactive && isSavesModalOpen()) {
        await refreshSavesModal();
        setSavesModalStatus(
          storagePersisted
            ? 'Browser granted durable Application Storage — saves will not be auto-evicted.'
            : 'Browser kept best-effort storage (still persisted in IndexedDB; bookmarking or installing helps grant durable storage).',
          false
        );
      }
    } catch (_) {
      // Ignore StorageManager permission errors
    }
    return storagePersisted;
  }

  async function initPersistence() {
    try {
      ensureDir('/persist');
      mod.FS.mount(mod.IDBFS, {}, '/persist');
      idbfsReady = true;
      await syncIdbfs(true);
      ensureDir('/persist/vfs');
      ensureDir('/persist/Documents');
      withCString('/persist/vfs', (p) => mod._cm_set_vfs_persist_dir(p));
      if (mod._cm_persist_seq) {
        lastObservedPersistSeq = mod._cm_persist_seq();
        lastSyncedPersistSeq = lastObservedPersistSeq;
      }
      requestDurableStorage(false);
      updatePersistBadge('');
    } catch (_) {
      idbfsReady = false;
      updatePersistBadge('Session RAM');
    }
  }

  // ---- Saved Files Inspection, MacBinary II Packaging, ZIP Export & Import ----
  function decodeFourCC(bytes, off) {
    let s = '';
    for (let i = 0; i < 4; ++i) {
      const c = bytes[off + i] || 0;
      s += (c >= 0x20 && c <= 0x7E) ? String.fromCharCode(c) : '?';
    }
    return s;
  }

  function crc16Ccitt(bytes, len) {
    let crc = 0;
    for (let i = 0; i < len; ++i) {
      crc ^= (bytes[i] << 8);
      for (let b = 0; b < 8; ++b) {
        crc = (crc & 0x8000) ? (((crc << 1) ^ 0x1021) & 0xFFFF) : ((crc << 1) & 0xFFFF);
      }
    }
    return crc;
  }

  function crc32Bytes(bytes) {
    let c = 0xFFFFFFFF;
    for (let i = 0; i < bytes.length; ++i) {
      c ^= bytes[i];
      for (let k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320 ^ (c >>> 1)) : (c >>> 1);
    }
    return (c ^ 0xFFFFFFFF) >>> 0;
  }

  function encodeMacBinaryII(macName, fileTypeBytes, creatorBytes, finderFlags, dataFork, rsrcFork) {
    const nameBytes = new TextEncoder().encode(macName || 'SavedFile').slice(0, 63);
    const dataLen = dataFork ? dataFork.length : 0;
    const rsrcLen = rsrcFork ? rsrcFork.length : 0;
    const dataPad = (dataLen + 127) & ~127;
    const rsrcPad = (rsrcLen + 127) & ~127;
    const out = new Uint8Array(128 + dataPad + rsrcPad);
    out[0] = 0;
    out[1] = nameBytes.length;
    out.set(nameBytes, 2);
    for (let i = 0; i < 4; ++i) {
      out[65 + i] = fileTypeBytes ? fileTypeBytes[i] : 0x3F;
      out[69 + i] = creatorBytes ? creatorBytes[i] : 0x3F;
    }
    out[73] = (finderFlags >>> 8) & 0xFF;
    out[101] = finderFlags & 0xFF;
    const dv = new DataView(out.buffer);
    dv.setUint32(83, dataLen, false);
    dv.setUint32(87, rsrcLen, false);
    out[122] = 129; // MacBinary II version
    out[123] = 129;
    dv.setUint16(124, crc16Ccitt(out, 124), false);
    if (dataLen > 0) out.set(dataFork, 128);
    if (rsrcLen > 0) out.set(rsrcFork, 128 + dataPad);
    return out;
  }

  function buildStoreZip(entries) {
    const enc = new TextEncoder();
    const parts = [];
    const cdParts = [];
    let offset = 0;
    for (const e of entries) {
      const nameBuf = enc.encode(e.name);
      const data = e.bytes;
      const c32 = crc32Bytes(data);
      const lh = new Uint8Array(30);
      const ldv = new DataView(lh.buffer);
      ldv.setUint32(0, 0x04034B50, true);
      ldv.setUint16(4, 20, true);
      ldv.setUint16(8, 0, true); // stored
      ldv.setUint32(14, c32, true);
      ldv.setUint32(18, data.length, true);
      ldv.setUint32(22, data.length, true);
      ldv.setUint16(26, nameBuf.length, true);
      parts.push(lh, nameBuf, data);

      const cd = new Uint8Array(46);
      const cdv = new DataView(cd.buffer);
      cdv.setUint32(0, 0x02014B50, true);
      cdv.setUint16(4, 20, true);
      cdv.setUint16(6, 20, true);
      cdv.setUint16(10, 0, true);
      cdv.setUint32(16, c32, true);
      cdv.setUint32(20, data.length, true);
      cdv.setUint32(24, data.length, true);
      cdv.setUint16(28, nameBuf.length, true);
      cdv.setUint32(42, offset, true);
      cdParts.push(cd, nameBuf);
      offset += lh.length + nameBuf.length + data.length;
    }
    const cdSize = cdParts.reduce((sum, p) => sum + p.length, 0);
    const eocd = new Uint8Array(22);
    const edv = new DataView(eocd.buffer);
    edv.setUint32(0, 0x06054B50, true);
    edv.setUint16(8, entries.length, true);
    edv.setUint16(10, entries.length, true);
    edv.setUint32(12, cdSize, true);
    edv.setUint32(16, offset, true);

    const totalLen = offset + cdSize + eocd.length;
    const out = new Uint8Array(totalLen);
    let pos = 0;
    for (const p of [...parts, ...cdParts, eocd]) {
      out.set(p, pos);
      pos += p.length;
    }
    return out;
  }

  function walkMemfsFiles(rootDir) {
    const found = [];
    if (!mod) return found;
    const visit = (dir, relPrefix) => {
      let names;
      try {
        names = mod.FS.readdir(dir);
      } catch (_) {
        return;
      }
      for (const n of names) {
        if (n === '.' || n === '..') continue;
        const full = `${dir}/${n}`;
        const rel = relPrefix ? `${relPrefix}/${n}` : n;
        try {
          const st = mod.FS.stat(full);
          if (mod.FS.isDir(st.mode)) {
            visit(full, rel);
          } else {
            found.push({ fullPath: full, relPath: rel, size: st.size || 0 });
          }
        } catch (_) {}
      }
    };
    visit(rootDir, '');
    return found;
  }

  function listSavedFiles() {
    if (!mod) return [];
    const results = [];

    // 1. Reconstruct MacVFS app saves & preferences (/persist/vfs/**)
    const vfsFiles = walkMemfsFiles('/persist/vfs');
    const groups = new Map();
    for (const f of vfsFiles) {
      const m = /^(.*)\.(meta|data|rsrc)$/.exec(f.relPath);
      if (!m) continue;
      const baseKey = m[1];
      const ext = m[2];
      let g = groups.get(baseKey);
      if (!g) {
        const sl = baseKey.lastIndexOf('/');
        const folder = sl >= 0 ? baseKey.slice(0, sl) : '';
        const stem = sl >= 0 ? baseKey.slice(sl + 1) : baseKey;
        g = {
          kind: 'vfs',
          id: `vfs:${baseKey}`,
          folder: folder === '_root' ? 'Macintosh HD' : (folder || 'System Folder/Preferences'),
          macName: stem,
          fileType: '????',
          creator: '????',
          fileTypeBytes: new Uint8Array([0x3F, 0x3F, 0x3F, 0x3F]),
          creatorBytes: new Uint8Array([0x3F, 0x3F, 0x3F, 0x3F]),
          finderFlags: 0,
          dataPath: '',
          rsrcPath: '',
          metaPath: '',
          dataSize: 0,
          rsrcSize: 0
        };
        groups.set(baseKey, g);
      }
      if (ext === 'data') { g.dataPath = f.fullPath; g.dataSize = f.size; }
      else if (ext === 'rsrc') { g.rsrcPath = f.fullPath; g.rsrcSize = f.size; }
      else if (ext === 'meta') {
        g.metaPath = f.fullPath;
        try {
          const mb = mod.FS.readFile(f.fullPath);
          if (mb.length >= 12) {
            g.fileTypeBytes = mb.slice(0, 4);
            g.creatorBytes = mb.slice(4, 8);
            g.fileType = decodeFourCC(mb, 0);
            g.creator = decodeFourCC(mb, 4);
            g.finderFlags = (mb[8] << 8) | mb[9];
            const nlen = (mb[10] << 8) | mb[11];
            if (nlen > 0 && 12 + nlen <= mb.length) {
              g.macName = new TextDecoder('utf-8', { fatal: false }).decode(mb.slice(12, 12 + nlen));
            }
          }
        } catch (_) {}
      }
    }
    for (const g of groups.values()) {
      g.totalSize = g.dataSize + g.rsrcSize;
      results.push(g);
    }

    // 2. Saved Documents (/persist/Documents/**)
    const docFiles = walkMemfsFiles('/persist/Documents');
    for (const f of docFiles) {
      const sl = f.relPath.lastIndexOf('/');
      const folder = sl >= 0 ? `Saved Files/${f.relPath.slice(0, sl)}` : 'Saved Files';
      const name = sl >= 0 ? f.relPath.slice(sl + 1) : f.relPath;
      results.push({
        kind: 'doc',
        id: `doc:${f.relPath}`,
        folder,
        macName: name,
        fileType: 'DOC ',
        creator: 'CMAC',
        dataPath: f.fullPath,
        rsrcPath: '',
        metaPath: '',
        dataSize: f.size,
        rsrcSize: 0,
        totalSize: f.size
      });
    }

    results.sort((a, b) => a.macName.localeCompare(b.macName, undefined, { sensitivity: 'base' }));
    return results;
  }

  function triggerBlobDownload(filename, uint8Array) {
    const blob = new Blob([uint8Array], { type: 'application/octet-stream' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = filename;
    document.body.appendChild(a);
    a.click();
    a.remove();
    window.setTimeout(() => URL.revokeObjectURL(url), 4000);
  }

  function downloadSavedItem(item) {
    if (!mod) return;
    const data = item.dataPath ? mod.FS.readFile(item.dataPath) : new Uint8Array(0);
    const rsrc = item.rsrcPath ? mod.FS.readFile(item.rsrcPath) : new Uint8Array(0);
    if (item.kind === 'vfs' && (rsrc.length > 0 || (item.fileType !== 'TEXT' && item.fileType !== '????'))) {
      const mb = encodeMacBinaryII(
        item.macName, item.fileTypeBytes, item.creatorBytes, item.finderFlags, data, rsrc
      );
      const outName = item.macName.toLowerCase().endsWith('.bin') ? item.macName : `${item.macName}.bin`;
      triggerBlobDownload(outName, mb);
      setSavesModalStatus(`Downloaded ${outName} (MacBinary II, preserves Resource Fork).`, false);
    } else {
      triggerBlobDownload(item.macName, data);
      setSavesModalStatus(`Downloaded ${item.macName} (${formatBytes(data.length)}).`, false);
    }
  }

  async function deleteSavedItem(item) {
    if (!mod) return;
    for (const p of [item.dataPath, item.rsrcPath, item.metaPath]) {
      if (p) {
        try { mod.FS.unlink(p); } catch (_) {}
      }
    }
    if (item.kind === 'doc' && !standaloneMode) {
      mountPersistDocsVolume(false);
    }
    await syncIdbfs(false);
    await refreshSavesModal();
    setSavesModalStatus(`Deleted "${item.macName}" from Browser Application Storage.`, false);
  }

  function clearMemfsSubtree(rootDir) {
    if (!mod) return;
    const wipe = (dir) => {
      let names;
      try { names = mod.FS.readdir(dir); } catch (_) { return; }
      for (const n of names) {
        if (n === '.' || n === '..') continue;
        const full = `${dir}/${n}`;
        try {
          const st = mod.FS.stat(full);
          if (mod.FS.isDir(st.mode)) {
            wipe(full);
            mod.FS.rmdir(full);
          } else {
            mod.FS.unlink(full);
          }
        } catch (_) {}
      }
    };
    wipe(rootDir);
  }

  async function refreshSavesModal() {
    if (!dom.savesList) return;
    if (mod && mod._cm_flush_saves) {
      lastObservedPersistSeq = mod._cm_flush_saves();
    }
    const items = listSavedFiles();
    updatePersistBadge('');

    if (dom.savesDurabilityPill) {
      if (!idbfsReady) {
        dom.savesDurabilityPill.textContent = 'Session RAM';
        dom.savesDurabilityPill.classList.remove('is-durable');
      } else if (storagePersisted) {
        dom.savesDurabilityPill.textContent = 'App Storage · Durable';
        dom.savesDurabilityPill.classList.add('is-durable');
      } else {
        dom.savesDurabilityPill.textContent = 'App Storage · IndexedDB';
        dom.savesDurabilityPill.classList.remove('is-durable');
      }
    }
    if (dom.savesBtnPersist) {
      dom.savesBtnPersist.hidden = !idbfsReady || storagePersisted ||
        !(navigator.storage && typeof navigator.storage.persist === 'function');
    }

    const totalSavedBytes = items.reduce((sum, it) => sum + it.totalSize, 0);
    let quotaLabel = `${items.length} file${items.length === 1 ? '' : 's'} · ${formatBytes(totalSavedBytes)}`;
    if (navigator.storage && typeof navigator.storage.estimate === 'function') {
      try {
        const est = await navigator.storage.estimate();
        if (est && typeof est.quota === 'number' && est.quota > 0) {
          quotaLabel += ` (quota ${formatBytes(est.quota)})`;
        }
      } catch (_) {}
    }
    if (dom.savesQuotaText) dom.savesQuotaText.textContent = quotaLabel;

    dom.savesList.innerHTML = '';
    if (items.length === 0) {
      const empty = document.createElement('div');
      empty.className = 'saves-empty';
      empty.textContent = 'No saved files yet. Game saves, app preferences, high scores, and SimpleText / Finder files saved to "Saved Files" are automatically persisted here in Browser Application Storage.';
      dom.savesList.appendChild(empty);
      return;
    }

    for (const item of items) {
      const row = document.createElement('div');
      row.className = 'saves-row';
      row.setAttribute('role', 'listitem');

      const meta = document.createElement('div');
      meta.className = 'saves-row-meta';

      const top = document.createElement('div');
      top.className = 'saves-row-top';

      const nameEl = document.createElement('span');
      nameEl.className = 'saves-row-name';
      nameEl.textContent = item.macName;

      const tag = document.createElement('span');
      tag.className = `saves-tag${item.kind === 'doc' ? ' is-doc' : ''}`;
      tag.textContent = item.kind === 'doc' ? 'Saved Doc' : `${item.fileType}/${item.creator}`;

      top.appendChild(nameEl);
      top.appendChild(tag);

      const sub = document.createElement('div');
      sub.className = 'saves-row-sub';
      const forkSummary = item.rsrcSize > 0
        ? `Data ${formatBytes(item.dataSize)} + Rsrc ${formatBytes(item.rsrcSize)}`
        : formatBytes(item.dataSize);
      sub.textContent = `${item.folder} · ${forkSummary}`;

      meta.appendChild(top);
      meta.appendChild(sub);

      const actions = document.createElement('div');
      actions.className = 'saves-row-actions';

      const dlBtn = document.createElement('button');
      dlBtn.type = 'button';
      dlBtn.className = 'plat-btn saves-mini-btn';
      dlBtn.textContent = 'Download';
      dlBtn.addEventListener('click', () => downloadSavedItem(item));

      const delBtn = document.createElement('button');
      delBtn.type = 'button';
      delBtn.className = 'plat-btn saves-mini-btn is-danger';
      delBtn.textContent = 'Delete';
      delBtn.addEventListener('click', () => deleteSavedItem(item));

      actions.appendChild(dlBtn);
      actions.appendChild(delBtn);

      row.appendChild(meta);
      row.appendChild(actions);
      dom.savesList.appendChild(row);
    }
  }

  async function openSavesModal() {
    if (!dom.savesModal) return;
    releaseAllHeldKeys();
    clearConfirmArmed = false;
    if (dom.savesBtnClear) dom.savesBtnClear.textContent = 'Clear All';
    setSavesModalStatus('');
    dom.savesModal.hidden = false;
    if (mod && mod._cm_flush_saves) {
      mod._cm_flush_saves();
    }
    await syncIdbfs(false);
    await refreshSavesModal();
  }

  function closeSavesModal() {
    clearConfirmArmed = false;
    if (dom.savesBtnClear) dom.savesBtnClear.textContent = 'Clear All';
    if (dom.savesModal) dom.savesModal.hidden = true;
    if (!launcherOpen && dom.canvas) dom.canvas.focus();
  }

  async function importSavedFiles(fileList) {
    if (!mod || !fileList || fileList.length === 0) return;
    ensureDir('/persist/Documents');
    let imported = 0;
    for (let i = 0; i < fileList.length; ++i) {
      const f = fileList[i];
      const safe = f.name.replace(/[/\\]/g, '_');
      const bytes = new Uint8Array(await f.arrayBuffer());
      mod.FS.writeFile(`/persist/Documents/${safe}`, bytes);
      imported++;
    }
    if (!standaloneMode) mountPersistDocsVolume(false);
    await syncIdbfs(false);
    await refreshSavesModal();
    setSavesModalStatus(`Imported ${imported} file(s) into Saved Files (Application Storage).`, false);
  }

  async function exportAllSavedFilesZip() {
    if (mod && mod._cm_flush_saves) mod._cm_flush_saves();
    const items = listSavedFiles();
    if (items.length === 0) {
      setSavesModalStatus('No saved files to export yet.', true);
      return;
    }
    const zipEntries = [];
    for (const item of items) {
      const data = item.dataPath ? mod.FS.readFile(item.dataPath) : new Uint8Array(0);
      const rsrc = item.rsrcPath ? mod.FS.readFile(item.rsrcPath) : new Uint8Array(0);
      const safeFolder = item.folder.replace(/^\/+|\/+$/g, '');
      if (item.kind === 'vfs' && (rsrc.length > 0 || (item.fileType !== 'TEXT' && item.fileType !== '????'))) {
        const mb = encodeMacBinaryII(
          item.macName, item.fileTypeBytes, item.creatorBytes, item.finderFlags, data, rsrc
        );
        const fname = item.macName.toLowerCase().endsWith('.bin') ? item.macName : `${item.macName}.bin`;
        zipEntries.push({ name: `AppSaves/${safeFolder}/${fname}`, bytes: mb });
      } else if (item.kind === 'vfs') {
        zipEntries.push({ name: `AppSaves/${safeFolder}/${item.macName}`, bytes: data });
      } else {
        zipEntries.push({ name: `Documents/${item.macName}`, bytes: data });
      }
    }
    const zipBytes = buildStoreZip(zipEntries);
    triggerBlobDownload('ClassicMac_Saved_Files.zip', zipBytes);
    setSavesModalStatus(`Exported ${zipEntries.length} file(s) to ClassicMac_Saved_Files.zip (${formatBytes(zipBytes.length)}).`, false);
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

  async function preloadStaticAssets(includeWallpapers) {
    ensureDir('/wallpapers');
    ensureDir('/mac_apps');
    ensureDir('/drops');

    const tasks = [];
    if (includeWallpapers) {
      for (const name of WALLPAPER_FILES) {
        tasks.push(fetchIntoMemfs(`wallpapers/${encodeURIComponent(name)}`, `/wallpapers/${name}`));
      }
    }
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
    const dpr = Math.max(1, window.devicePixelRatio || 1);
    let scale = Math.min(vw / imgW, vh / imgH);
    // Keep exact 1:1 when the Mac desktop matches the viewport (zero fractional blur or stem drop).
    if (autoDesktopRes && !standaloneMode && mod && mod._cm_is_app_running() === 0 &&
        Math.abs(scale - 1.0) < 0.04) {
      scale = 1.0;
    } else if (!gl) {
      const intPhys = Math.floor(scale * dpr);
      if (intPhys >= 1 && (scale * dpr - intPhys) / (scale * dpr) < 0.1) {
        scale = intPhys / dpr;
      }
    }
    const cssW = Math.max(1, Math.floor(imgW * scale));
    const cssH = Math.max(1, Math.floor(imgH * scale));
    dom.canvas.style.width = `${cssW}px`;
    dom.canvas.style.height = `${cssH}px`;

    const nextPhysW = Math.max(1, Math.round(cssW * dpr));
    const nextPhysH = Math.max(1, Math.round(cssH * dpr));
    if (gl) {
      if (dom.canvas.width !== nextPhysW || dom.canvas.height !== nextPhysH) {
        dom.canvas.width = nextPhysW;
        dom.canvas.height = nextPhysH;
        lastPresentedSeq = -1;
      }
      physW = nextPhysW;
      physH = nextPhysH;
      dom.canvas.classList.remove('pixelated-exact');
    } else {
      const physScaleX = (cssW * dpr) / imgW;
      const isExactInt = physScaleX >= 1.0 && Math.abs(physScaleX - Math.round(physScaleX)) < 0.015;
      dom.canvas.classList.toggle('pixelated-exact', isExactInt);
    }
    cachedCanvasRect = null;
  }

  function syncHardwareCursor() {
    if (!mod) return;
    if (launcherOpen) {
      if (lastAppliedCursorCss !== 'default') {
        dom.canvas.style.cursor = 'default';
        lastAppliedCursorCss = 'default';
      }
      return;
    }
    const gen = mod._cm_cursor_gen ? mod._cm_cursor_gen() : 0;
    const rect = cachedCanvasRect || dom.canvas.getBoundingClientRect();
    cachedCanvasRect = rect;
    const cssScale = (imgW > 0 && rect.width > 0) ? (rect.width / imgW) : 1.0;
    const cursorScale = cssScale >= 1.75 ? 2 : 1;
    if (gen === lastCursorGen && cursorScale === lastCursorScale) return;
    lastCursorGen = gen;
    lastCursorScale = cursorScale;

    if (!mod._cm_cursor_visible || mod._cm_cursor_visible() === 0) {
      if (lastAppliedCursorCss !== 'none') {
        dom.canvas.style.cursor = 'none';
        lastAppliedCursorCss = 'none';
      }
      return;
    }

    const ptr = mod._cm_cursor_rgba_ptr();
    const hotX = mod._cm_cursor_hot_x();
    const hotY = mod._cm_cursor_hot_y();
    const bytes = new Uint8Array(mod.HEAPU8.buffer, ptr, 16 * 16 * 4);

    // Hash the 16x16 cursor bitmap + hotspot + scale so Arrow <-> I-Beam switches are O(1) cache hits
    let h1 = 2166136261 >>> 0;
    let h2 = 0x811c9dc5 >>> 0;
    for (let i = 0; i < 1024; i += 4) {
      const v = (bytes[i] | (bytes[i + 1] << 8) | (bytes[i + 2] << 16) | (bytes[i + 3] << 24)) >>> 0;
      h1 = Math.imul(h1 ^ v, 16777619) >>> 0;
      h2 = Math.imul(h2 ^ ((v >>> 13) | (v << 19)), 2246822519) >>> 0;
    }
    const cacheKey = `${h1}:${h2}:${hotX}:${hotY}:${cursorScale}`;
    let cssVal = hwCursorCssCache.get(cacheKey);
    if (!cssVal) {
      if (!hwCursorSmallCanvas) {
        hwCursorSmallCanvas = document.createElement('canvas');
        hwCursorSmallCanvas.width = 16;
        hwCursorSmallCanvas.height = 16;
        hwCursorSmallCtx = hwCursorSmallCanvas.getContext('2d');
        hwCursorSmallImg = hwCursorSmallCtx.createImageData(16, 16);
      }
      hwCursorSmallImg.data.set(bytes);
      hwCursorSmallCtx.putImageData(hwCursorSmallImg, 0, 0);

      let dataUrl;
      const outDim = 16 * cursorScale;
      if (cursorScale === 1) {
        dataUrl = hwCursorSmallCanvas.toDataURL('image/png');
      } else {
        if (!hwCursorCanvas) {
          hwCursorCanvas = document.createElement('canvas');
          hwCursorCtx = hwCursorCanvas.getContext('2d');
        }
        if (hwCursorCanvas.width !== outDim || hwCursorCanvas.height !== outDim) {
          hwCursorCanvas.width = outDim;
          hwCursorCanvas.height = outDim;
        }
        hwCursorCtx.clearRect(0, 0, outDim, outDim);
        hwCursorCtx.imageSmoothingEnabled = false;
        hwCursorCtx.drawImage(hwCursorSmallCanvas, 0, 0, outDim, outDim);
        dataUrl = hwCursorCanvas.toDataURL('image/png');
      }
      const hx = Math.max(0, Math.min(outDim - 1, Math.round(hotX * cursorScale)));
      const hy = Math.max(0, Math.min(outDim - 1, Math.round(hotY * cursorScale)));
      cssVal = `url("${dataUrl}") ${hx} ${hy}, default`;
      if (hwCursorCssCache.size >= 64) hwCursorCssCache.clear();
      hwCursorCssCache.set(cacheKey, cssVal);
    }

    if (lastAppliedCursorCss !== cssVal) {
      dom.canvas.style.cursor = cssVal;
      lastAppliedCursorCss = cssVal;
    }
  }

  function presentFramebuffer() {
    if (!mod) return;
    const w = mod._cm_fb_width();
    const h = mod._cm_fb_height();
    const ptr = mod._cm_fb_ptr();
    if (!ptr || w <= 0 || h <= 0) return;

    const dimsChanged = (w !== imgW || h !== imgH);
    if (dimsChanged) {
      imgW = w;
      imgH = h;
      if (gl) {
        fitCanvasToViewport();
      } else {
        dom.canvas.width = w;
        dom.canvas.height = h;
        imgData = ctx2d.createImageData(w, h);
        fitCanvasToViewport();
      }
    }

    if (gl) {
      const srcBytes = new Uint8Array(mod.HEAPU8.buffer, ptr, w * h * 4);
      gl.bindTexture(gl.TEXTURE_2D, glTex);
      if (w !== glTexW || h !== glTexH) {
        glTexW = w;
        glTexH = h;
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, w, h, 0, gl.RGBA, gl.UNSIGNED_BYTE, srcBytes);
      } else {
        gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, w, h, gl.RGBA, gl.UNSIGNED_BYTE, srcBytes);
      }
      const dw = physW || dom.canvas.width || w;
      const dh = physH || dom.canvas.height || h;
      gl.viewport(0, 0, dw, dh);
      gl.uniform2f(glLocMacSize, w, h);
      gl.uniform2f(glLocResolution, dw, dh);
      gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
    } else if (ctx2d) {
      const src = new Uint8ClampedArray(mod.HEAPU8.buffer, ptr, w * h * 4);
      imgData.data.set(src);
      ctx2d.putImageData(imgData, 0, 0);
    }

    if (mod._cm_frame_seq) {
      lastPresentedSeq = mod._cm_frame_seq();
    }
    syncHardwareCursor();
  }

  function updateTelemetryUI(now) {
    if (now - uiUpdateAt < 250) return;
    uiUpdateAt = now;

    const appKind = mod._cm_is_app_running();
    const activeApp = mod.UTF8ToString(mod._cm_get_active_app()) || currentStandaloneLabel || 'Mac OS 7.5.5';
    const ramMb = mod._cm_get_ram_mb();
    const mips = mod._cm_get_mips();
    const status = mod.UTF8ToString(mod._cm_get_status());

    if (appKind === 0) {
      dom.telemetryPill.textContent = `Mac OS 7.5.5 \u00b7 ${ramMb} MB`;
    } else {
      const archLabel = appKind === 2 ? 'PPC' : '68k';
      const mipsStr = mips >= 0.1 ? ` \u00b7 ${mips.toFixed(1)} MIPS` : '';
      dom.telemetryPill.textContent = `${activeApp} \u00b7 ${ramMb} MB ${archLabel}${mipsStr}`;
    }
    dom.btnStop.hidden = (appKind === 0);

    if (standaloneMode && !launcherOpen) {
      const archLabel = appKind === 2 ? 'PPC' : (appKind === 1 ? '68k' : 'HLE');
      const mipsStr = mips >= 0.1 ? ` \u00b7 ${mips.toFixed(1)} MIPS` : '';
      dom.standaloneAppName.textContent = activeApp;
      dom.standaloneBadge.textContent = `${ramMb} MB \u00b7 ${archLabel}${mipsStr}`;
      dom.saBtnClose.hidden = false;
    }

    if (status) {
      dom.statusText.textContent = status;
    }
    dom.perfReadout.textContent = `${liveFps} FPS \u00b7 ${imgW}x${imgH}`;
  }

  function flushPendingMouseMove() {
    if (!pendingMouseMove || !mod || launcherOpen) {
      pendingMouseMove = null;
      return;
    }
    const mv = pendingMouseMove;
    pendingMouseMove = null;
    const pt = clientToMacCoords(mv.clientX, mv.clientY);
    mod._cm_mouse_move(pt.x, pt.y, mv.down ? 1 : 0);
  }

  function frameLoop(now) {
    rafId = requestAnimationFrame(frameLoop);
    if (!mod) return;

    // Pause emulation while sitting on the zero-VM Direct App Launcher card
    if (standaloneMode && launcherOpen) {
      return;
    }

    // Pace to ~60 Hz so 120/144 Hz monitors don't double-speed Mac OS animations & games
    if (lastTickMs > 0 && (now - lastTickMs) < 14.5) {
      return;
    }
    lastTickMs = now;

    // Deliver coalesced mouse move once per animation frame (prevents 250 Hz drag/hover repaint storms!)
    flushPendingMouseMove();

    mod._cm_tick();

    // Detect clean ExitToShell / Quit inside a standalone app
    const runningNow = mod._cm_is_app_running();
    if (standaloneMode && mod._cm_did_single_app_exit() === 1) {
      prevAppRunning = 0;
      schedulePersistSync(true);
      const exited = mod.UTF8ToString(mod._cm_get_last_exited_app()) || currentStandaloneLabel || 'App';
      mod._cm_clear_single_app_exit();
      openStandaloneLauncher(`${exited} exited cleanly.`, true);
      return;
    }
    // Periodically flush any dirty open guest files (~600ms) and trigger immediate IndexedDB sync on change
    if (idbfsReady && mod._cm_persist_seq) {
      if (runningNow !== 0 && now - lastFlushPollMs >= 600) {
        lastFlushPollMs = now;
        if (mod._cm_flush_saves) mod._cm_flush_saves();
      }
      const pSeq = mod._cm_persist_seq();
      if (pSeq !== lastObservedPersistSeq) {
        lastObservedPersistSeq = pSeq;
        schedulePersistSync(false);
      }
    }
    // Restore crisp 1:1 Auto desktop size when exiting an app back to Finder
    if (prevAppRunning !== 0 && runningNow === 0) {
      schedulePersistSync(true);
      if (!standaloneMode && autoDesktopRes) {
        maybeApplyAutoDesktopSize();
      }
    }
    prevAppRunning = runningNow;

    const seq = mod._cm_frame_seq ? mod._cm_frame_seq() : -1;
    if (seq !== lastPresentedSeq) {
      presentFramebuffer();
    } else {
      syncHardwareCursor();
    }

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
    const rect = cachedCanvasRect || dom.canvas.getBoundingClientRect();
    cachedCanvasRect = rect;
    const w = imgW || dom.canvas.width || 640;
    const h = imgH || dom.canvas.height || 500;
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

  async function launchBySpec(spec, useStandalone, updateUrl = true) {
    if (!mod || !spec) return false;
    unlockAudioOnce();
    const cleanSpec = spec.startsWith('ppc:') ? spec.slice(4) : spec;
    const label = APP_LABELS[cleanSpec] || APP_LABELS[spec] || cleanSpec;

    if (useStandalone) {
      const sz = defaultStandaloneSize(cleanSpec);
      mod._cm_init_standalone(sz.w, sz.h, 1);
    }

    let ok = 0;
    if (cleanSpec === 'iron-crusade' || cleanSpec === 'ironcrusade' || cleanSpec === 'ext:IronCrusade_40K.pef') {
      const target = '/mac_apps/IronCrusade_40K.pef';
      try {
        mod.FS.stat(target);
      } catch (_) {
        await fetchIntoMemfs('mac_apps/IronCrusade_40K.pef', target);
      }
      ok = withCString(target, (p) => mod._cm_mount_file(p, 1));
    } else if (cleanSpec.startsWith('ext:')) {
      const fname = cleanSpec.slice(4);
      const target = `/mac_apps/${fname}`;
      try {
        mod.FS.stat(target);
      } catch (_) {
        await fetchIntoMemfs(`mac_apps/${encodeURIComponent(fname)}`, target);
      }
      ok = withCString(target, (p) => mod._cm_mount_file(p, 1));
    } else if (cleanSpec.startsWith('68k:')) {
      ok = withCString(cleanSpec.slice(4), (p) => mod._cm_launch_68k_app(p));
    } else {
      ok = withCString(cleanSpec, (p) => mod._cm_launch_ppc_demo(p));
    }

    if (ok === 1) {
      presentFramebuffer();
      if (useStandalone) {
        enterStandaloneRunning(label);
        if (updateUrl) {
          const slug = cleanSpec === 'ext:IronCrusade_40K.pef' ? 'iron-crusade' : cleanSpec;
          replaceUrlQuery(`app=${encodeURIComponent(slug)}`);
        }
      } else {
        dom.canvas.focus();
      }
      return true;
    }

    if (useStandalone) {
      openStandaloneLauncher(`Could not launch ${label}.`, false);
    }
    return false;
  }

  async function mountBuffersAndActivate(entries, opts = {}) {
    if (!mod || !entries || entries.length === 0) return false;
    unlockAudioOnce();
    ensureDir('/drops');

    const lastEntry = entries[entries.length - 1];
    const lastLower = lastEntry.name.toLowerCase();
    const isImageOnly = /\.(png|jpg|jpeg|bmp)$/.test(lastLower);
    const unpackMsg = `Unpacking ${lastEntry.name}...`;
    if (dom.statusText) dom.statusText.textContent = unpackMsg;
    if (standaloneMode && launcherOpen) showLauncherNotice(unpackMsg, false);
    if (isUrlModalOpen()) setUrlModalStatus(unpackMsg, false);
    // Let the browser paint the unpacking notice before decompressing large .zip/.sit/.hqx archives
    await new Promise((resolve) => requestAnimationFrame(() => resolve()));

    if (standaloneMode && !isImageOnly) {
      const sz = explicitResParam || { w: 640, h: 500 };
      mod._cm_init_standalone(sz.w, sz.h, 1);
    }

    let mountedCount = 0;
    let lastName = '';
    for (let i = 0; i < entries.length; ++i) {
      const entry = entries[i];
      lastName = entry.name;
      const safeName = entry.name.replace(/[/\\]/g, '_');
      const vfsPath = `/drops/${safeName}`;
      mod.FS.writeFile(vfsPath, entry.bytes);
      const autoLaunch = (i === entries.length - 1) ? 1 : 0;
      const ok = withCString(vfsPath, (p) => mod._cm_mount_file(p, autoLaunch));
      if (ok) mountedCount++;
    }

    presentFramebuffer();
    const status = mod.UTF8ToString(mod._cm_get_status());
    if (status) dom.statusText.textContent = status;
    else if (mountedCount > 0) dom.statusText.textContent = `Mounted ${mountedCount} file(s).`;

    if (mountedCount > 0 && opts.remoteUrl && opts.updateUrl !== false) {
      const q = new URLSearchParams();
      if (!standaloneMode) q.set('mode', 'desktop');
      q.set('url', opts.remoteUrl);
      if (opts.explicitName) q.set('name', opts.explicitName);
      replaceUrlQuery(q.toString());
    }

    if (standaloneMode) {
      if (mountedCount > 0 && mod._cm_is_app_running() !== 0) {
        if (isUrlModalOpen()) closeUrlModal();
        enterStandaloneRunning(mod.UTF8ToString(mod._cm_get_active_app()) || lastName);
        return true;
      }
      if (mountedCount > 0 && !isImageOnly) {
        // Archive/disk mounted cleanly but had no single auto-launched APPL (e.g. multi-app disc or docs):
        // reveal the mounted Finder volume directly so the user can double-click any app inside!
        if (isUrlModalOpen()) closeUrlModal();
        standaloneMode = false;
        launcherOpen = false;
        showLauncherNotice('');
        mod._cm_set_single_app_mode(0);
        if (autoDesktopRes) maybeApplyAutoDesktopSize();
        mountPersistDocsVolume(false);
        presentFramebuffer();
        syncModeClasses();
        replaceUrlQuery(opts.remoteUrl ? `mode=desktop&url=${encodeURIComponent(opts.remoteUrl)}` : 'mode=desktop');
        dom.canvas.focus();
        return true;
      }
      const errText = status || `Could not launch ${lastName}.`;
      if (isUrlModalOpen()) setUrlModalStatus(errText, true);
      else openStandaloneLauncher(errText, false);
      return false;
    }

    if (mountedCount > 0) {
      if (isUrlModalOpen()) closeUrlModal();
      dom.canvas.focus();
      return true;
    }
    if (isUrlModalOpen()) {
      setUrlModalStatus(status || `Could not open ${lastName}.`, true);
    }
    return false;
  }

  async function mountDroppedFiles(fileList) {
    if (!mod || !fileList || fileList.length === 0) return;
    const entries = [];
    for (let i = 0; i < fileList.length; ++i) {
      const f = fileList[i];
      entries.push({ name: f.name, bytes: new Uint8Array(await f.arrayBuffer()) });
    }
    await mountBuffersAndActivate(entries);
  }

  async function mountFromUrl(rawUrl, options = {}) {
    if (!mod) return false;
    const trimmed = String(rawUrl || '').trim();
    let parsed;
    try {
      parsed = parseRemoteUrl(trimmed);
    } catch (err) {
      const msg = err && err.message ? err.message : String(err);
      if (isUrlModalOpen()) setUrlModalStatus(msg, true);
      else if (standaloneMode && launcherOpen) showLauncherNotice(msg, true);
      else if (dom.statusText) dom.statusText.textContent = msg;
      return false;
    }

    lastOpenedUrl = trimmed;
    if (dom.launcherUrlInput && document.activeElement !== dom.launcherUrlInput) {
      dom.launcherUrlInput.value = trimmed;
    }
    if (activeUrlAbort) {
      activeUrlAbort.abort();
      activeUrlAbort = null;
    }
    const ctrl = new AbortController();
    activeUrlAbort = ctrl;
    if (dom.urlModalSubmit) dom.urlModalSubmit.disabled = true;
    if (dom.launcherUrlSubmit) dom.launcherUrlSubmit.disabled = true;

    const reportStatus = (text, isErr = false) => {
      if (dom.statusText) dom.statusText.textContent = text;
      if (isUrlModalOpen()) setUrlModalStatus(text, isErr);
      if (standaloneMode && launcherOpen) showLauncherNotice(text, isErr);
    };

    const initialName = inferFilenameFromUrl(parsed, '', options.filename);
    reportStatus(`Downloading ${initialName}...`, false);

    try {
      const resp = await fetch(parsed.href, {
        mode: 'cors',
        credentials: 'omit',
        redirect: 'follow',
        signal: ctrl.signal
      });
      if (!resp.ok) {
        throw new Error(`Download failed (HTTP ${resp.status} ${resp.statusText || ''}).`.trim());
      }

      const finalUrl = resp.url ? new URL(resp.url, window.location.href) : parsed;
      const filename = inferFilenameFromUrl(
        finalUrl,
        resp.headers.get('content-disposition'),
        options.filename
      );

      const contentLen = parseInt(resp.headers.get('content-length') || '0', 10) || 0;
      if (contentLen > MAX_REMOTE_BYTES) {
        throw new Error(`File exceeds the ${formatBytes(MAX_REMOTE_BYTES)} browser download limit.`);
      }

      let bytes;
      if (resp.body && typeof resp.body.getReader === 'function') {
        const reader = resp.body.getReader();
        const chunks = [];
        let received = 0;
        let lastUiAt = 0;
        while (true) {
          const { done, value } = await reader.read();
          if (done) break;
          if (!value || value.byteLength === 0) continue;
          received += value.byteLength;
          if (received > MAX_REMOTE_BYTES) {
            ctrl.abort();
            throw new Error(`File exceeds the ${formatBytes(MAX_REMOTE_BYTES)} browser download limit.`);
          }
          chunks.push(value);
          const now = performance.now();
          if (now - lastUiAt >= 80) {
            lastUiAt = now;
            if (contentLen > 0) {
              const pct = Math.min(100, Math.round((received * 100) / contentLen));
              reportStatus(`Downloading ${filename} (${pct}% \u00b7 ${formatBytes(received)} / ${formatBytes(contentLen)})...`, false);
            } else {
              reportStatus(`Downloading ${filename} (${formatBytes(received)})...`, false);
            }
          }
        }
        bytes = new Uint8Array(received);
        let off = 0;
        for (const c of chunks) {
          bytes.set(c, off);
          off += c.byteLength;
        }
      } else {
        bytes = new Uint8Array(await resp.arrayBuffer());
        if (bytes.byteLength > MAX_REMOTE_BYTES) {
          throw new Error(`File exceeds the ${formatBytes(MAX_REMOTE_BYTES)} browser download limit.`);
        }
      }

      if (bytes.byteLength === 0) {
        throw new Error(`Downloaded ${filename}, but the response was empty (0 bytes).`);
      }

      if (options.standalone !== undefined) {
        standaloneMode = Boolean(options.standalone);
      }

      return await mountBuffersAndActivate(
        [{ name: filename, bytes }],
        {
          remoteUrl: trimmed,
          explicitName: options.filename || '',
          updateUrl: options.updateUrl !== false
        }
      );
    } catch (err) {
      if (err && err.name === 'AbortError') {
        reportStatus('Download cancelled.', false);
        return false;
      }
      const crossOrigin = parsed.origin !== window.location.origin;
      let msg = err && err.message ? err.message : String(err);
      if (crossOrigin && err instanceof TypeError) {
        msg = `Blocked by the remote server's CORS policy for ${parsed.hostname}. Use a CORS-enabled URL (e.g. GitHub raw/releases, archive.org, or same-origin host), or download the file and drop it here (.zip, .sit, and .hqx run directly).`;
      }
      reportStatus(msg, true);
      return false;
    } finally {
      if (activeUrlAbort === ctrl) activeUrlAbort = null;
      if (dom.urlModalSubmit) dom.urlModalSubmit.disabled = false;
      if (dom.launcherUrlSubmit) dom.launcherUrlSubmit.disabled = false;
    }
  }

  function bindCanvasEvents() {
    dom.canvas.addEventListener('contextmenu', (ev) => {
      ev.preventDefault();
      if (!mod || launcherOpen) return;
      unlockAudioOnce();
      pendingMouseMove = null;
      cachedCanvasRect = null;
      const pt = clientToMacCoords(ev.clientX, ev.clientY);
      mod._cm_mouse_right_click(pt.x, pt.y);
    });

    dom.canvas.addEventListener('mousedown', (ev) => {
      if (ev.button !== 0 || !mod || launcherOpen) return;
      ev.preventDefault();
      dom.canvas.focus();
      unlockAudioOnce();

      pendingMouseMove = null;
      cachedCanvasRect = null;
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
      if (standaloneMode && document.fullscreenElement === dom.shell) {
        if (ev.clientY <= 44) {
          dom.shell.classList.add('fs-bar-visible');
          window.clearTimeout(fsBarHideTimer);
          fsBarHideTimer = window.setTimeout(() => {
            dom.shell.classList.remove('fs-bar-visible');
          }, 2200);
        } else if (ev.clientY > 64) {
          dom.shell.classList.remove('fs-bar-visible');
        }
      }
      if (!mod || launcherOpen) return;
      if (!mouseDown && ev.target !== dom.canvas) return;
      pendingMouseMove = { clientX: ev.clientX, clientY: ev.clientY, down: mouseDown };
    });

    window.addEventListener('mouseup', (ev) => {
      if (ev.button !== 0 || !mouseDown || !mod) return;
      mouseDown = false;
      pendingMouseMove = null;
      const pt = clientToMacCoords(ev.clientX, ev.clientY);
      mod._cm_mouse_up(pt.x, pt.y);
    });

    dom.canvas.addEventListener('wheel', (ev) => {
      if (!mod || launcherOpen) return;
      ev.preventDefault();
      flushPendingMouseMove();
      const delta = ev.deltaY > 0 ? -1 : (ev.deltaY < 0 ? 1 : 0);
      if (delta !== 0) mod._cm_mouse_wheel(delta);
    }, { passive: false });

    // Touch tap/drag support on tablets
    dom.canvas.addEventListener('touchstart', (ev) => {
      if (!mod || launcherOpen || ev.touches.length === 0) return;
      ev.preventDefault();
      unlockAudioOnce();
      pendingMouseMove = null;
      cachedCanvasRect = null;
      const t = ev.touches[0];
      const pt = clientToMacCoords(t.clientX, t.clientY);
      mouseDown = true;
      mod._cm_mouse_down(pt.x, pt.y, 0, 0, 0);
    }, { passive: false });

    dom.canvas.addEventListener('touchmove', (ev) => {
      if (!mod || launcherOpen || ev.touches.length === 0) return;
      ev.preventDefault();
      const t = ev.touches[0];
      pendingMouseMove = { clientX: t.clientX, clientY: t.clientY, down: true };
    }, { passive: false });

    dom.canvas.addEventListener('touchend', (ev) => {
      if (!mod || !mouseDown) return;
      ev.preventDefault();
      mouseDown = false;
      pendingMouseMove = null;
      const t = ev.changedTouches[0];
      const pt = clientToMacCoords(t.clientX, t.clientY);
      mod._cm_mouse_up(pt.x, pt.y);
    }, { passive: false });

    // Keyboard routing (both real-time GetKeys KeyMap AND Event Queue keyDown/keyUp)
    window.addEventListener('keydown', (ev) => {
      if (isSavesModalOpen()) {
        if (ev.key === 'Escape') {
          ev.preventDefault();
          closeSavesModal();
        }
        return;
      }
      if (isUrlModalOpen()) {
        if (ev.key === 'Escape') {
          ev.preventDefault();
          closeUrlModal();
        }
        return;
      }
      if (!mod || launcherOpen) return;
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
      if (!mod || launcherOpen) return;
      const macVk = CODE_TO_MAC_VK[ev.code];
      const ascii = keyEventToMacAscii(ev);
      if (macVk !== undefined) {
        mod._cm_set_key_map_bit(macVk, 0);
        heldMacVks.delete(macVk);
        mod._cm_key_up(ascii, macVk);
      }
    });

    window.addEventListener('blur', releaseAllHeldKeys);

    // Full-window drag-and-drop (works in Desktop, Standalone Running, and Direct App Launcher)
    const isFileDrag = (ev) => {
      if (!ev.dataTransfer || !ev.dataTransfer.types) return false;
      return Array.from(ev.dataTransfer.types).includes('Files');
    };
    const clearDropOverlay = () => {
      dragDepth = 0;
      dom.dropOverlay.hidden = true;
    };
    let dragDepth = 0;
    window.addEventListener('dragenter', (ev) => {
      if (!isFileDrag(ev)) return;
      ev.preventDefault();
      dragDepth++;
      dom.dropOverlay.hidden = false;
    });
    window.addEventListener('dragover', (ev) => {
      if (!isFileDrag(ev)) return;
      ev.preventDefault();
      if (ev.dataTransfer) ev.dataTransfer.dropEffect = 'copy';
    });
    window.addEventListener('dragleave', (ev) => {
      if (!isFileDrag(ev)) return;
      ev.preventDefault();
      dragDepth = Math.max(0, dragDepth - 1);
      if (dragDepth === 0) dom.dropOverlay.hidden = true;
    });
    window.addEventListener('dragend', clearDropOverlay);
    window.addEventListener('blur', clearDropOverlay);
    window.addEventListener('keydown', (ev) => {
      if (ev.key === 'Escape' && !dom.dropOverlay.hidden) clearDropOverlay();
    });
    window.addEventListener('drop', (ev) => {
      if (!isFileDrag(ev)) return;
      ev.preventDefault();
      clearDropOverlay();
      if (ev.dataTransfer && ev.dataTransfer.files && ev.dataTransfer.files.length > 0) {
        mountDroppedFiles(ev.dataTransfer.files);
      }
    });
  }

  function triggerOpenDialog() {
    unlockAudioOnce();
    dom.fileInput.value = '';
    dom.fileInput.click();
  }

  function toggleCrt() {
    const enabled = !dom.shell.classList.contains('crt-enabled');
    syncCrtButtons(enabled);
    if (!launcherOpen) dom.canvas.focus();
  }

  function toggleAudio() {
    audioMuted = !audioMuted;
    if (!audioMuted) setupWebAudio();
    if (mod) mod._cm_audio_set_muted(audioMuted ? 1 : 0);
    syncAudioButtons();
    if (!launcherOpen) dom.canvas.focus();
  }

  function toggleFullscreen() {
    if (document.fullscreenElement) {
      document.exitFullscreen().catch(() => {});
    } else if (standaloneMode && dom.shell.requestFullscreen) {
      dom.shell.requestFullscreen().catch(() => {});
    } else if (dom.housing.requestFullscreen) {
      dom.housing.requestFullscreen().catch(() => {});
    }
    if (!launcherOpen) dom.canvas.focus();
  }

  function bindToolbarEvents() {
    dom.btnOpen.addEventListener('click', triggerOpenDialog);
    dom.saBtnOpen.addEventListener('click', triggerOpenDialog);
    dom.launcherDropzone.addEventListener('click', triggerOpenDialog);

    if (dom.btnOpenUrl) dom.btnOpenUrl.addEventListener('click', () => openUrlModal());
    if (dom.saBtnUrl) dom.saBtnUrl.addEventListener('click', () => openUrlModal());
    if (dom.urlModalCancel) dom.urlModalCancel.addEventListener('click', closeUrlModal);
    if (dom.urlModalClose) dom.urlModalClose.addEventListener('click', closeUrlModal);
    if (dom.urlModal) {
      dom.urlModal.addEventListener('click', (ev) => {
        if (ev.target === dom.urlModal) closeUrlModal();
      });
    }
    if (dom.urlModalForm) {
      dom.urlModalForm.addEventListener('submit', (ev) => {
        ev.preventDefault();
        if (!dom.urlModalInput) return;
        mountFromUrl(dom.urlModalInput.value, { updateUrl: true });
      });
    }
    if (dom.urlModalCopy) {
      dom.urlModalCopy.addEventListener('click', () => {
        const raw = dom.urlModalInput ? dom.urlModalInput.value.trim() : '';
        try {
          parseRemoteUrl(raw);
          const shareLink = buildShareUrlForRemote(raw);
          if (navigator.clipboard && navigator.clipboard.writeText) {
            navigator.clipboard.writeText(shareLink).then(
              () => setUrlModalStatus('Copied shareable ?url= link to clipboard!', false),
              () => setUrlModalStatus(`Share link: ${shareLink}`, false)
            );
          } else {
            setUrlModalStatus(`Share link: ${shareLink}`, false);
          }
        } catch (err) {
          setUrlModalStatus(err && err.message ? err.message : String(err), true);
        }
      });
    }
    if (dom.launcherUrlForm) {
      dom.launcherUrlForm.addEventListener('submit', (ev) => {
        ev.preventDefault();
        if (!dom.launcherUrlInput) return;
        mountFromUrl(dom.launcherUrlInput.value, { standalone: true, updateUrl: true });
      });
    }

    dom.fileInput.addEventListener('change', () => {
      if (dom.fileInput.files && dom.fileInput.files.length > 0) {
        mountDroppedFiles(dom.fileInput.files);
      }
    });

    dom.selLaunch.addEventListener('change', async () => {
      const val = dom.selLaunch.value;
      dom.selLaunch.value = '';
      if (!val || !mod) return;
      await launchBySpec(val, false, false);
    });

    dom.selDisplay.addEventListener('change', () => {
      if (!mod) return;
      const [res, mode] = dom.selDisplay.value.split(':');
      if (mode === 'color') {
        mod._cm_set_color_mode(1);
      } else if (mode === 'mono-paper') {
        mod._cm_set_color_mode(0);
        mod._cm_set_phosphor(2);
      } else {
        mod._cm_set_color_mode(0);
        mod._cm_set_phosphor(0);
      }
      if (res === 'auto') {
        autoDesktopRes = true;
        explicitResParam = null;
        const sz = computeAutoDesktopSize();
        mod._cm_set_resolution(sz.w, sz.h);
      } else {
        autoDesktopRes = false;
        const [wStr, hStr] = res.split('x');
        const w = parseInt(wStr, 10) || 1024;
        const h = parseInt(hStr, 10) || 684;
        mod._cm_set_resolution(w, h);
      }
      presentFramebuffer();
      dom.canvas.focus();
    });

    dom.selArch.addEventListener('change', () => {
      if (!mod) return;
      mod._cm_set_arch_pref(parseInt(dom.selArch.value, 10) || 0);
      dom.canvas.focus();
    });

    dom.btnStandalone.addEventListener('click', () => {
      if (!mod) return;
      if (mod._cm_is_app_running() !== 0) {
        enterStandaloneRunning(mod.UTF8ToString(mod._cm_get_active_app()) || 'Classic Mac App');
      } else {
        openStandaloneLauncher('', true);
      }
    });

    dom.btnCrt.addEventListener('click', toggleCrt);
    dom.saBtnCrt.addEventListener('click', toggleCrt);
    dom.btnAudio.addEventListener('click', toggleAudio);
    dom.saBtnAudio.addEventListener('click', toggleAudio);
    dom.btnFullscreen.addEventListener('click', toggleFullscreen);
    dom.saBtnFullscreen.addEventListener('click', toggleFullscreen);

    dom.btnStop.addEventListener('click', () => {
      if (!mod) return;
      mod._cm_stop_app();
      schedulePersistSync(true);
      prevAppRunning = 0;
      if (autoDesktopRes && !standaloneMode) {
        maybeApplyAutoDesktopSize();
      }
      presentFramebuffer();
      dom.canvas.focus();
    });

    dom.saBtnClose.addEventListener('click', () => {
      if (!mod) return;
      mod._cm_stop_app();
      schedulePersistSync(true);
      if (mod._cm_did_single_app_exit() === 1) {
        const exited = mod.UTF8ToString(mod._cm_get_last_exited_app()) || currentStandaloneLabel || 'App';
        mod._cm_clear_single_app_exit();
        openStandaloneLauncher(`${exited} exited cleanly.`, true);
      } else {
        openStandaloneLauncher('', true);
      }
    });

    dom.saBtnDesktop.addEventListener('click', switchToFullDesktop);
    dom.btnBootDesktop.addEventListener('click', switchToFullDesktop);

    dom.btnReset.addEventListener('click', () => {
      if (!mod) return;
      unlockAudioOnce();
      schedulePersistSync(true);
      mod._cm_reset(0, 0);
      mountPersistDocsVolume(false);
      presentFramebuffer();
      dom.canvas.focus();
    });

    dom.btnSaveDisk.addEventListener('click', () => { openSavesModal(); });
    if (dom.saBtnSaves) dom.saBtnSaves.addEventListener('click', () => { openSavesModal(); });
    if (dom.btnLauncherSaves) dom.btnLauncherSaves.addEventListener('click', () => { openSavesModal(); });
    if (dom.savesModalClose) dom.savesModalClose.addEventListener('click', closeSavesModal);
    if (dom.savesBtnDone) dom.savesBtnDone.addEventListener('click', closeSavesModal);
    if (dom.savesModal) {
      dom.savesModal.addEventListener('click', (ev) => {
        if (ev.target === dom.savesModal) closeSavesModal();
      });
    }
    if (dom.savesBtnPersist) {
      dom.savesBtnPersist.addEventListener('click', () => { requestDurableStorage(true); });
    }
    if (dom.savesBtnSync) {
      dom.savesBtnSync.addEventListener('click', async () => {
        if (mod && mod._cm_flush_saves) lastObservedPersistSeq = mod._cm_flush_saves();
        await syncIdbfs(false);
        await refreshSavesModal();
        setSavesModalStatus('All saved files synced to Browser Application Storage.', false);
      });
    }
    if (dom.savesBtnImport && dom.savesImportInput) {
      dom.savesBtnImport.addEventListener('click', () => {
        dom.savesImportInput.value = '';
        dom.savesImportInput.click();
      });
      dom.savesImportInput.addEventListener('change', () => {
        if (dom.savesImportInput.files && dom.savesImportInput.files.length > 0) {
          importSavedFiles(dom.savesImportInput.files);
        }
      });
    }
    if (dom.savesBtnExport) {
      dom.savesBtnExport.addEventListener('click', () => { exportAllSavedFilesZip(); });
    }
    if (dom.savesBtnClear) {
      dom.savesBtnClear.addEventListener('click', async () => {
        if (!clearConfirmArmed) {
          clearConfirmArmed = true;
          dom.savesBtnClear.textContent = 'Confirm Clear?';
          setSavesModalStatus('Click "Confirm Clear?" again to remove all saved files from Browser Application Storage.', true);
          return;
        }
        clearConfirmArmed = false;
        dom.savesBtnClear.textContent = 'Clear All';
        clearMemfsSubtree('/persist/vfs');
        clearMemfsSubtree('/persist/Documents');
        if (!standaloneMode) mountPersistDocsVolume(false);
        await syncIdbfs(false);
        await refreshSavesModal();
        setSavesModalStatus('Cleared all saved files from Browser Application Storage.', false);
      });
    }

    if (dom.launcherGrid) {
      dom.launcherGrid.addEventListener('click', (ev) => {
        const tile = ev.target.closest('[data-launch]');
        if (!tile) return;
        const spec = tile.getAttribute('data-launch');
        if (spec) launchBySpec(spec, true, true);
      });
    }

    document.addEventListener('fullscreenchange', () => {
      if (!document.fullscreenElement) {
        dom.shell.classList.remove('fs-bar-visible');
      }
      lastPresentedSeq = -1;
      fitCanvasToViewport();
    });

    document.addEventListener('visibilitychange', () => {
      if (document.hidden) {
        schedulePersistSync(true);
      } else {
        cachedCanvasRect = null;
        lastPresentedSeq = -1;
      }
    });

    window.addEventListener('pagehide', () => {
      schedulePersistSync(true);
    });

    window.addEventListener('beforeunload', () => {
      schedulePersistSync(true);
    });

    // Periodic safety flush to IndexedDB every 30s — only writes when saves actually changed!
    window.setInterval(() => {
      if (!idbfsReady || !mod || syncInFlight) return;
      const seq = mod._cm_flush_saves
        ? mod._cm_flush_saves()
        : (mod._cm_persist_seq ? mod._cm_persist_seq() : lastObservedPersistSeq);
      lastObservedPersistSeq = seq;
      if (seq !== lastSyncedPersistSeq) {
        syncIdbfs(false);
      }
    }, 30000);
  }

  async function boot() {
    const params = new URLSearchParams(window.location.search);
    const appParam = params.get('app');
    const urlParam = params.get('url');
    const nameParam = params.get('name');
    const modeParam = params.get('mode');
    const demoParam = params.get('demo');
    const fastBoot = params.get('fast') === '1' || Boolean(demoParam) || Boolean(urlParam);
    const mono = params.get('mono') === '1';
    explicitResParam = parseResParam(params.get('res'));
    autoDesktopRes = !explicitResParam && !mono;

    initPresenter();

    const startInStandalone = Boolean(appParam) || modeParam === 'app' || (Boolean(urlParam) && modeParam !== 'desktop');
    if (startInStandalone) {
      standaloneMode = true;
      launcherOpen = !appParam;
      if (urlParam && dom.launcherUrlInput) dom.launcherUrlInput.value = urlParam;
      syncModeClasses();
      dom.bootOverlay.classList.add('is-hidden');
    }

    bindCanvasEvents();
    bindToolbarEvents();
    syncAudioButtons();
    const handleViewportResize = () => {
      fitCanvasToViewport();
      if (autoDesktopRes && !standaloneMode && mod && mod._cm_is_app_running() === 0) {
        window.clearTimeout(autoResizeTimer);
        autoResizeTimer = window.setTimeout(maybeApplyAutoDesktopSize, 80);
      }
    };
    if (typeof ResizeObserver === 'function' && dom.viewport) {
      new ResizeObserver(handleViewportResize).observe(dom.viewport);
    }
    window.addEventListener('resize', handleViewportResize);

    if (!startInStandalone) {
      setBootProgress(20, 'Downloading WebAssembly core...');
    }

    if (window.location.protocol === 'file:') {
      if (startInStandalone) {
        showLauncherNotice('Serve web/dist/ over HTTP (e.g. make wasm-serve or GitHub Pages) to load the WebAssembly core.');
      } else {
        setBootProgress(100, 'Serve web/dist/ over HTTP (e.g. make wasm-serve or GitHub Pages) -- browsers block fetch() of .wasm from file://.');
      }
      return;
    }

    if (typeof window.createClassicMacModule !== 'function') {
      if (startInStandalone) {
        showLauncherNotice('classicmac.js not found -- build web/dist first.');
      } else {
        setBootProgress(100, 'classicmac.js not found -- build web/dist first.');
      }
      return;
    }

    try {
      mod = await window.createClassicMacModule({
        locateFile: (path) => path
      });
    } catch (err) {
      const msg = `Failed to load WebAssembly: ${err && err.message ? err.message : err}`;
      if (startInStandalone) showLauncherNotice(msg);
      else setBootProgress(100, msg);
      return;
    }

    if (!startInStandalone) {
      setBootProgress(58, 'Mounting virtual disk...');
    }
    // Use hardware-composited OS CSS cursor (0 ms latency!) instead of software framebuffer cursor
    if (mod._cm_set_software_cursor) {
      mod._cm_set_software_cursor(0);
    }
    await initPersistence();
    // Preload wallpapers & external apps asynchronously in the background so boot stays instant
    preloadStaticAssets(!startInStandalone);

    if (startInStandalone) {
      if (urlParam) {
        const sz = explicitResParam || { w: 640, h: 500 };
        mod._cm_init_standalone(sz.w, sz.h, mono ? 0 : 1);
        openStandaloneLauncher(`Downloading ${urlParam}...`, false);
        await mountFromUrl(urlParam, { filename: nameParam || '', standalone: true, updateUrl: false });
      } else if (appParam) {
        const sz = defaultStandaloneSize(appParam);
        mod._cm_init_standalone(sz.w, sz.h, mono ? 0 : 1);
        await launchBySpec(appParam, true, false);
      } else {
        const sz = explicitResParam || { w: 640, h: 500 };
        mod._cm_init_standalone(sz.w, sz.h, mono ? 0 : 1);
        openStandaloneLauncher('', false);
      }
    } else {
      setBootProgress(86, 'Booting Mac OS 7.5.5...');
      const autoSz = autoDesktopRes ? computeAutoDesktopSize() : null;
      const initW = explicitResParam ? explicitResParam.w : (autoSz ? autoSz.w : 1024);
      const initH = explicitResParam ? explicitResParam.h : (autoSz ? autoSz.h : 684);
      mod._cm_init(initW, initH, mono ? 0 : 1, fastBoot ? 1 : 0);
      mountPersistDocsVolume(false);
      if (mono) {
        dom.selDisplay.value = '512x342:mono-crt';
      } else if (explicitResParam) {
        const key = `${explicitResParam.w}x${explicitResParam.h}:color`;
        if (dom.selDisplay.querySelector(`option[value="${key}"]`)) {
          dom.selDisplay.value = key;
        }
      } else {
        dom.selDisplay.value = 'auto:color';
      }
      if (urlParam) {
        await mountFromUrl(urlParam, { filename: nameParam || '', standalone: false, updateUrl: false });
      } else if (demoParam) {
        await launchBySpec(demoParam, false, false);
      }
      prevAppRunning = mod._cm_is_app_running();
      presentFramebuffer();
      setBootProgress(100, 'Ready');
      dom.bootOverlay.classList.add('is-hidden');
      dom.canvas.focus();
    }

    window.classicMac = {
      module: mod,
      initStandalone: (w = 640, h = 500, color = true) => mod._cm_init_standalone(w, h, color ? 1 : 0) === 1,
      setSingleAppMode: (enabled) => mod._cm_set_single_app_mode(enabled ? 1 : 0),
      isSingleAppMode: () => mod._cm_is_single_app_mode() === 1,
      didSingleAppExit: () => mod._cm_did_single_app_exit() === 1,
      clearSingleAppExit: () => mod._cm_clear_single_app_exit(),
      mountBytes: (filename, uint8Array, autoLaunch = true) => {
        ensureDir('/drops');
        const path = `/drops/${filename.replace(/[/\\]/g, '_')}`;
        mod.FS.writeFile(path, uint8Array);
        const ok = withCString(path, (p) => mod._cm_mount_file(p, autoLaunch ? 1 : 0));
        presentFramebuffer();
        return ok === 1;
      },
      mountUrl: (url, options = {}) => mountFromUrl(url, options),
      openUrlDialog: (prefill) => openUrlModal(prefill),
      openSavesDialog: () => openSavesModal(),
      listSavedFiles: () => listSavedFiles(),
      flushSaves: async () => {
        if (mod && mod._cm_flush_saves) lastObservedPersistSeq = mod._cm_flush_saves();
        await syncIdbfs(false);
        return listSavedFiles();
      },
      launchPPCDemo: (name) => withCString(name, (p) => mod._cm_launch_ppc_demo(p)) === 1,
      launch68kApp: (name) => withCString(name, (p) => mod._cm_launch_68k_app(p)) === 1,
      stopApp: () => mod._cm_stop_app(),
      getStatus: () => mod.UTF8ToString(mod._cm_get_status()),
      getActiveApp: () => mod.UTF8ToString(mod._cm_get_active_app()),
      getRamMB: () => mod._cm_get_ram_mb(),
      getMips: () => mod._cm_get_mips(),
      getFrameSeq: () => (mod._cm_frame_seq ? mod._cm_frame_seq() : 0),
      getCursorGen: () => (mod._cm_cursor_gen ? mod._cm_cursor_gen() : 0),
      getRenderer: () => (gl ? 'webgl-sharp-bilinear' : 'canvas2d')
    };

    rafId = requestAnimationFrame(frameLoop);
  }

  boot();
})();
