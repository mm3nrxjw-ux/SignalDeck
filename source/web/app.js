'use strict';

/* SignalDeck web front-end — vanilla JS, no dependencies. */

const $ = (id) => document.getElementById(id);

const ICONS = {
  wave: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="M2 12h3l2-6 4 12 3-9 2 5 2-2h4"/></svg>',
  bolt: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="M13 2 4 14h6l-1 8 9-12h-6l1-8Z"/></svg>',
  beacon: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round"><circle cx="12" cy="12" r="2.2"/><path d="M7.8 7.8a6 6 0 0 0 0 8.4M16.2 7.8a6 6 0 0 1 0 8.4M5 5a10 10 0 0 0 0 14M19 5a10 10 0 0 1 0 14"/></svg>',
  type: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><rect x="3" y="6" width="18" height="12" rx="2"/><path d="M7 10h2M11 10h2M15 10h2M7 14h10"/></svg>',
  key: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><circle cx="7" cy="12" r="3"/><path d="M10 12h11M17 12v4M14 12v3"/></svg>',
  chat: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="M4 5h16v11H9l-5 4V5Z"/><path d="M8 9h8M8 12h5"/></svg>',
  image: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><rect x="3" y="5" width="18" height="14" rx="2"/><circle cx="8.5" cy="10" r="1.5"/><path d="m21 16-5-5-8 8"/></svg>',
  packet: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><rect x="3" y="4" width="7" height="6" rx="1.5"/><rect x="14" y="14" width="7" height="6" rx="1.5"/><path d="M10 7h4a3 3 0 0 1 3 3v4M14 17h-4a3 3 0 0 1-3-3v-4"/></svg>',
  mic: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><rect x="9" y="3" width="6" height="11" rx="3"/><path d="M5 11a7 7 0 0 0 14 0M12 18v3M8 21h8"/></svg>'
};

const MODES = [
  { id: 'ft8', group: 'Weak signal', label: 'FT8', sub: '15 s · 8-FSK', icon: 'wave', panel: 'ft8',
    desc: '15-second weak-signal mode · 8-FSK · 6.25 baud', badges: ['15 s slots', '8-FSK', '50 Hz'] },
  { id: 'ft4', group: 'Weak signal', label: 'FT4', sub: '7.5 s · 4-FSK', icon: 'bolt', panel: 'ft8',
    desc: '7.5-second fast weak-signal mode · 4-FSK · 23.4 baud', badges: ['7.5 s slots', '4-FSK', '83 Hz'] },
  { id: 'wspr', group: 'Weak signal', label: 'WSPR', sub: '2 min beacon · 4-FSK', icon: 'beacon', panel: 'wspr',
    desc: '2-minute weak-signal propagation beacon · 4-FSK · 1.46 Hz spacing', badges: ['120 s slots', '4-FSK', '~110 s'] },
  { id: 'rtty', group: 'Text & keyboard', label: 'RTTY', sub: '45.45 baud · ITA2', icon: 'type', panel: 'rtty',
    desc: 'Radioteletype · ITA2 5-bit Baudot · FSK', badges: ['45.45 baud', '170 Hz shift', 'ITA2'] },
  { id: 'cw', group: 'Text & keyboard', label: 'CW / CE', sub: 'Morse · adaptive RX', icon: 'key', panel: 'cw',
    desc: 'Morse CW / CE · keyboard keying and adaptive-speed decoding', badges: ['Morse', '5–45 WPM', 'Adaptive RX'] },
  { id: 'psk31', group: 'Text & keyboard', label: 'PSK31', sub: '31.25 baud · BPSK', icon: 'chat', panel: 'psk31',
    desc: '31.25 baud BPSK · varicode · narrowband keyboard chat', badges: ['31.25 baud', 'BPSK', 'Varicode'] },
  { id: 'sstv', group: 'Image', label: 'SSTV', sub: 'Martin · Scottie · Robot', icon: 'image', panel: 'sstv',
    desc: 'Analogue picture mode · Martin M1/M2 · Scottie S1/S2 · Robot 36', badges: ['FM subcarrier', 'VIS', '320×256'] },
  { id: 'ax25', group: 'Packet', label: 'AX.25 / APRS', sub: '1200 AFSK · KISS TNC', icon: 'packet', panel: 'ax25',
    desc: 'Packet radio & APRS · AX.25 UI frames over 1200 baud AFSK', badges: ['1200 AFSK', 'HDLC', 'KISS TCP'] },
  { id: 'freedv', group: 'Voice', label: 'FreeDV', sub: 'Codec2 digital voice', icon: 'mic', panel: 'freedv',
    desc: 'Open-source HF digital voice · Codec2 / FreeDV', badges: ['Codec2', '1600 / 700D', 'PTT'] }
];

const SSTV_LABELS = {
  martin_m1: 'Martin M1', martin_m2: 'Martin M2',
  scottie_s1: 'Scottie S1', scottie_s2: 'Scottie S2', robot_36: 'Robot 36'
};
const SSTV_DIMS = {
  martin_m1: [320, 256], martin_m2: [160, 256],
  scottie_s1: [320, 256], scottie_s2: [320, 256], robot_36: [320, 240]
};
const SSTV_DUR = { martin_m1: 114.3, martin_m2: 58.0, scottie_s1: 109.4, scottie_s2: 71.0, robot_36: 36.0 };
const FDV_IDS = { '1600': 0, '700D': 7, '700C': 6, '800xa': 5 };
const FDV_LABELS = { '1600': 'FreeDV 1600', '700D': 'FreeDV 700D', '700C': 'FreeDV 700C', '800xa': 'FreeDV 800XA' };
const TERM_IDS = { rtty: 'rttyTerm', cw: 'cwTerm', psk31: 'pskTerm' };

const PRESETS = [
  { mode: 'ft8', label: '160m · 1.840', dial: 1.840 },
  { mode: 'ft8', label: '80m · 3.573', dial: 3.573 },
  { mode: 'ft8', label: '40m · 7.074', dial: 7.074 },
  { mode: 'ft8', label: '30m · 10.136', dial: 10.136 },
  { mode: 'ft8', label: '20m · 14.074', dial: 14.074 },
  { mode: 'ft8', label: '17m · 18.100', dial: 18.100 },
  { mode: 'ft8', label: '15m · 21.074', dial: 21.074 },
  { mode: 'ft8', label: '12m · 24.915', dial: 24.915 },
  { mode: 'ft8', label: '10m · 28.074', dial: 28.074 },
  { mode: 'ft8', label: '6m · 50.313', dial: 50.313 },
  { mode: 'ft8', label: '2m · 144.174', dial: 144.174 },
  { mode: 'ft4', label: '80m · 3.575', dial: 3.575 },
  { mode: 'ft4', label: '40m · 7.047', dial: 7.047 },
  { mode: 'ft4', label: '30m · 10.140', dial: 10.140 },
  { mode: 'ft4', label: '20m · 14.080', dial: 14.080 },
  { mode: 'ft4', label: '15m · 21.140', dial: 21.140 },
  { mode: 'ft4', label: '10m · 28.180', dial: 28.180 },
  { mode: 'wspr', label: '160m · 1.8366', dial: 1.8366 },
  { mode: 'wspr', label: '80m · 3.5686', dial: 3.5686 },
  { mode: 'wspr', label: '40m · 7.0386', dial: 7.0386 },
  { mode: 'wspr', label: '30m · 10.1387', dial: 10.1387 },
  { mode: 'wspr', label: '20m · 14.0956', dial: 14.0956 },
  { mode: 'wspr', label: '17m · 18.1046', dial: 18.1046 },
  { mode: 'wspr', label: '15m · 21.0946', dial: 21.0946 },
  { mode: 'wspr', label: '12m · 24.9246', dial: 24.9246 },
  { mode: 'wspr', label: '10m · 28.1246', dial: 28.1246 },
  { mode: 'rtty', label: '80m · 3.580', dial: 3.580 },
  { mode: 'rtty', label: '40m · 7.040', dial: 7.040 },
  { mode: 'rtty', label: '20m · 14.080', dial: 14.080 },
  { mode: 'rtty', label: '15m · 21.080', dial: 21.080 },
  { mode: 'rtty', label: '10m · 28.080', dial: 28.080 },
  { mode: 'cw', label: '80m · 3.550', dial: 3.550 },
  { mode: 'cw', label: '40m · 7.030', dial: 7.030 },
  { mode: 'cw', label: '20m · 14.050', dial: 14.050 },
  { mode: 'cw', label: '15m · 21.050', dial: 21.050 },
  { mode: 'cw', label: '10m · 28.050', dial: 28.050 },
  { mode: 'psk31', label: '80m · 3.580', dial: 3.580 },
  { mode: 'psk31', label: '40m · 7.070', dial: 7.070 },
  { mode: 'psk31', label: '20m · 14.070', dial: 14.070 },
  { mode: 'psk31', label: '15m · 21.070', dial: 21.070 },
  { mode: 'psk31', label: '10m · 28.120', dial: 28.120 },
  { mode: 'sstv', label: '80m · 3.730', dial: 3.730 },
  { mode: 'sstv', label: '40m · 7.171', dial: 7.171 },
  { mode: 'sstv', label: '20m · 14.230', dial: 14.230 },
  { mode: 'sstv', label: '15m · 21.340', dial: 21.340 },
  { mode: 'sstv', label: '10m · 28.680', dial: 28.680 },
  { mode: 'sstv', label: '2m · 145.800', dial: 145.800 },
  { mode: 'ax25', label: '2m EU APRS · 144.800', dial: 144.800 },
  { mode: 'ax25', label: '2m US APRS · 144.390', dial: 144.390 },
  { mode: 'freedv', label: '80m · 3.693', dial: 3.693 },
  { mode: 'freedv', label: '40m · 7.177', dial: 7.177 },
  { mode: 'freedv', label: '20m · 14.236', dial: 14.236 },
  { mode: 'freedv', label: '15m · 21.236', dial: 21.236 },
  { mode: 'freedv', label: '10m · 28.330', dial: 28.330 }
];

const state = {
  mode: 'ft8',
  loaded: false,
  connected: false,
  callsign: 'MM3NR',
  grid: 'IO86',
  dial: 14.074,
  audio: {
    in_dev: -2, out_dev: -1, in_names: [], out_names: [], loop_noise: 0,
    backend: 0, backend_name: 'WASAPI shared', dev_version: 1,
    in_gain_db: 0, out_gain_db: 0, agc_enabled: 0, agc_target_db: -18, agc_max_gain_db: 24,
    limiter_enabled: 1, limiter_ceiling_db: -1,
    bp_enabled: 0, bp_low_hz: 300, bp_high_hz: 2700,
    notch_enabled: 0, notch_freq_hz: 1000, notch_q: 10,
    nr_enabled: 0, nr_strength: 0.5, smeter_offset_db: 0,
    dual_enabled: 0, slice_b_offset_hz: 1000, slice_b_width_hz: 300, slice_b_monitor_gain: 0.7,
    iq_enabled: 0, iq_sideband: 0, iq_offset_hz: 1500,
    rx_db: -120, rx_peak_db: -120, tx_db: -120, tx_peak_db: -120, out_db: -120, out_peak_db: -120,
    rx_dbm: -120, slice_a_db: -120, slice_b_db: -120,
    rec_active: 0, rec_seconds: 0, rec_has_data: 0, hw_in: 0, hw_out: 0
  },
  spectrum: { fft_size: 1024, avg: 1, span_hz: 3000 },
  sstv: { mode: 'martin_m1', version: 0, width: 0, height: 0, progress: 0 },
  freedv: { mode_id: 0, mode_name: 'FreeDV 1600', sync: 0, snr: 0 },
  kiss: { port: 8001, clients: 0, rx: 0, tx: 0 },
  rig: { enabled: 0, connected: 0, host: '127.0.0.1', port: 4532, split: 0, split_offset_khz: 0, ptt_mode: 'rigctld', ptt_port: 'COM3', ptt_invert: 0, ptt_tail_ms: 150, hw_ready: 0, error: '' },
  safety: { armed: 0, require_arm: 1, watchdog_s: 180, tripped: 0 },
  status: {},
  logs: {},
  lastLogId: {},
  spec: null,
  sstvHasImage: false,
  sstvVersion: 0,
  sstvUpload: null,
  sstvPreviewName: '',
  sstvTx: null,
  sstvFetching: false,
  sstvReload: false,
  lastDecode: '',
  lastReply: '',
  selectedMsg: '',
  selectedCall: '',
  selectedGrid: '',
  selectedDf: 0,
  callInfo: {},
  lookupPending: {},
  band: null,
  bandFetching: false,
  bandPending: false,
  lastBandVersion: -1,
  lastQsoLogVersion: -1,
  lastQsoCount: 0,
  lastPendingFilled: '',
  validatorTimer: null,
  qsoConfigChain: Promise.resolve(),
  qso: {
    stage: 'idle', stage_label: 'No QSO in progress', active: 0, progress: 0, mode: 'ft8',
    their_call: '', their_grid: '', their_dxcc: '', their_cq_zone: 0, their_itu_zone: 0,
    their_worked: 0, new_country: 0, new_grid: 0, their_report: 0, their_report_valid: 0,
    my_report: -10, their_exchange: '', tx_count: 0, retry_count: 0, retry_limit: 4,
    last_tx: '', last_tx_utc: '', last_rx_utc: '', started_utc: '', completed_utc: '',
    pending_msg: '', pending_freq: 0, pending: 0, last_error: '', auto_block: '',
    retry_exhausted: 0, auto: 0, review: 1, stop_on_73: 1, contest: 'none', exchange: '',
    report: -10, tx_freq: 1000, band: '20m', freq_mhz: 14.074, log_count: 0,
    log_version: 0, band_version: 0, worked_calls: 0, worked_grids: 0, worked_countries: 0,
    adif_path: '', recent: [], distance_km: 0, bearing_deg: 0
  },
  ftx: { iterations: 25, candidates: 140, min_score: 10, last_slot_valid: 0 },
  selftestPending: null,
  pttOn: false,
  es: null
};

/* ---------------- helpers ---------------- */

function esc(s) {
  return String(s == null ? '' : s).replace(/[&<>"']/g, (c) => (
    { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]
  ));
}
function shortName(s, n) {
  s = String(s || '');
  return s.length > n ? s.slice(0, n - 1) + '…' : s;
}
function clamp(v, lo, hi) { return Math.min(hi, Math.max(lo, v)); }
function nearBottom(el) { return el.scrollHeight - el.scrollTop - el.clientHeight < 70; }
function currentModeDef() { return MODES.find((m) => m.id === state.mode) || MODES[0]; }
function modeLabel(id) { const m = MODES.find((x) => x.id === id); return m ? m.label : id; }
function emptyState(icon, title, sub) {
  return `<div class="empty-state"><div class="empty-icon">${icon}</div><div>${esc(title)}</div><small>${sub}</small></div>`;
}
function bandForMHz(f) {
  f = Number(f) || 0;
  if (f >= 1.8 && f < 2.0) return '160m';
  if (f >= 3.5 && f < 4.0) return '80m';
  if (f >= 7.0 && f < 7.3) return '40m';
  if (f >= 10.1 && f < 10.15) return '30m';
  if (f >= 14.0 && f < 14.35) return '20m';
  if (f >= 18.068 && f < 18.168) return '17m';
  if (f >= 21.0 && f < 21.45) return '15m';
  if (f >= 24.89 && f < 24.99) return '12m';
  if (f >= 28.0 && f < 29.7) return '10m';
  if (f >= 50.0 && f < 54.0) return '6m';
  if (f >= 144.0 && f < 148.0) return '2m';
  if (f >= 430.0 && f < 440.0) return '70cm';
  return '';
}
function formatDial(f) {
  const n = Number(f) || 0;
  return String(Math.round(n * 1000) / 1000);
}
function toast(msg, kind, ms) {
  const box = $('toasts');
  if (!box) return;
  const el = document.createElement('div');
  el.className = 'toast ' + (kind || 'info');
  el.textContent = String(msg);
  box.appendChild(el);
  while (box.children.length > 4) box.firstChild.remove();
  setTimeout(() => {
    el.classList.add('out');
    setTimeout(() => el.remove(), 280);
  }, ms || 3800);
}
function setConnected(on) {
  state.connected = !!on;
  const pill = $('connPill'), txt = $('connText');
  if (!pill) return;
  pill.classList.remove('online', 'offline');
  pill.classList.add(on ? 'online' : 'offline');
  txt.textContent = on ? 'LIVE' : 'OFFLINE';
}

/* ---------------- API ---------------- */

async function postCmd(obj) {
  const r = await fetch('/api/command', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(obj)
  });
  let j = null;
  try { j = await r.json(); } catch (e) { /* ignore */ }
  if (!r.ok || !j || !j.ok) throw new Error((j && j.error) || ('Command failed (' + r.status + ')'));
  return j;
}
async function postRaw(url, body, ctype) {
  const r = await fetch(url, {
    method: 'POST',
    headers: { 'Content-Type': ctype || 'application/octet-stream' },
    body
  });
  let j = null;
  try { j = await r.json(); } catch (e) { /* ignore */ }
  if (!r.ok || !j || !j.ok) throw new Error((j && j.error) || ('Request failed (' + r.status + ')'));
  return j;
}

/* ---------------- sidebar ---------------- */

function buildSidebar() {
  const nav = $('modeNav');
  nav.innerHTML = '';
  let group = '';
  for (const m of MODES) {
    if (m.group !== group) {
      group = m.group;
      const g = document.createElement('div');
      g.className = 'nav-group-label';
      g.textContent = group;
      nav.appendChild(g);
    }
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'mode-item';
    btn.dataset.mode = m.id;
    btn.innerHTML = `<span class="mode-ico">${ICONS[m.icon] || ''}</span>` +
      `<span class="mode-text"><div class="mode-name">${esc(m.label)}</div>` +
      `<div class="mode-sub">${esc(m.sub)}</div></span>`;
    btn.addEventListener('click', () => { setMode(m.id); });
    nav.appendChild(btn);
  }
}

/* ---------------- state / chrome ---------------- */

function fillAudioSelect(sel, kind, names, current) {
  if (!sel) return;
  sel.innerHTML = '';
  const add = (val, label) => {
    const o = document.createElement('option');
    o.value = String(val);
    o.textContent = label;
    sel.appendChild(o);
  };
  if (kind === 'in') {
    add(-2, 'Loopback (internal demo)');
    add(-1, 'System default');
  } else {
    add(-2, 'None (mute)');
    add(-1, 'System default');
  }
  (names || []).forEach((n, i) => add(i, n));
  let found = false;
  for (const o of sel.options) if (o.value === String(current)) found = true;
  if (!found) add(current, (kind === 'in' ? 'Input ' : 'Output ') + current);
  sel.value = String(current);
}

function syncAudioFields() {
  const a = state.audio;
  fillAudioSelect($('selInput'), 'in', a.in_names, a.in_dev);
  fillAudioSelect($('setInput'), 'in', a.in_names, a.in_dev);
  fillAudioSelect($('selOutput'), 'out', a.out_names, a.out_dev);
  fillAudioSelect($('setOutput'), 'out', a.out_names, a.out_dev);
  const pct = Math.round(clamp(Number(a.loop_noise) || 0, 0, 0.4) * 100);
  const rn = $('rngNoise'), sn = $('setNoise');
  if (rn) rn.value = String(pct);
  if (sn) sn.value = String(pct);
  if ($('noiseVal')) $('noiseVal').textContent = pct + '%';
  if ($('setNoiseVal')) $('setNoiseVal').textContent = pct + '%';
  updateAudioLabels();
}

function updateAudioLabels() {
  const a = state.audio;
  let inName = 'Loopback';
  if (a.in_dev === -1) inName = 'Default input';
  else if (a.in_dev >= 0) inName = (a.in_names && a.in_names[a.in_dev]) || ('Input ' + a.in_dev);
  let outName = 'Default output';
  if (a.out_dev === -2) outName = 'Muted';
  else if (a.out_dev === -1) outName = 'Default output';
  else if (a.out_dev >= 0) outName = (a.out_names && a.out_names[a.out_dev]) || ('Output ' + a.out_dev);
  if ($('statusInput')) $('statusInput').textContent = shortName(inName, 32);
  if ($('statusOutput')) $('statusOutput').textContent = shortName(outName, 28);
  updateFdvHint();
}

function setIfNotFocused(id, val) {
  const el = $(id);
  if (el && document.activeElement !== el) el.value = val;
}

function updateDialBand() {
  const el = $('dialBand');
  if (!el) return;
  const band = bandForMHz(state.dial);
  const mode = state.mode === 'ax25' ? 'FM / AFSK' : 'USB';
  el.textContent = (band || 'Out of band') + ' · ' + mode;
  el.classList.toggle('warn', !band);
}

function pttModeLabel(m) {
  return { rigctld: 'CAT', serial_dtr: 'DTR', serial_rts: 'RTS', cm108: 'CM108', none: 'Manual' }[m] || m || '—';
}

function buildPresets() {
  const sel = $('bandPreset');
  if (!sel) return;
  sel.innerHTML = '';
  const custom = document.createElement('option');
  custom.value = '';
  custom.textContent = 'Custom / manual';
  sel.appendChild(custom);
  for (const m of MODES) {
    const list = PRESETS.filter((p) => p.mode === m.id);
    if (!list.length) continue;
    const og = document.createElement('optgroup');
    og.label = m.label;
    for (const p of list) {
      const o = document.createElement('option');
      o.value = p.mode + '|' + p.dial.toFixed(4);
      o.textContent = p.label;
      og.appendChild(o);
    }
    sel.appendChild(og);
  }
}

function syncPresetSelect() {
  const sel = $('bandPreset');
  if (!sel) return;
  const hit = PRESETS.find((p) => p.mode === state.mode && Math.abs(p.dial - state.dial) < 0.0005);
  sel.value = hit ? hit.mode + '|' + hit.dial.toFixed(4) : '';
}

async function applyPreset(value) {
  const parts = String(value || '').split('|');
  const mode = parts[0];
  const dial = parseFloat(parts[1]);
  if (!MODES.some((m) => m.id === mode) || !isFinite(dial)) { syncPresetSelect(); return; }
  if (state.mode !== mode) await setMode(mode);
  const ok = await saveStation({ dial });
  if (ok) toast(modeLabel(mode) + ' · ' + (bandForMHz(dial) || '') + ' · ' + dial.toFixed(3) + ' MHz', 'info');
  syncPresetSelect();
}

function syncStationFields() {
  if ($('sideCall')) $('sideCall').textContent = state.callsign;
  if ($('sideGrid')) $('sideGrid').textContent = state.grid;
  setIfNotFocused('ftxCall', state.callsign);
  setIfNotFocused('ftxGrid', state.grid);
  setIfNotFocused('wsprCall', state.callsign);
  setIfNotFocused('wsprGrid', state.grid);
  setIfNotFocused('setCall', state.callsign);
  setIfNotFocused('setGrid', state.grid);
  setIfNotFocused('dialInput', formatDial(state.dial));
  setIfNotFocused('setDial', formatDial(state.dial));
  updateDialBand();
  syncPresetSelect();
}

function syncRigFields(force) {
  const modal = $('settingsModal');
  if (!force && modal && modal.hidden) return;
  const rig = state.rig || {};
  const saf = state.safety || {};
  const setVal = (id, v) => { const el = $(id); if (el && (force || document.activeElement !== el)) el.value = v; };
  const setChk = (id, v) => { const el = $(id); if (el) el.checked = !!v; };
  setChk('setRigEnabled', rig.enabled);
  setVal('setRigHost', rig.host || '127.0.0.1');
  setVal('setRigPort', Number(rig.port) || 4532);
  const ptt = rig.ptt_mode || 'rigctld';
  const pttSel = $('setPttMode');
  if (pttSel) {
    let ok = false;
    for (const o of pttSel.options) if (o.value === ptt) ok = true;
    if (!ok) {
      const o = document.createElement('option');
      o.value = ptt;
      o.textContent = ptt;
      pttSel.appendChild(o);
    }
    pttSel.value = ptt;
  }
  setVal('setPttPort', rig.ptt_port || 'COM3');
  setVal('setPttTail', Number.isFinite(Number(rig.ptt_tail_ms)) ? Number(rig.ptt_tail_ms) : 150);
  setChk('setPttInvert', rig.ptt_invert);
  setChk('setRigSplit', rig.split);
  setVal('setSplitOffset', Number(rig.split_offset_khz) || 0);
  setVal('setWatchdog', Number(saf.watchdog_s) || 180);
  setChk('setRequireArm', saf.require_arm !== 0);
}

function updateRigUI() {
  const st = state.status || {};
  const rig = state.rig || {};
  const saf = state.safety || {};
  const pick = (k, fallback) => (st[k] !== undefined && st[k] !== null ? st[k] : fallback);
  const enabled = !!pick('rig_enabled', rig.enabled);
  const connected = !!pick('rig_connected', rig.connected);
  const split = !!pick('rig_split', rig.split);
  const ptt = !!pick('rig_ptt', rig.ptt);
  const hwReady = !!pick('rig_hw_ready', rig.hw_ready);
  const freq = Number(pick('rig_freq_hz', rig.freq_hz)) || 0;
  const txFreq = Number(pick('rig_tx_freq_hz', rig.tx_freq_hz)) || 0;
  const rigMode = String(pick('rig_mode', rig.mode) || '');
  const err = String(pick('rig_error', rig.error) || '');
  const rigName = String(pick('rig_name', rig.rig_name) || '');
  const pttMode = String(pick('rig_ptt_mode', rig.ptt_mode || 'none'));
  const host = rig.host || '127.0.0.1';
  const port = Number(rig.port) || 4532;
  const off = Number(rig.split_offset_khz) || 0;
  const armed = !!pick('tx_armed', saf.armed);
  const requireArm = !!pick('tx_require_arm', saf.require_arm);
  const tripped = !!pick('tx_tripped', saf.tripped);
  const hwPtt = pttMode === 'serial_dtr' || pttMode === 'serial_rts' || pttMode === 'cm108';

  if (st.tx_armed != null) saf.armed = armed;
  if (st.tx_require_arm != null) saf.require_arm = requireArm;
  if (st.tx_tripped != null) saf.tripped = tripped;
  if (st.rig_connected != null) rig.connected = connected;
  if (st.rig_enabled != null) rig.enabled = enabled;
  if (st.rig_error != null) rig.error = err;
  if (st.rig_hw_ready != null) rig.hw_ready = hwReady;
  state.rig = rig;
  state.safety = saf;

  const dot = $('rigDot');
  if (dot) {
    dot.classList.remove('on', 'err');
    if (enabled) {
      if (connected) dot.classList.add('on');
      else if (err) dot.classList.add('err');
    } else if (hwPtt) {
      if (hwReady) dot.classList.add('on');
      else if (err) dot.classList.add('err');
    }
  }
  const nameEl = $('rigName');
  if (nameEl) {
    if (enabled) {
      nameEl.textContent = connected
        ? (rigName || (host + ':' + port))
        : (host + ':' + port + (err ? ' — ' + err : ' — connecting…'));
    } else if (hwPtt) {
      nameEl.textContent = 'PTT ' + pttModeLabel(pttMode) + (hwReady ? ' ready' : (err ? ' — ' + err : ' unavailable')) + (rig.ptt_port ? ' · ' + rig.ptt_port : '');
    } else if (pttMode === 'rigctld') {
      nameEl.textContent = 'Rig control off';
    } else {
      nameEl.textContent = 'Audio only · manual PTT';
    }
  }
  if ($('rigFreq')) $('rigFreq').textContent = connected && freq > 0 ? (freq / 1e6).toFixed(4) + ' MHz' : '—';
  if ($('rigMode')) $('rigMode').textContent = connected ? rigMode : '';
  const splitEl = $('rigSplitBadge');
  if (splitEl) {
    const show = enabled && split;
    splitEl.hidden = !show;
    splitEl.textContent = 'SPLIT ' + (off >= 0 ? '+' : '') + off.toFixed(1) + ' kHz';
    splitEl.title = txFreq > 0 ? 'TX ' + (txFreq / 1e6).toFixed(4) + ' MHz' : 'Split RX/TX offset';
  }
  if ($('rigPttBadge')) $('rigPttBadge').hidden = !ptt;

  const hasP = !!pick('rig_has_power', rig.has_power);
  const hasS = !!pick('rig_has_swr', rig.has_swr);
  const hasA = !!pick('rig_has_alc', rig.has_alc);
  const pwr = Number(pick('rig_power', rig.power)) || 0;
  const swr = Number(pick('rig_swr', rig.swr)) || 0;
  const alc = Number(pick('rig_alc', rig.alc)) || 0;
  const pwrEl = $('rigPower'), swrEl = $('rigSwr'), alcEl = $('rigAlc');
  if (pwrEl) pwrEl.textContent = hasP ? (pwr <= 1.5 ? Math.round(pwr * 100) + '%' : pwr.toFixed(1)) : '—';
  if (swrEl) {
    swrEl.textContent = hasS && swr > 0 ? swr.toFixed(1) + ':1' : '—';
    if (swrEl.parentElement) swrEl.parentElement.classList.toggle('warn', hasS && swr > 3.0);
  }
  if (alcEl) {
    alcEl.textContent = hasA ? (alc <= 1.5 ? Math.round(alc * 100) + '%' : alc.toFixed(2)) : '—';
    if (alcEl.parentElement) alcEl.parentElement.classList.toggle('warn', hasA && alc > 0.85);
  }

  const arm = $('btnArmTx');
  if (arm) {
    arm.classList.toggle('armed', armed && !tripped);
    arm.classList.toggle('tripped', tripped);
    arm.textContent = tripped ? 'TX TRIPPED' : (armed ? 'TX ARMED' : (requireArm ? 'ARM TX' : 'TX READY'));
    arm.title = tripped
      ? 'Watchdog tripped — click to clear and re-arm'
      : (armed ? 'TX armed — click to disarm' : (requireArm ? 'Click to arm transmission' : 'Arming not required — click to arm anyway'));
  }
  if ($('statusRig')) $('statusRig').textContent = enabled ? (connected ? 'CAT' : 'No CAT') : (hwPtt ? 'PTT ' + pttModeLabel(pttMode) : 'Off');
  if ($('rigLed')) $('rigLed').classList.toggle('on', enabled ? connected : (hwPtt && hwReady));
}

function syncSstvFields() {
  const sel = $('sstvMode');
  if (sel) {
    const v = state.sstv.mode || 'martin_m1';
    let ok = false;
    for (const o of sel.options) if (o.value === v) ok = true;
    if (ok) sel.value = v;
  }
  updateSstvStatus();
}

function fdvIdToValue(id) {
  if (id === 7) return '700D';
  if (id === 6) return '700C';
  if (id === 5) return '800xa';
  return '1600';
}

function syncFreedvFields() {
  const sel = $('fdvMode');
  if (sel) sel.value = fdvIdToValue(state.freedv.mode_id);
  if ($('fdvModeName')) $('fdvModeName').textContent = state.freedv.mode_name || 'FreeDV 1600';
}

function updateFdvHint() {
  const el = $('fdvHint');
  if (!el) return;
  if (state.audio.in_dev === -2) {
    el.innerHTML = 'Internal loopback is active: <b>Transmit test speech</b> sends 5 s of speech through the FreeDV modem, decodes it and plays it on the selected output. Select a microphone input to use live PTT.';
  } else {
    el.innerHTML = 'Live microphone input is selected. Toggle <b>PTT</b> to encode microphone audio to the transmitter; turn it off to return to receive.';
  }
}

function updateSstvStatus() {
  const el = $('sstvStatus');
  if (!el) return;
  if (state.sstvTx) return;
  const prog = Number(state.sstv.progress) || 0;
  if (prog > 0.01 && prog < 0.98) {
    el.textContent = 'Receiving · ' + Math.round(prog * 100) + '%';
    return;
  }
  if (state.sstvPreviewName) {
    el.textContent = 'Ready · ' + state.sstvPreviewName;
    return;
  }
  if (state.sstvHasImage) {
    const label = SSTV_LABELS[state.sstv.mode] || state.sstv.mode || 'SSTV';
    el.textContent = label + ' · ' + state.sstv.width + '×' + state.sstv.height;
  } else {
    el.textContent = 'No image yet';
  }
}

function fmtDb(v) {
  const n = Number(v);
  if (!isFinite(n) || n <= -110) return '—';
  return n.toFixed(1) + ' dBFS';
}
function fmtDbShort(v) {
  const n = Number(v);
  if (!isFinite(n) || n <= -110) return '—';
  return n.toFixed(1);
}
function dbPct(v) {
  const n = Number(v);
  if (!isFinite(n)) return 0;
  return clamp(((n + 70) / 70) * 100, 0, 100);
}
function sMeterText(dbm) {
  const n = Number(dbm);
  if (!isFinite(n) || n < -110) return 'S —';
  const s9 = state.dial >= 30 ? -93 : -73;
  if (n >= s9) return 'S9+' + Math.max(0, Math.round(n - s9)) + ' · ' + n.toFixed(0) + ' dBm';
  const s = clamp(Math.round(9 + (n - s9) / 6), 0, 9);
  return 'S' + s + ' · ' + n.toFixed(0) + ' dBm';
}
let devRefreshPending = false;
async function refreshDevices() {
  if (devRefreshPending) return;
  devRefreshPending = true;
  try {
    const r = await fetch('/api/state');
    if (r.ok) {
      applyState(await r.json());
      syncAudioFields();
      toast('Audio device list refreshed', 'info', 2200);
    }
  } catch (e) { /* ignore */ }
  finally { devRefreshPending = false; }
}
function syncAudioModalFields() {
  const a = state.audio || {};
  const setVal = (id, v) => { const el = $(id); if (el) el.value = v; };
  const setChk = (id, v) => { const el = $(id); if (el) el.checked = !!v; };
  setVal('setInGain', Number(a.in_gain_db) || 0);
  setVal('setOutGain', Number(a.out_gain_db) || 0);
  setVal('setSmeterOff', Number(a.smeter_offset_db) || 0);
  setChk('setAgc', a.agc_enabled);
  setVal('setAgcTarget', Number.isFinite(Number(a.agc_target_db)) ? Number(a.agc_target_db) : -18);
  setVal('setAgcMax', Number.isFinite(Number(a.agc_max_gain_db)) ? Number(a.agc_max_gain_db) : 24);
  setChk('setLimiter', a.limiter_enabled);
  setVal('setLimiterCeil', Number.isFinite(Number(a.limiter_ceiling_db)) ? Number(a.limiter_ceiling_db) : -1);
  setChk('setBp', a.bp_enabled);
  setVal('setBpLow', Number(a.bp_low_hz) || 300);
  setVal('setBpHigh', Number(a.bp_high_hz) || 2700);
  setChk('setNotch', a.notch_enabled);
  setVal('setNotchFreq', Number(a.notch_freq_hz) || 1000);
  setVal('setNotchQ', Number(a.notch_q) || 10);
  setChk('setNr', a.nr_enabled);
  setVal('setNrStrength', (Number.isFinite(Number(a.nr_strength)) ? Number(a.nr_strength) : 0.5).toFixed(2));
  setChk('setDual', a.dual_enabled);
  setVal('setSliceBOffset', Number(a.slice_b_offset_hz) || 1000);
  setVal('setSliceBWidth', Number(a.slice_b_width_hz) || 300);
  setVal('setSliceBGain', (Number.isFinite(Number(a.slice_b_monitor_gain)) ? Number(a.slice_b_monitor_gain) : 0.7).toFixed(2));
  setChk('setIq', a.iq_enabled);
  setVal('setIqSide', a.iq_sideband ? '1' : '0');
  setVal('setIqOffset', Number.isFinite(Number(a.iq_offset_hz)) ? Number(a.iq_offset_hz) : 1500);
  setVal('setAudioBackend', String(Number(a.backend) || 0));
}
function openAudioModal() {
  syncAudioModalFields();
  updateAudioUI();
  const modal = $('audioModal');
  if (modal) modal.hidden = false;
}
function closeAudioModal() {
  const modal = $('audioModal');
  if (modal) modal.hidden = true;
}
async function saveAudioModal() {
  const num = (id, def) => {
    const el = $(id);
    if (!el) return def;
    const v = Number(el.value);
    return isFinite(v) ? v : def;
  };
  const payload = {
    action: 'audio_config',
    backend: Number($('setAudioBackend') ? $('setAudioBackend').value : 0) || 0,
    in_gain_db: num('setInGain', 0),
    out_gain_db: num('setOutGain', 0),
    smeter_offset_db: num('setSmeterOff', 0),
    agc: $('setAgc') ? $('setAgc').checked : false,
    agc_target_db: num('setAgcTarget', -18),
    agc_max_gain_db: num('setAgcMax', 24),
    limiter: $('setLimiter') ? $('setLimiter').checked : true,
    limiter_ceiling_db: num('setLimiterCeil', -1),
    bp: $('setBp') ? $('setBp').checked : false,
    bp_low_hz: num('setBpLow', 300),
    bp_high_hz: num('setBpHigh', 2700),
    notch: $('setNotch') ? $('setNotch').checked : false,
    notch_freq_hz: num('setNotchFreq', 1000),
    notch_q: num('setNotchQ', 10),
    nr: $('setNr') ? $('setNr').checked : false,
    nr_strength: num('setNrStrength', 0.5),
    dual: $('setDual') ? $('setDual').checked : false,
    slice_b_offset_hz: num('setSliceBOffset', 1000),
    slice_b_width_hz: num('setSliceBWidth', 300),
    slice_b_monitor_gain: num('setSliceBGain', 0.7),
    iq: $('setIq') ? $('setIq').checked : false,
    iq_sideband: Number($('setIqSide') ? $('setIqSide').value : 0) || 0,
    iq_offset_hz: num('setIqOffset', 1500)
  };
  try {
    await postCmd(payload);
  } catch (e) {
    toast(e.message, 'err');
    return;
  }
  Object.assign(state.audio, {
    backend: payload.backend,
    in_gain_db: payload.in_gain_db, out_gain_db: payload.out_gain_db, smeter_offset_db: payload.smeter_offset_db,
    agc_enabled: payload.agc ? 1 : 0, agc_target_db: payload.agc_target_db, agc_max_gain_db: payload.agc_max_gain_db,
    limiter_enabled: payload.limiter ? 1 : 0, limiter_ceiling_db: payload.limiter_ceiling_db,
    bp_enabled: payload.bp ? 1 : 0, bp_low_hz: payload.bp_low_hz, bp_high_hz: payload.bp_high_hz,
    notch_enabled: payload.notch ? 1 : 0, notch_freq_hz: payload.notch_freq_hz, notch_q: payload.notch_q,
    nr_enabled: payload.nr ? 1 : 0, nr_strength: payload.nr_strength,
    dual_enabled: payload.dual ? 1 : 0, slice_b_offset_hz: payload.slice_b_offset_hz, slice_b_width_hz: payload.slice_b_width_hz, slice_b_monitor_gain: payload.slice_b_monitor_gain,
    iq_enabled: payload.iq ? 1 : 0, iq_sideband: payload.iq_sideband, iq_offset_hz: payload.iq_offset_hz
  });
  closeAudioModal();
  updateChrome();
  if (wf && wf.canvas) drawWaterfallFrame();
  toast('Audio settings applied', 'ok');
}
async function calibrateInputGain() {
  const target = Number($('setAgcTarget') ? $('setAgcTarget').value : -18) || -18;
  try {
    const r = await postCmd({ action: 'audio_calibrate', mode: 'set_input_gain', target_db: target });
    if (r.gain_db != null) {
      state.audio.in_gain_db = Number(r.gain_db);
      if ($('setInGain')) $('setInGain').value = Number(r.gain_db).toFixed(1);
    }
    toast(r.info || 'Input gain calibrated', 'ok', 5000);
    updateChrome();
  } catch (e) { toast(e.message, 'err'); }
}
async function playCalibrationTone() {
  try {
    await postCmd({ action: 'audio_calibrate', mode: 'play_tone' });
    toast('Calibration tone transmitted: 1 kHz, -18 dBFS, 2 s', 'ok');
  } catch (e) { toast(e.message, 'err', 6000); }
}
async function resetCalibration() {
  try {
    await postCmd({ action: 'audio_calibrate', mode: 'reset' });
    state.audio.in_gain_db = 0;
    state.audio.out_gain_db = 0;
    state.audio.smeter_offset_db = 0;
    syncAudioModalFields();
    toast('Calibration reset', 'info');
    updateChrome();
  } catch (e) { toast(e.message, 'err'); }
}
function bandpassPresetForMode() {
  const map = {
    ft8: [200, 2700], ft4: [200, 2700], wspr: [1200, 1800],
    rtty: [1500, 2500], cw: [400, 900], psk31: [900, 1100],
    sstv: [300, 2700], ax25: [1100, 2300], freedv: [200, 3400]
  };
  const p = map[state.mode] || [300, 2700];
  if ($('setBp')) $('setBp').checked = true;
  if ($('setBpLow')) $('setBpLow').value = p[0];
  if ($('setBpHigh')) $('setBpHigh').value = p[1];
  toast('Bandpass preset ' + p[0] + '–' + p[1] + ' Hz for ' + modeLabel(state.mode) + ' — click Apply & close', 'info', 4000);
}
async function toggleRec() {
  const active = !!state.audio.rec_active;
  try {
    await postCmd({ action: active ? 'rec_stop' : 'rec_start' });
    state.audio.rec_active = active ? 0 : 1;
    if (!active) state.audio.rec_seconds = 0;
    toast(active ? 'RX recording stopped' : 'RX recording started', active ? 'info' : 'ok');
    updateChrome();
  } catch (e) { toast(e.message, 'err'); }
}
async function recCommand(action, msg) {
  try {
    await postCmd({ action });
    if (msg) toast(msg, 'info');
    updateChrome();
  } catch (e) { toast(e.message, 'err'); }
}
function recDownload() {
  if (!state.audio.rec_has_data) { toast('No RX recording available yet', 'err'); return; }
  window.location.href = '/api/rec.wav';
}
async function recDecode() {
  if (!state.audio.rec_has_data) { toast('No RX recording available yet', 'err'); return; }
  const mode = state.mode;
  const q = new URLSearchParams();
  q.set('mode', mode);
  if (mode === 'rtty') {
    q.set('baud', $('rttyBaud').value);
    q.set('shift', $('rttyShift').value);
    q.set('mark', $('rttyMark').value);
    q.set('reverse', $('rttyReverse').checked ? '1' : '0');
  } else if (mode === 'cw') {
    q.set('wpm', $('cwWpm').value);
    q.set('tone', $('cwTone').value);
  } else if (mode === 'psk31') {
    q.set('tone', $('pskTone').value);
  }
  try {
    const r = await postRaw('/api/rec/decode?' + q.toString(), '', 'application/json');
    toast(r.info || ('Recording decoded: ' + (r.count || 0)), 'ok', 5000);
    await loadLog(mode);
  } catch (e) { toast(e.message, 'err', 6000); }
}
function updateAudioUI() {
  const st = state.status || {};
  const a = state.audio || {};
  if (st.rx_db != null) a.rx_db = Number(st.rx_db);
  if (st.rx_peak_db != null) a.rx_peak_db = Number(st.rx_peak_db);
  if (st.tx_db != null) a.tx_db = Number(st.tx_db);
  if (st.tx_peak_db != null) a.tx_peak_db = Number(st.tx_peak_db);
  if (st.out_db != null) a.out_db = Number(st.out_db);
  if (st.out_peak_db != null) a.out_peak_db = Number(st.out_peak_db);
  if (st.rx_dbm != null) a.rx_dbm = Number(st.rx_dbm);
  if (st.slice_a_db != null) a.slice_a_db = Number(st.slice_a_db);
  if (st.slice_b_db != null) a.slice_b_db = Number(st.slice_b_db);
  if (st.rec_active != null) a.rec_active = st.rec_active ? 1 : 0;
  if (st.rec_seconds != null) a.rec_seconds = Number(st.rec_seconds) || 0;
  if (st.rec_has_data != null) a.rec_has_data = st.rec_has_data ? 1 : 0;
  if (st.audio_backend) a.backend_name = st.audio_backend;
  if (st.agc_enabled != null) a.agc_enabled = st.agc_enabled ? 1 : 0;
  if (st.limiter_enabled != null) a.limiter_enabled = st.limiter_enabled ? 1 : 0;
  if (st.bp_enabled != null) a.bp_enabled = st.bp_enabled ? 1 : 0;
  if (st.notch_enabled != null) a.notch_enabled = st.notch_enabled ? 1 : 0;
  if (st.nr_enabled != null) a.nr_enabled = st.nr_enabled ? 1 : 0;
  if (st.dual_enabled != null) a.dual_enabled = st.dual_enabled ? 1 : 0;
  if (st.iq_enabled != null) a.iq_enabled = st.iq_enabled ? 1 : 0;
  if (st.audio_dev_version != null) {
    const nv = Number(st.audio_dev_version);
    if (nv && nv !== a.dev_version) { a.dev_version = nv; refreshDevices(); }
  }
  if ($('rigInDb')) $('rigInDb').textContent = fmtDbShort(a.rx_db);
  if ($('rigOutDb')) $('rigOutDb').textContent = fmtDbShort(a.out_db);
  if ($('sMeter')) $('sMeter').textContent = sMeterText(a.rx_dbm);
  const rb = $('btnRecToggle');
  if (rb) {
    rb.classList.toggle('recording', !!a.rec_active);
    rb.textContent = a.rec_active ? '● ' + (Number(a.rec_seconds) || 0).toFixed(1) + 's' : '● REC';
  }
  if ($('amRxDb')) $('amRxDb').textContent = fmtDb(a.rx_db);
  if ($('amRxPeak')) $('amRxPeak').textContent = 'peak ' + fmtDb(a.rx_peak_db);
  if ($('amRxBar')) $('amRxBar').style.width = dbPct(a.rx_db) + '%';
  if ($('amOutDb')) $('amOutDb').textContent = fmtDb(a.out_db);
  if ($('amOutPeak')) $('amOutPeak').textContent = 'peak ' + fmtDb(a.out_peak_db);
  if ($('amOutBar')) $('amOutBar').style.width = dbPct(a.out_db) + '%';
  if ($('sliceMeters')) $('sliceMeters').textContent = 'A ' + fmtDb(a.slice_a_db) + ' · B ' + fmtDb(a.slice_b_db);
  if ($('audioBackendInfo')) {
    $('audioBackendInfo').textContent = (a.backend_name || '—') + ' · ' + (a.hw_out ? 'out open' : 'out closed') + ' · ' + (a.hw_in ? 'in open' : 'in closed');
  }
  if ($('recStatus')) {
    if (a.rec_active) $('recStatus').textContent = 'Recording · ' + (Number(a.rec_seconds) || 0).toFixed(1) + ' s';
    else if (a.rec_has_data) $('recStatus').textContent = 'Recording ready · ' + (Number(a.rec_seconds) || 0).toFixed(1) + ' s · rolling buffer keeps last 30 s';
    else $('recStatus').textContent = 'No recording · rolling buffer keeps the last 30 s';
  }
  if ($('btnRecStart')) $('btnRecStart').disabled = !!a.rec_active;
  if ($('btnRecStop')) $('btnRecStop').disabled = !a.rec_active;
  if ($('btnRecDownload')) $('btnRecDownload').disabled = !a.rec_has_data;
  if ($('btnRecDecode')) $('btnRecDecode').disabled = !a.rec_has_data;
  state.audio = a;
}

function updateChrome() {
  const st = state.status || {};
  const txActive = !!st.tx_active;
  const txSec = Number(st.tx_seconds) || 0;
  const mode = state.mode;
  let queued = false;
  if (txActive) {
    if (mode === 'ft8') queued = txSec > 12.94;
    else if (mode === 'ft4') queued = txSec > 5.3;
    else if (mode === 'wspr') queued = txSec > 110.9;
  }
  const pill = $('txPill'), txt = $('txPillText');
  if (pill && txt) {
    pill.classList.remove('tx', 'queued', 'rx');
    if (txActive && !queued) { pill.classList.add('tx'); txt.textContent = 'TRANSMITTING'; }
    else if (queued) { pill.classList.add('queued'); txt.textContent = 'TX QUEUED'; }
    else if ((Number(st.rx_level) || 0) > 0.004) { pill.classList.add('rx'); txt.textContent = 'RECEIVING'; }
    else { txt.textContent = 'RECEIVE'; }
  }
  if ($('statusMsg')) $('statusMsg').textContent = st.status || 'Ready';

  const rxPct = clamp(Math.round((Number(st.rx_level) || 0) * 300), 0, 100);
  const txPct = clamp(Math.round((Number(st.tx_level) || 0) * 300), 0, 100);
  if ($('fdvRxBar')) $('fdvRxBar').style.width = rxPct + '%';
  if ($('fdvTxBar')) $('fdvTxBar').style.width = txPct + '%';

  const sync = !!st.freedv_sync;
  const syncEl = $('fdvSync');
  if (syncEl) {
    syncEl.textContent = sync ? 'SYNC' : 'NO SYNC';
    syncEl.classList.toggle('sync', sync);
    syncEl.classList.toggle('nosync', !sync);
  }
  if ($('fdvSnr')) $('fdvSnr').textContent = sync ? (Number(st.freedv_snr) || 0).toFixed(1) + ' dB' : '— dB';
  if ($('btnFdvPtt')) $('btnFdvPtt').classList.toggle('on', !!(st.freedv_ptt || state.pttOn));

  const kp = Number(st.kiss_port) || state.kiss.port || 8001;
  if ($('kissPort')) $('kissPort').textContent = '127.0.0.1:' + kp;
  if ($('statusKiss')) $('statusKiss').textContent = String(kp);
  if ($('kissClients')) $('kissClients').textContent = String(Number(st.kiss_clients) || 0);
  if ($('kissRx')) $('kissRx').textContent = String(Number(st.kiss_rx) || 0);
  if ($('kissTx')) $('kissTx').textContent = String(Number(st.kiss_tx) || 0);
  if ($('kissLed')) $('kissLed').classList.toggle('on', (Number(st.kiss_clients) || 0) > 0);

  const sstvProg = Number(st.sstv_progress) || 0;
  if (sstvProg !== state.sstv.progress) {
    state.sstv.progress = sstvProg;
    if (!state.sstvTx) updateSstvStatus();
  }
  if (Number(st.sstv_version) > state.sstvVersion && !state.sstvFetching) {
    loadSstvImage();
  }
  updateRigUI();
  updateAudioUI();
  updateQsoUI();
  syncFtxTuning();
}

function applyState(st) {
  if (!st || typeof st !== 'object') return;
  state.callsign = st.callsign || state.callsign;
  state.grid = st.grid || state.grid;
  state.dial = Number(st.dial) || state.dial;
  if (st.audio) {
    const a = st.audio;
    state.audio = Object.assign({}, state.audio, {
      in_dev: Number(a.in_dev),
      out_dev: Number(a.out_dev),
      in_names: Array.isArray(a.in_names) ? a.in_names.slice() : [],
      out_names: Array.isArray(a.out_names) ? a.out_names.slice() : [],
      loop_noise: Number(a.loop_noise) || 0,
      backend: Number(a.backend) || 0,
      backend_name: a.backend_name || state.audio.backend_name,
      dev_version: Number(a.dev_version) || state.audio.dev_version,
      in_gain_db: Number(a.in_gain_db) || 0,
      out_gain_db: Number(a.out_gain_db) || 0,
      agc_enabled: a.agc_enabled ? 1 : 0,
      agc_target_db: Number.isFinite(Number(a.agc_target_db)) ? Number(a.agc_target_db) : -18,
      agc_max_gain_db: Number.isFinite(Number(a.agc_max_gain_db)) ? Number(a.agc_max_gain_db) : 24,
      limiter_enabled: a.limiter_enabled ? 1 : 0,
      limiter_ceiling_db: Number.isFinite(Number(a.limiter_ceiling_db)) ? Number(a.limiter_ceiling_db) : -1,
      bp_enabled: a.bp_enabled ? 1 : 0,
      bp_low_hz: Number(a.bp_low_hz) || 300,
      bp_high_hz: Number(a.bp_high_hz) || 2700,
      notch_enabled: a.notch_enabled ? 1 : 0,
      notch_freq_hz: Number(a.notch_freq_hz) || 1000,
      notch_q: Number(a.notch_q) || 10,
      nr_enabled: a.nr_enabled ? 1 : 0,
      nr_strength: Number.isFinite(Number(a.nr_strength)) ? Number(a.nr_strength) : 0.5,
      smeter_offset_db: Number(a.smeter_offset_db) || 0,
      dual_enabled: a.dual_enabled ? 1 : 0,
      slice_b_offset_hz: Number(a.slice_b_offset_hz) || 1000,
      slice_b_width_hz: Number(a.slice_b_width_hz) || 300,
      slice_b_monitor_gain: Number.isFinite(Number(a.slice_b_monitor_gain)) ? Number(a.slice_b_monitor_gain) : 0.7,
      iq_enabled: a.iq_enabled ? 1 : 0,
      iq_sideband: a.iq_sideband ? 1 : 0,
      iq_offset_hz: Number(a.iq_offset_hz) || 1500,
      rx_db: Number.isFinite(Number(a.rx_db)) ? Number(a.rx_db) : -120,
      rx_peak_db: Number.isFinite(Number(a.rx_peak_db)) ? Number(a.rx_peak_db) : -120,
      tx_db: Number.isFinite(Number(a.tx_db)) ? Number(a.tx_db) : -120,
      tx_peak_db: Number.isFinite(Number(a.tx_peak_db)) ? Number(a.tx_peak_db) : -120,
      out_db: Number.isFinite(Number(a.out_db)) ? Number(a.out_db) : -120,
      out_peak_db: Number.isFinite(Number(a.out_peak_db)) ? Number(a.out_peak_db) : -120,
      rx_dbm: Number.isFinite(Number(a.rx_dbm)) ? Number(a.rx_dbm) : -120,
      slice_a_db: Number.isFinite(Number(a.slice_a_db)) ? Number(a.slice_a_db) : -120,
      slice_b_db: Number.isFinite(Number(a.slice_b_db)) ? Number(a.slice_b_db) : -120,
      rec_active: a.rec_active ? 1 : 0,
      rec_seconds: Number(a.rec_seconds) || 0,
      rec_has_data: a.rec_has_data ? 1 : 0,
      hw_in: a.hw_in ? 1 : 0,
      hw_out: a.hw_out ? 1 : 0
    });
  }
  if (st.spectrum) {
    state.spectrum = {
      fft_size: Number(st.spectrum.fft_size) || 1024,
      avg: Number(st.spectrum.avg) || 1,
      span_hz: Number(st.spectrum.span_hz) || 3000
    };
    if (wf && wf.canvas) syncWfControls();
  }
  if (st.sstv) {
    state.sstv = {
      mode: st.sstv.mode || 'martin_m1',
      version: Number(st.sstv.version) || 0,
      width: Number(st.sstv.width) || 0,
      height: Number(st.sstv.height) || 0,
      progress: Number(st.sstv.progress) || 0
    };
  }
  if (st.freedv) {
    state.freedv = {
      mode_id: Number(st.freedv.mode_id) || 0,
      mode_name: st.freedv.mode_name || 'FreeDV 1600',
      sync: Number(st.freedv.sync) || 0,
      snr: Number(st.freedv.snr) || 0
    };
  }
  if (st.kiss) {
    state.kiss = {
      port: Number(st.kiss.port) || 8001,
      clients: Number(st.kiss.clients) || 0,
      rx: Number(st.kiss.rx) || 0,
      tx: Number(st.kiss.tx) || 0
    };
  }
  if (st.ftx) {
    state.ftx = {
      iterations: Number(st.ftx.iterations) || 25,
      candidates: Number(st.ftx.candidates) || 140,
      min_score: Number(st.ftx.min_score) || 0,
      last_slot_valid: st.ftx.last_slot_valid ? 1 : 0
    };
  }
  if (st.qso) {
    state.qso = Object.assign({}, state.qso, st.qso);
    state.qso.recent = Array.isArray(st.qso.recent) ? st.qso.recent.slice() : [];
    state.qso.log_version = Number(st.qso.log_version) || 0;
    state.qso.band_version = Number(st.qso.band_version) || 0;
  }
  if (st.rig) {
    state.rig = Object.assign({}, state.rig, {
      enabled: st.rig.enabled ? 1 : 0,
      connected: st.rig.connected ? 1 : 0,
      host: st.rig.host || state.rig.host,
      port: Number(st.rig.port) || 4532,
      split: st.rig.split ? 1 : 0,
      split_offset_khz: Number(st.rig.split_offset_khz) || 0,
      ptt_mode: st.rig.ptt_mode || 'none',
      ptt_port: st.rig.ptt_port || 'COM3',
      ptt_invert: st.rig.ptt_invert ? 1 : 0,
      ptt_tail_ms: Number.isFinite(Number(st.rig.ptt_tail_ms)) ? Number(st.rig.ptt_tail_ms) : 150,
      freq_hz: Number(st.rig.freq_hz) || 0,
      tx_freq_hz: Number(st.rig.tx_freq_hz) || 0,
      mode: st.rig.mode || '',
      ptt: st.rig.ptt ? 1 : 0,
      power: Number(st.rig.power) || 0,
      swr: Number(st.rig.swr) || 0,
      alc: Number(st.rig.alc) || 0,
      has_power: st.rig.has_power ? 1 : 0,
      has_swr: st.rig.has_swr ? 1 : 0,
      has_alc: st.rig.has_alc ? 1 : 0,
      hw_ready: st.rig.hw_ready ? 1 : 0,
      rig_name: st.rig.rig_name || '',
      error: st.rig.error || ''
    });
  }
  if (st.safety) {
    state.safety = {
      armed: st.safety.armed ? 1 : 0,
      require_arm: st.safety.require_arm ? 1 : 0,
      watchdog_s: Number(st.safety.watchdog_s) || 180,
      tripped: st.safety.tripped ? 1 : 0
    };
  }
  if (st.mode && MODES.some((m) => m.id === st.mode)) state.mode = st.mode;
  syncStationFields();
  syncAudioFields();
  syncSstvFields();
  syncFreedvFields();
  syncRigFields(false);
  syncQsoFields();
  syncFtxTuning();
  updateModeUI();
  if (state.sstv.version > 0) loadSstvImage();
  if (st.status) state.status = Object.assign({}, state.status, { status: st.status });
  updateChrome();
  state.loaded = true;
}

/* ---------------- mode switching ---------------- */

function updateModeUI() {
  const m = currentModeDef();
  document.querySelectorAll('#modeNav .mode-item').forEach((el) => {
    el.classList.toggle('active', el.dataset.mode === state.mode);
  });
  document.querySelectorAll('.mode-panel').forEach((el) => el.classList.remove('active'));
  const panel = $('panel-' + (m.panel || m.id));
  if (panel) panel.classList.add('active');
  if ($('modeTitle')) $('modeTitle').textContent = m.label;
  if ($('modeDesc')) $('modeDesc').textContent = m.desc;
  if ($('modeBadges')) {
    $('modeBadges').innerHTML = m.badges.map((b) => `<span class="badge">${esc(b)}</span>`).join('');
  }
  if ($('ftxFeedTitle')) $('ftxFeedTitle').textContent = state.mode === 'ft4' ? 'FT4 DECODES' : 'FT8 DECODES';
  const wavBtn = $('btnWav');
  if (wavBtn) {
    if (state.mode === 'freedv') {
      wavBtn.disabled = true;
      wavBtn.title = 'WAV decode is not available for FreeDV';
    } else {
      wavBtn.disabled = false;
      wavBtn.title = 'Decode a WAV recording as ' + m.label;
    }
  }
  const feedIds = { ft8: 'ftxFeed', ft4: 'ftxFeed', wspr: 'wsprFeed', sstv: 'sstvLog', ax25: 'ax25Feed', freedv: 'fdvLog' };
  const fid = feedIds[state.mode];
  if (fid) { const el = $(fid); if (el) delete el.dataset.init; }
  const terms = { rtty: 'rttyTerm', cw: 'cwTerm', psk31: 'pskTerm' };
  if (terms[state.mode]) { const el = $(terms[state.mode]); if (el) delete el.dataset.init; }
  updateDialBand();
  syncPresetSelect();
  syncSstvFields();
  syncFreedvFields();
  updateSstvStatus();
  if (state.mode === 'ft8' || state.mode === 'ft4') {
    state.lastBandVersion = -1;
    fetchBand();
    syncFtxTuning();
    updateQsoUI();
  }
}

function adoptMode(mode) {
  if (!mode || !MODES.some((m) => m.id === mode) || state.mode === mode) return;
  state.mode = mode;
  updateModeUI();
  loadLog(mode);
}

async function setMode(mode) {
  if (!MODES.some((m) => m.id === mode) || state.mode === mode) return;
  state.mode = mode;
  updateModeUI();
  try {
    await postCmd({ action: 'set_mode', mode });
  } catch (e) {
    toast(e.message, 'err');
  }
  await loadLog(mode);
}

/* ---------------- logs ---------------- */

function mergeLogs(a, b) {
  const map = new Map();
  for (const e of (a || [])) if (e && e.id != null) map.set(e.id, e);
  for (const e of (b || [])) if (e && e.id != null) map.set(e.id, e);
  const arr = Array.from(map.values());
  arr.sort((x, y) => (x.id || 0) - (y.id || 0));
  return arr.slice(-240);
}

async function loadLog(mode) {
  try {
    const r = await fetch('/api/log?mode=' + encodeURIComponent(mode));
    if (!r.ok) return;
    const arr = await r.json();
    if (!Array.isArray(arr)) return;
    const merged = mergeLogs(state.logs[mode], arr);
    state.logs[mode] = merged;
    if (merged.length) state.lastLogId[mode] = merged[merged.length - 1].id;
    if (state.mode === mode) renderLog(mode);
  } catch (e) { /* ignore */ }
}

function appendLog(mode, entry) {
  if (!mode || !entry || typeof entry !== 'object') return;
  if (!state.logs[mode]) state.logs[mode] = [];
  const arr = state.logs[mode];
  if (entry.id != null && arr.some((e) => e.id === entry.id)) return;
  arr.push(entry);
  if (arr.length > 240) arr.splice(0, arr.length - 240);
  if (entry.id != null) state.lastLogId[mode] = Math.max(state.lastLogId[mode] || 0, entry.id);
  if (mode === state.mode) renderLog(mode);
  checkSelftestLog(mode, entry);
}

function renderLog(mode) {
  if (mode !== state.mode) return;
  if (mode === 'ft8' || mode === 'ft4') renderFtxFeed(mode);
  else if (mode === 'wspr') renderWsprFeed(mode);
  else if (mode === 'rtty' || mode === 'cw' || mode === 'psk31') renderTerminal(mode);
  else if (mode === 'sstv') renderGenericFeed('sstvLog', mode, '▣', 'SSTV log empty', 'Transmit or receive a picture to see image events here. Use <b>Loopback test</b> for an instant self-check.');
  else if (mode === 'ax25') renderAx25Feed(mode);
  else if (mode === 'freedv') renderGenericFeed('fdvLog', mode, '◉', 'Voice log empty', 'Use <b>Transmit test speech</b> or <b>Loopback test</b> to exercise the FreeDV modem.');
}

function kindClass(k) {
  if (k === 2) return 'tx';
  if (k === 7) return 'err';
  if (k === 0) return 'info';
  return 'rx';
}
function kindTag(k) {
  return ({ 0: 'INFO', 1: 'RX', 2: 'TX', 3: 'DEC', 4: 'RX', 5: 'IMG', 6: 'VOX', 7: 'ERR' })[k] || 'LOG';
}
function feedEntryHtml(e) {
  return `<div class="feed-entry ${kindClass(e.kind)}"><span class="fe-time">${esc(e.time)}</span>` +
    `<span class="fe-body"><span class="fe-tag">${kindTag(e.kind)}</span>${esc(e.text)}</span></div>`;
}

function renderGenericFeed(elId, mode, icon, title, sub) {
  const el = $(elId);
  if (!el) return;
  const entries = state.logs[mode] || [];
  if (!entries.length) {
    el.innerHTML = emptyState(icon, title, sub);
    return;
  }
  const wasNear = nearBottom(el) || !el.dataset.init;
  el.innerHTML = entries.map(feedEntryHtml).join('');
  el.dataset.init = '1';
  if (wasNear) el.scrollTop = el.scrollHeight;
}

function extractGridFromText(text) {
  const m = String(text || '').toUpperCase().match(/\b[A-R]{2}\d{2}(?:[A-X]{2})?\b/);
  return m ? m[0] : '';
}
function lookupKey(call, grid) {
  return String(call || '').toUpperCase() + '|' + String(grid || '').toUpperCase();
}
function parseConf(extra) {
  const m = String(extra || '').match(/conf\s+(\d+)%/i);
  return m ? Number(m[1]) : null;
}
async function ensureCallLookup(text, call, grid) {
  if (!call) return null;
  const key = lookupKey(call, grid);
  if (state.callInfo[key]) return state.callInfo[key];
  if (state.lookupPending[key]) return null;
  state.lookupPending[key] = true;
  try {
    const r = await postCmd({ action: 'lookup_call', message: text || '', call: call || '', grid: grid || '' });
    if (r.lookup) state.callInfo[key] = r.lookup;
  } catch (e) { /* ignore lookup failures */ }
  delete state.lookupPending[key];
  if (state.mode === 'ft8' || state.mode === 'ft4') renderFtxFeed(state.mode);
  if (state.selectedCall && state.selectedCall.toUpperCase() === call.toUpperCase()) updateQsoUI();
  return state.callInfo[key] || null;
}
function lookupBadgesHtml(lk, conf) {
  let h = '';
  if (lk) {
    if (lk.new_country) h += '<span class="dec-badge newdxcc">NEW DXCC</span>';
    if (lk.new_grid) h += '<span class="dec-badge newgrid">NEW GRID</span>';
    if (lk.worked_call) h += '<span class="dec-badge worked">WORKED</span>';
    else if (!lk.new_country && !lk.new_grid) h += '<span class="dec-badge newcall">NEW CALL</span>';
  }
  if (conf != null) h += `<span class="dec-badge conf">${conf}%</span>`;
  return h ? `<span class="dec-badges">${h}</span>` : '';
}

function renderFtxFeed(mode) {
  const feed = $('ftxFeed');
  if (!feed) return;
  const entries = state.logs[mode] || [];
  let decodes = 0;
  if (!entries.length) {
    feed.innerHTML = emptyState('≈', 'No decodes yet',
      'Use the internal loopback or select a radio audio input, then click <b>Loopback test</b> to verify the modem instantly. Decoded messages will appear here; click a row to select a station and prepare a reply.');
    if ($('ftxFeedCount')) $('ftxFeedCount').textContent = '0 decodes';
    return;
  }
  const wasNear = nearBottom(feed) || !feed.dataset.init;
  let html = '';
  for (const e of entries) {
    if (e.kind === 3) {
      decodes++;
      const txt = String(e.text || '');
      const mine = state.callsign && txt.toUpperCase().includes(state.callsign.toUpperCase());
      const cq = /^CQ\b/i.test(txt);
      const call = extractTheirCall(txt) || '';
      const grid = extractGridFromText(txt);
      const lk = call ? state.callInfo[lookupKey(call, grid)] : null;
      if (call && !lk && !state.lookupPending[lookupKey(call, grid)]) {
        ensureCallLookup(txt, call, grid);
      }
      const conf = parseConf(e.extra);
      const snrN = Number(e.snr) || 0;
      const snrCls = snrN < -15 ? 'vweak' : (snrN < -8 ? 'weak' : '');
      const snr = (snrN >= 0 ? '+' : '') + snrN.toFixed(0);
      const dt = (Number(e.dt) || 0).toFixed(1);
      const df = (Number(e.df) || 0).toFixed(0);
      let title = `${txt} · SNR ${snr} dB · DT ${dt} s · DF ${df} Hz`;
      if (conf != null) title += ` · confidence ${conf}%`;
      if (lk) {
        title += ` · ${lk.dxcc} · CQ ${lk.cq_zone} · ITU ${lk.itu_zone}`;
        if (lk.distance_km > 0) title += ` · ${Math.round(lk.distance_km)} km ${Math.round(lk.bearing_deg)}°`;
        title += lk.new_country ? ' · NEW DXCC' : '';
        title += lk.new_grid ? ' · NEW GRID' : '';
        title += lk.worked_call ? ' · WORKED' : '';
      }
      const cls = ['decode-row', cq ? 'cq' : '', mine ? 'mine' : '', lk && lk.worked_call ? 'worked' : '',
        lk && lk.new_country ? 'newdxcc' : '', state.selectedMsg === txt ? 'selected' : ''].filter(Boolean).join(' ');
      html += `<div class="${cls}" data-msg="${esc(txt)}" data-call="${esc(call)}" data-grid="${esc(grid)}" data-df="${df}" data-snr="${snr}" title="${esc(title)}">` +
        `<span class="dec-time">${esc(e.time)}</span>` +
        `<span class="dec-snr ${snrCls}">${snr}</span>` +
        `<span class="dec-dt">${dt}</span>` +
        `<span class="dec-df">${df}</span>` +
        `<span class="dec-msg">${esc(txt)}${lookupBadgesHtml(lk, conf)}</span></div>`;
    } else if (e.kind === 2) {
      const df = e.df ? Math.round(Number(e.df)) + 'Hz' : '';
      html += `<div class="decode-row own static" title="Transmitted">` +
        `<span class="dec-time">${esc(e.time)}</span>` +
        `<span class="dec-snr" style="color:#ffb454">TX</span>` +
        `<span class="dec-dt"></span>` +
        `<span class="dec-df">${esc(df)}</span>` +
        `<span class="dec-msg">${esc(e.text)}</span></div>`;
    } else {
      html += feedEntryHtml(e);
    }
  }
  feed.innerHTML = html;
  feed.dataset.init = '1';
  if (wasNear) feed.scrollTop = feed.scrollHeight;
  if ($('ftxFeedCount')) $('ftxFeedCount').textContent = decodes + ' decode' + (decodes === 1 ? '' : 's');
}

function renderWsprFeed(mode) {
  const feed = $('wsprFeed');
  if (!feed) return;
  const entries = state.logs[mode] || [];
  let decodes = 0;
  if (!entries.length) {
    feed.innerHTML = emptyState('◉', 'No WSPR spots yet',
      'WSPR uses 2-minute slots. The 110.6 s signal starts 2 s into each even UTC minute. Click <b>Loopback test</b> for an instant decode.');
    if ($('wsprFeedCount')) $('wsprFeedCount').textContent = '0 spots';
    return;
  }
  const wasNear = nearBottom(feed) || !feed.dataset.init;
  let html = '';
  for (const e of entries) {
    if (e.kind === 3) {
      decodes++;
      const snrN = Number(e.snr) || 0;
      const snrCls = snrN < -22 ? 'vweak' : (snrN < -15 ? 'weak' : '');
      const snr = (snrN >= 0 ? '+' : '') + snrN.toFixed(0);
      const dt = (Number(e.dt) || 0).toFixed(1);
      const df = (Number(e.df) || 0).toFixed(0);
      html += `<div class="decode-row static" title="WSPR spot">` +
        `<span class="dec-time">${esc(e.time)}</span>` +
        `<span class="dec-snr ${snrCls}">${snr}</span>` +
        `<span class="dec-dt">${dt}</span>` +
        `<span class="dec-df">${df}</span>` +
        `<span class="dec-msg">${esc(e.text)}</span></div>`;
    } else if (e.kind === 2) {
      html += `<div class="decode-row own static" title="Transmitted">` +
        `<span class="dec-time">${esc(e.time)}</span>` +
        `<span class="dec-snr" style="color:#ffb454">TX</span>` +
        `<span class="dec-dt"></span>` +
        `<span class="dec-df"></span>` +
        `<span class="dec-msg">${esc(e.text)}</span></div>`;
    } else {
      html += feedEntryHtml(e);
    }
  }
  feed.innerHTML = html;
  feed.dataset.init = '1';
  if (wasNear) feed.scrollTop = feed.scrollHeight;
  if ($('wsprFeedCount')) $('wsprFeedCount').textContent = decodes + ' spot' + (decodes === 1 ? '' : 's');
}

function renderTerminal(mode) {
  const el = $(TERM_IDS[mode]);
  if (!el) return;
  const entries = state.logs[mode] || [];
  if (!entries.length) {
    const icons = { rtty: '⌨', cw: '·−', psk31: '≈' };
    el.innerHTML = `<div class="empty-state"><div class="empty-icon">${icons[mode] || '⌨'}</div>` +
      `<div>${esc(modeLabel(mode))} terminal ready</div>` +
      `<small>Type below and press Enter, or click <b>Loopback test</b> to verify the modem. Decoded text appears here.</small></div>`;
    return;
  }
  const wasNear = nearBottom(el) || !el.dataset.init;
  let html = '';
  for (const e of entries) {
    const cls = kindClass(e.kind);
    const tag = e.kind === 3 ? 'DEC' : (e.kind === 0 ? 'INFO' : (e.kind === 2 ? 'TX' : (e.kind === 7 ? 'ERR' : 'RX')));
    html += `<div class="term-line ${cls}"><span class="term-time">${esc(e.time)}</span>` +
      `<span class="term-badge ${cls}">${tag}</span><span class="term-text">${esc(e.text)}</span></div>`;
  }
  el.innerHTML = html;
  el.dataset.init = '1';
  if (wasNear) el.scrollTop = el.scrollHeight;
}

function renderAx25Feed(mode) {
  const el = $('ax25Feed');
  if (!el) return;
  const entries = state.logs[mode] || [];
  if (!entries.length) {
    el.innerHTML = emptyState('⇄', 'No packets yet',
      'Send a UI frame below or connect APRS software to the built-in KISS TNC on TCP port 8001.');
    return;
  }
  const wasNear = nearBottom(el) || !el.dataset.init;
  let html = '';
  for (const e of entries) {
    if (e.kind === 4 || e.kind === 2) {
      const isTx = e.kind === 2;
      const txt = String(e.text || '');
      const idx = txt.indexOf(':');
      const head = idx >= 0 ? txt.slice(0, idx + 1) : txt;
      const info = idx >= 0 ? txt.slice(idx + 1) : '';
      html += `<div class="feed-entry ${isTx ? 'tx' : 'rx'}"><span class="fe-time">${esc(e.time)}</span>` +
        `<span class="fe-body"><span class="fe-tag">${isTx ? 'TX' : 'RX'}</span>` +
        `<span class="ax-frame"><span class="ax-addr">${esc(head)}</span><span class="ax-info">${esc(info)}</span></span></span></div>`;
    } else {
      html += feedEntryHtml(e);
    }
  }
  el.innerHTML = html;
  el.dataset.init = '1';
  if (wasNear) el.scrollTop = el.scrollHeight;
}

/* ---------------- FT8 / FT4 ---------------- */

function isCallsignToken(t) {
  t = String(t || '').toUpperCase().replace(/\//g, '');
  if (!/^[A-Z0-9]{3,8}$/.test(t)) return false;
  if (!/\d/.test(t)) return false;
  if (/^[A-Z]{2}\d{2}$/.test(t) || /^[A-Z]{2}\d{2}[A-Z]{2}$/.test(t)) return false;
  if (/^(RR73|RRR|73|CQ|DE|TEST|QRZ)$/.test(t)) return false;
  if (/^R[+-]?\d+$/.test(t) || /^[+-]\d+$/.test(t)) return false;
  return true;
}
function extractTheirCall(text) {
  const my = (state.callsign || '').toUpperCase().replace(/\//g, '');
  const tokens = String(text || '').toUpperCase().split(/\s+/).filter(Boolean);
  for (const t of tokens) {
    if (isCallsignToken(t) && t.replace(/\//g, '') !== my) return t;
  }
  return null;
}
function buildReply(text) {
  const my = (state.callsign || 'MM3NR').toUpperCase();
  const raw = String(text || '').toUpperCase().trim();
  const tokens = raw.split(/\s+/).filter(Boolean);
  const their = extractTheirCall(raw);
  if (!their) return null;
  const q = state.qso || {};
  const contest = q.contest && q.contest !== 'none';
  if (/^CQ\b/.test(raw)) {
    if (contest && q.exchange) return their + ' ' + my + ' ' + q.exchange;
    const grid = (state.grid || '').toUpperCase();
    return their + ' ' + my + ' ' + (grid || '-10');
  }
  if (tokens.includes(my)) {
    if (contest) {
      if (tokens.includes('RR73') || tokens.includes('73')) return null;
      if (tokens.includes('R')) return their + ' ' + my + ' RR73';
      return their + ' ' + my + ' R ' + (q.exchange || '1A EMA');
    }
    if (tokens.some((t) => /^R[+-]\d+$/.test(t))) return their + ' ' + my + ' RR73';
    const rep = tokens.find((t) => /^[+-]\d{1,2}$/.test(t));
    if (rep) return their + ' ' + my + ' R' + rep;
    if (raw.includes('RR73')) return their + ' ' + my + ' 73';
    if (/\b73\b/.test(raw)) return null;
  }
  return their + ' ' + my + ' ' + (state.grid || '-10');
}
function updateFtxHint(custom) {
  const el = $('ftxHint');
  if (!el) return;
  if (custom) { el.textContent = custom; return; }
  const inp = $('ftxMessage');
  const msg = inp ? inp.value.trim() : '';
  const tokens = msg.toUpperCase().split(/\s+/).filter(Boolean);
  if (!msg) { el.textContent = 'Enter a standard FT8/FT4 message or choose a preset.'; return; }
  if (/^CQ\b/i.test(msg)) { el.textContent = 'CQ call — e.g. CQ ' + state.callsign + ' ' + state.grid + '. Transmits in the next slot.'; return; }
  if (tokens.length === 2 && tokens.every(isCallsignToken)) { el.textContent = 'Two callsigns — add a grid square, signal report or RR73/73.'; return; }
  if (tokens.length === 1 && isCallsignToken(tokens[0])) { el.textContent = 'Single callsign — add the other station or a report.'; return; }
  if (msg.length <= 13 && !tokens.some(isCallsignToken)) { el.textContent = 'Free text — up to 13 characters.'; return; }
  el.textContent = 'Standard FT8/FT4 message. Click a decode row to build a reply automatically.';
}
function clearPresetActive() {
  document.querySelectorAll('#ftxPresets .preset').forEach((b) => b.classList.remove('active'));
}
function setFtxMessage(msg, preset) {
  const inp = $('ftxMessage');
  if (!inp) return;
  inp.value = msg;
  inp.placeholder = 'CQ ' + state.callsign + ' ' + state.grid;
  clearPresetActive();
  if (preset) {
    const b = document.querySelector(`#ftxPresets .preset[data-preset="${preset}"]`);
    if (b) b.classList.add('active');
  }
  updateFtxHint();
  scheduleFtxValidate();
}
function replyToMessage(text, focus) {
  const reply = buildReply(text);
  if (!reply) {
    toast('No reply needed — the QSO looks complete or no callsign was found.', 'info');
    return;
  }
  state.lastDecode = text;
  state.lastReply = reply;
  setFtxMessage(reply, 'reply');
  updateFtxHint('Reply prepared — click Transmit to send in the next slot.');
  if (focus !== false) {
    const inp = $('ftxMessage');
    if (inp) { inp.focus(); inp.select(); }
  }
}
function handleFtxPreset(preset) {
  const my = state.callsign;
  if (preset === 'cq') { setFtxMessage('CQ ' + my + ' ' + state.grid, 'cq'); return; }
  if (preset === 'free') {
    const inp = $('ftxMessage');
    inp.value = '';
    inp.placeholder = 'Free text (max 13 chars)';
    clearPresetActive();
    const b = document.querySelector('#ftxPresets .preset[data-preset="free"]');
    if (b) b.classList.add('active');
    updateFtxHint('Free text — up to 13 characters.');
    inp.focus();
    return;
  }
  const their = extractTheirCall(state.lastDecode || '');
  if (!their) {
    toast('Click a decoded row first to select the other station.', 'info');
    return;
  }
  if (preset === 'reply') { replyToMessage(state.lastDecode, true); return; }
  if (preset === 'report') { setFtxMessage(their + ' ' + my + ' -10', 'report'); return; }
  if (preset === 'rr73') { setFtxMessage(their + ' ' + my + ' RR73', 'rr73'); return; }
  if (preset === '73') { setFtxMessage(their + ' ' + my + ' 73', '73'); return; }
}

async function transmitFtx() {
  const msg = ($('ftxMessage') ? $('ftxMessage').value : '').trim();
  if (!msg) { toast('Enter a message to transmit.', 'err'); return; }
  const freq = Number($('ftxFreq').value) || 1000;
  try {
    const r = await postCmd({ action: 'ftx_tx', message: msg, freq });
    const delay = Number(r.delay_s) || 0;
    toast(modeLabel(state.mode) + ' queued — starts in ' + delay.toFixed(1) + ' s', 'ok');
  } catch (e) {
    toast(e.message, 'err');
  }
}

function selectFtxDecode(text, df, snr) {
  const raw = String(text || '');
  if (!raw) return;
  state.selectedMsg = raw;
  state.lastDecode = raw;
  state.selectedDf = Number(df) || 0;
  const call = extractTheirCall(raw) || '';
  const grid = extractGridFromText(raw);
  state.selectedCall = call;
  state.selectedGrid = grid;
  if (call && !state.callInfo[lookupKey(call, grid)]) ensureCallLookup(raw, call, grid);
  const reply = buildReply(raw);
  if (reply) {
    state.lastReply = reply;
    setFtxMessage(reply, 'reply');
    updateFtxHint(call
      ? 'Selected ' + call + (grid ? ' (' + grid + ')' : '') + ' — click Answer CQ to start the QSO.'
      : 'Reply prepared — click Answer CQ or Transmit.');
  } else {
    updateFtxHint(call ? 'Selected ' + call + ' — the QSO looks complete or no reply is needed.' : 'Selected decode.');
  }
  if (state.mode === 'ft8' || state.mode === 'ft4') renderFtxFeed(state.mode);
  updateQsoUI();
}

function syncQsoFields() {
  const q = state.qso || {};
  const chk = (id, v) => { const el = $(id); if (el && document.activeElement !== el) el.checked = !!v; };
  chk('qsoAuto', q.auto);
  chk('qsoReview', q.review);
  chk('qsoStop73', q.stop_on_73);
  setIfNotFocused('qsoRetry', Number(q.retry_limit) || 4);
  setIfNotFocused('qsoReport', Number.isFinite(Number(q.report)) ? Number(q.report) : -10);
  const c = $('ftxContest');
  if (c && document.activeElement !== c) {
    const v = q.contest || 'none';
    if (Array.from(c.options).some((o) => o.value === v)) c.value = v;
  }
  setIfNotFocused('ftxExchange', q.exchange || '');
}

function syncFtxTuning() {
  const f = state.ftx || {};
  setIfNotFocused('ftxIter', Number(f.iterations) || 25);
  setIfNotFocused('ftxCands', Number(f.candidates) || 140);
  setIfNotFocused('ftxMinScore', Number.isFinite(Number(f.min_score)) ? Number(f.min_score) : 10);
  const rb = $('ftxRedecode');
  if (rb) rb.disabled = !f.last_slot_valid;
}

async function postQsoConfig() {
  const body = {
    action: 'qso_config',
    auto: !!($('qsoAuto') && $('qsoAuto').checked),
    review: !!($('qsoReview') && $('qsoReview').checked),
    retry_limit: Number($('qsoRetry') ? $('qsoRetry').value : 4) || 4,
    stop_on_73: !!($('qsoStop73') && $('qsoStop73').checked),
    contest: $('ftxContest') ? $('ftxContest').value : 'none',
    exchange: ($('ftxExchange') ? $('ftxExchange').value : '').trim(),
    report: Number($('qsoReport') ? $('qsoReport').value : -10)
  };
  if (!Number.isFinite(body.report)) body.report = -10;
  state.qsoConfigChain = (state.qsoConfigChain || Promise.resolve()).then(async () => {
    try {
      const r = await postCmd(body);
      state.qso = Object.assign({}, state.qso, {
        auto: r.auto ? 1 : 0, review: r.review ? 1 : 0, retry_limit: r.retry_limit,
        stop_on_73: r.stop_on_73 ? 1 : 0, contest: r.contest, exchange: r.exchange, report: r.report
      });
      updateQsoUI();
    } catch (e) { toast(e.message, 'err'); }
  });
  return state.qsoConfigChain;
}

function updateQsoUI() {
  const q = state.qso || {};
  const stage = q.stage || 'idle';
  if ($('qsoState')) $('qsoState').textContent = q.stage_label || 'No QSO in progress';
  const badge = $('qsoBadge');
  if (badge) {
    const map = { idle: 'IDLE', calling_cq: 'CQ', sent_reply: 'GRID', sent_report: 'REPORT', sent_rreport: 'R-RPT', sent_rr73: 'RR73', complete: 'LOGGED' };
    badge.textContent = map[stage] || 'IDLE';
    badge.classList.toggle('active', !!q.active && stage !== 'complete' && stage !== 'idle');
    badge.classList.toggle('complete', stage === 'complete');
  }
  if ($('qsoSub')) {
    if (stage === 'complete') $('qsoSub').textContent = 'Logged' + (q.completed_utc ? ' at ' + q.completed_utc : '') + ' — call CQ or select a CQ to start another.';
    else if (!q.active) $('qsoSub').textContent = 'Select a CQ row or call CQ to start';
    else if (q.their_call) $('qsoSub').textContent = 'Working ' + q.their_call + (q.band ? ' on ' + q.band : '') + ' · ' + (q.auto ? 'auto-sequencer on' : 'manual TX');
    else $('qsoSub').textContent = 'Calling CQ on ' + (q.band || 'this band') + ' · ' + (q.auto ? 'auto-sequencer on' : 'manual TX');
  }
  const prog = Number(q.progress) || 0;
  document.querySelectorAll('#qsoProgress .qso-step').forEach((el) => {
    const n = Number(el.dataset.step);
    el.classList.toggle('done', n < prog || (prog >= 6 && n <= 6));
    el.classList.toggle('active', n === prog && prog > 0 && prog < 6);
  });
  const stEl = $('qsoStation');
  if (stEl) {
    const show = !!q.their_call;
    stEl.hidden = !show;
    if (show) {
      if ($('qsoTheirCall')) $('qsoTheirCall').textContent = q.their_call;
      if ($('qsoTheirGrid')) $('qsoTheirGrid').textContent = q.their_grid ? ' · ' + q.their_grid : '';
      let bh = '';
      if (q.new_country) bh += '<span class="dec-badge newdxcc">NEW DXCC</span>';
      if (q.new_grid) bh += '<span class="dec-badge newgrid">NEW GRID</span>';
      if (q.their_worked) bh += '<span class="dec-badge worked">WORKED</span>';
      else if (!q.new_country && !q.new_grid) bh += '<span class="dec-badge newcall">NEW CALL</span>';
      if ($('qsoTheirBadges')) $('qsoTheirBadges').innerHTML = bh ? `<span class="dec-badges">${bh}</span>` : '';
      const parts = [];
      if (q.their_dxcc) parts.push(q.their_dxcc);
      if (q.their_cq_zone) parts.push('CQ ' + q.their_cq_zone);
      if (q.their_itu_zone) parts.push('ITU ' + q.their_itu_zone);
      if (Number(q.distance_km) > 0) parts.push(Math.round(Number(q.distance_km)) + ' km ' + Math.round(Number(q.bearing_deg) || 0) + '°');
      if (q.their_report_valid) parts.push('rcvd ' + (Number(q.their_report) >= 0 ? '+' : '') + Number(q.their_report).toFixed(0) + ' dB');
      if ($('qsoTheirInfo')) $('qsoTheirInfo').textContent = parts.join(' · ') || '—';
    }
  }
  const next = $('qsoNext');
  if (next) {
    if (q.pending && q.pending_msg) next.textContent = 'Next: ' + q.pending_msg + ' @ ' + Math.round(Number(q.pending_freq) || Number(q.tx_freq) || 1000) + ' Hz';
    else if (q.retry_exhausted) next.textContent = 'Retry limit reached — approve to send once more or stop the QSO.';
    else if (q.auto_block) next.textContent = 'Auto-sequencer: ' + q.auto_block;
    else if (q.active && stage !== 'complete') next.textContent = 'Last TX: ' + (q.last_tx || '—') + ' · attempts ' + (Number(q.retry_count) || 0) + '/' + (Number(q.retry_limit) || 4) + ' · ' + (q.auto ? (q.review ? 'auto (review)' : 'auto') : 'manual');
    else if (stage === 'complete') next.textContent = 'QSO complete — logged to ADIF.';
    else next.textContent = 'Next: —';
  }
  const pend = $('qsoPending');
  if (pend) {
    const show = !!(q.pending && q.pending_msg);
    pend.hidden = !show;
    if (show && $('qsoPendingMsg')) $('qsoPendingMsg').textContent = q.pending_msg + ' · ' + Math.round(Number(q.pending_freq) || Number(q.tx_freq) || 1000) + ' Hz';
  }
  const meta = $('qsoMeta');
  if (meta) {
    meta.textContent = 'Log: ' + (Number(q.log_count) || 0) + ' QSO' + ((Number(q.log_count) || 0) === 1 ? '' : 's') +
      ' · ' + (Number(q.worked_calls) || 0) + ' calls · ' + (Number(q.worked_grids) || 0) + ' grids · ' + (Number(q.worked_countries) || 0) + ' countries';
    if (q.adif_path) meta.title = 'ADIF file: ' + q.adif_path;
  }
  const link = $('qsoAdifLink');
  if (link && q.adif_path) link.title = 'Download ADIF from ' + q.adif_path;
  const errEl = $('qsoError');
  if (errEl) {
    const msg = q.last_error || (q.retry_exhausted ? '' : q.auto_block) || '';
    errEl.hidden = !msg;
    if (msg) errEl.textContent = msg;
  }
  syncQsoFields();
  if (q.pending && q.pending_msg) {
    if (document.activeElement !== $('ftxMessage') && state.lastPendingFilled !== q.pending_msg) {
      const inp = $('ftxMessage');
      if (inp) {
        inp.value = q.pending_msg;
        clearPresetActive();
        updateFtxHint('Auto-sequencer next message — review, approve or edit before TX.');
        scheduleFtxValidate();
      }
      state.lastPendingFilled = q.pending_msg;
    }
  } else {
    state.lastPendingFilled = '';
  }
  const lv = Number(q.log_version) || 0;
  if (state.lastQsoLogVersion < 0) state.lastQsoLogVersion = lv;
  else if (lv > state.lastQsoLogVersion) {
    state.lastQsoLogVersion = lv;
    state.callInfo = {};
    state.lookupPending = {};
    if (state.mode === 'ft8' || state.mode === 'ft4') renderFtxFeed(state.mode);
    const rec = Array.isArray(q.recent) && q.recent.length ? q.recent[q.recent.length - 1] : null;
    if (rec) toast('QSO logged: ' + rec.call + (rec.grid ? ' ' + rec.grid : '') + ' · ' + rec.mode + ' ' + rec.band, 'ok', 5000);
  }
  const bv = Number(q.band_version) || 0;
  if (bv !== state.lastBandVersion) {
    state.lastBandVersion = bv;
    fetchBand();
  }
}

async function fetchBand() {
  if (state.mode !== 'ft8' && state.mode !== 'ft4') return;
  if (state.bandFetching) { state.bandPending = true; return; }
  state.bandFetching = true;
  try {
    const r = await fetch('/api/band');
    if (r.ok) {
      const b = await r.json();
      if (b && typeof b === 'object') { state.band = b; renderBand(); }
    }
  } catch (e) { /* ignore */ }
  state.bandFetching = false;
  if (state.bandPending) { state.bandPending = false; fetchBand(); }
}

function renderBand() {
  const body = $('bandBody');
  if (!body) return;
  const b = state.band;
  if (!b || !Array.isArray(b.groups) || !b.groups.length) {
    body.innerHTML = '<tr><td colspan="5" class="band-empty">No decodes yet — band activity appears here after the first slot.</td></tr>';
    if ($('bandSub')) $('bandSub').textContent = '0 stations';
    if ($('bandSlots')) $('bandSlots').textContent = 'Slot history: —';
    return;
  }
  let total = 0;
  let html = '';
  for (const g of b.groups) {
    total += Number(g.count) || 0;
    const calls = (g.calls || []).join(', ');
    const snr = Number(g.best_snr) || 0;
    html += `<tr><td title="${esc(g.dxcc)}">${esc(g.dxcc)}</td><td>${esc(g.grid || '—')}</td>` +
      `<td title="${esc(calls)}">${esc(calls)}</td><td>${snr >= 0 ? '+' : ''}${snr.toFixed(0)}</td><td>${esc(g.last_utc || '')}</td></tr>`;
  }
  body.innerHTML = html;
  if ($('bandSub')) {
    $('bandSub').textContent = total + ' spot' + (total === 1 ? '' : 's') + ' · ' + b.groups.length + ' group' + (b.groups.length === 1 ? '' : 's');
  }
  const slotText = (b.slots || []).map((s) => `${s.utc} ${(s.calls || []).join(' ')}`).join(' · ');
  if ($('bandSlots')) {
    $('bandSlots').textContent = 'Slot history: ' + (slotText || '—');
    $('bandSlots').title = slotText;
  }
}

function scheduleFtxValidate() {
  if (state.validatorTimer) clearTimeout(state.validatorTimer);
  state.validatorTimer = setTimeout(validateFtxMessage, 250);
}

function renderValidator(v) {
  const el = $('ftxValidator');
  if (!el) return;
  if (!v) {
    el.textContent = 'Type a message to validate tokens.';
    return;
  }
  let h = `<div class="vtype">${v.ok ? '✓' : '✗'} ${esc(v.type || 'Message')}</div>`;
  if (Array.isArray(v.tokens)) {
    h += v.tokens.map((t) => `<span class="vtok"><b>${esc(t.text)}</b> <span>${esc(t.explain || t.kind || '')}</span></span>`).join('');
  }
  if (!v.ok && v.error) h += `<div class="verr">${esc(v.error)}</div>`;
  el.innerHTML = h;
}

async function validateFtxMessage() {
  const msg = ($('ftxMessage') ? $('ftxMessage').value : '').trim();
  if (!msg) { renderValidator(null); return; }
  try {
    const r = await postCmd({ action: 'ftx_validate', message: msg });
    renderValidator(r.validation || null);
  } catch (e) {
    renderValidator({ ok: false, type: 'Message', error: e.message, tokens: [] });
  }
}

async function callCq() {
  const freq = clamp(Math.round(Number($('ftxFreq').value) || 1000), 200, 2800);
  try {
    await postCmd({ action: 'qso_call_cq', freq });
    toast('Calling CQ at ' + freq + ' Hz', 'ok');
  } catch (e) { toast(e.message, 'err'); }
}

async function answerSelectedCq() {
  const msg = state.selectedMsg || state.lastDecode;
  if (!msg) { toast('Click a decoded CQ row first, or use Call CQ.', 'info'); return; }
  const call = state.selectedCall || extractTheirCall(msg) || '';
  const grid = state.selectedGrid || extractGridFromText(msg) || '';
  let freq = Number($('ftxFreq').value) || 1000;
  if (state.selectedDf) {
    freq = clamp(Math.round(state.selectedDf), 200, 2800);
    if ($('ftxFreq')) $('ftxFreq').value = String(freq);
  }
  try {
    await postCmd({ action: 'qso_answer_cq', message: msg, call, grid, freq });
    toast('Answering ' + (call || 'station') + ' at ' + freq + ' Hz', 'ok');
  } catch (e) { toast(e.message, 'err'); }
}

async function approveQso() {
  try {
    await postCmd({ action: 'qso_approve' });
    toast('Approved — queued for next slot', 'ok');
  } catch (e) { toast(e.message, 'err'); }
}

async function stopQso() {
  try {
    await postCmd({ action: 'qso_stop' });
    toast('QSO stopped', 'info');
  } catch (e) { toast(e.message, 'err'); }
}

async function applyFtxTuning(redecode) {
  const body = {
    action: redecode ? 'ftx_redecode' : 'ftx_config',
    iterations: Number($('ftxIter') ? $('ftxIter').value : 25) || 25,
    candidates: Number($('ftxCands') ? $('ftxCands').value : 140) || 140,
    min_score: Number($('ftxMinScore') ? $('ftxMinScore').value : 10) || 0
  };
  try {
    const r = await postCmd(body);
    if (redecode) toast(r.info || ('Re-decoded last slot: ' + (r.count || 0)), 'info', 4500);
    else toast('Decode tuning applied', 'ok');
    state.ftx = {
      iterations: Number(r.iterations) || body.iterations,
      candidates: Number(r.candidates) || body.candidates,
      min_score: r.min_score != null ? Number(r.min_score) : body.min_score,
      last_slot_valid: state.ftx.last_slot_valid
    };
    syncFtxTuning();
  } catch (e) { toast(e.message, 'err'); }
}

function buildFtxTemplate(kind) {
  const q = state.qso || {};
  const c = q.contest || ($('ftxContest') ? $('ftxContest').value : 'none') || 'none';
  const my = (state.callsign || '').toUpperCase();
  const grid = (state.grid || '').toUpperCase();
  const ex = ($('ftxExchange') ? $('ftxExchange').value : '').trim().toUpperCase();
  if (kind === 'cq') {
    if (c === 'fd') return 'CQ FD ' + my + ' ' + grid;
    if (c === 'ru') return 'CQ RU ' + my + ' ' + grid;
    if (c === 'test') return 'CQ TEST ' + my + ' ' + grid;
    return 'CQ ' + my + ' ' + grid;
  }
  const their = extractTheirCall(state.selectedMsg || state.lastDecode || '') || '';
  if (!their) { toast('Click a decoded row first to select the other station.', 'info'); return null; }
  if (kind === 'free') {
    const txt = (ex || (c === 'fd' ? 'R 1A EMA' : (c === 'ru' ? 'R 579 MA' : 'R 1A EMA'))).toUpperCase();
    return txt.slice(0, 13);
  }
  if (kind === 'exchange') {
    if (c === 'none') return their + ' ' + my + ' ' + (grid || '-10');
    return their + ' ' + my + ' ' + (ex || (c === 'fd' ? '1A EMA' : '579 MA'));
  }
  if (c === 'none') {
    const r = Number(q.report) || -10;
    const rep = r >= 0 ? ('+' + String(Math.abs(r)).padStart(2, '0')) : ('-' + String(Math.abs(r)).padStart(2, '0'));
    return their + ' ' + my + ' R' + rep;
  }
  return their + ' ' + my + ' R ' + (ex || (c === 'fd' ? '1A EMA' : '579 MA'));
}

/* ---------------- WSPR ---------------- */

function buildWsprDbm() {
  const sel = $('wsprDbm');
  if (!sel) return;
  sel.innerHTML = '';
  const vals = [0, 3, 7, 10, 13, 17, 20, 23, 27, 30, 33, 37, 40, 43, 47, 50, 53, 57, 60];
  for (const v of vals) {
    const o = document.createElement('option');
    o.value = String(v);
    o.textContent = v + ' dBm' + (v === 30 ? ' (1 W)' : (v === 37 ? ' (5 W)' : ''));
    sel.appendChild(o);
  }
  sel.value = '30';
}

async function transmitWspr() {
  const call = ($('wsprCall').value || '').trim().toUpperCase();
  const grid = ($('wsprGrid').value || '').trim().toUpperCase();
  const dbm = Number($('wsprDbm').value) || 30;
  if (!call || !grid) { toast('Enter a WSPR callsign and locator.', 'err'); return; }
  try {
    const r = await postCmd({ action: 'wspr_tx', callsign: call, grid, dbm });
    const delay = Number(r.delay_s) || 0;
    toast('WSPR queued — starts in ' + delay.toFixed(0) + ' s', 'ok');
  } catch (e) {
    toast(e.message, 'err');
  }
}

/* ---------------- RTTY / CW / PSK31 ---------------- */

function macroText(text) {
  return String(text || '').replace(/\{CALL\}/g, state.callsign).replace(/\{GRID\}/g, state.grid);
}
async function sendRtty(text) {
  text = String(text || '');
  if (!text.trim()) return false;
  try {
    await postCmd({
      action: 'rtty_tx', text,
      baud: parseFloat($('rttyBaud').value) || 45.45,
      shift: parseFloat($('rttyShift').value) || 170,
      mark: Number($('rttyMark').value) || 2125,
      reverse: !!$('rttyReverse').checked
    });
    return true;
  } catch (e) { toast(e.message, 'err'); return false; }
}
async function sendCw(text) {
  text = String(text || '');
  if (!text.trim()) return false;
  try {
    await postCmd({
      action: 'cw_tx', text,
      wpm: Number($('cwWpm').value) || 25,
      tone: Number($('cwTone').value) || 700
    });
    return true;
  } catch (e) { toast(e.message, 'err'); return false; }
}
async function sendPsk(text) {
  text = String(text || '');
  if (!text.trim()) return false;
  try {
    await postCmd({ action: 'psk31_tx', text, tone: Number($('pskTone').value) || 1000 });
    return true;
  } catch (e) { toast(e.message, 'err'); return false; }
}

/* ---------------- SSTV ---------------- */

let sstvFetching = false;
async function loadSstvImage() {
  if (sstvFetching) { state.sstvReload = true; return; }
  sstvFetching = true;
  try {
    const r = await fetch('/api/sstv/image?t=' + Date.now());
    if (!r.ok) return;
    const w = Number(r.headers.get('X-Width')) || 0;
    const h = Number(r.headers.get('X-Height')) || 0;
    const ver = Number(r.headers.get('X-Version')) || 0;
    const mode = r.headers.get('X-Mode') || '';
    const buf = await r.arrayBuffer();
    if (!w || !h || buf.byteLength !== w * h * 3) return;
    const canvas = $('sstvCanvas');
    canvas.width = w;
    canvas.height = h;
    const ctx = canvas.getContext('2d');
    const img = ctx.createImageData(w, h);
    const src = new Uint8Array(buf);
    for (let i = 0, j = 0; i < src.length; i += 3, j += 4) {
      img.data[j] = src[i];
      img.data[j + 1] = src[i + 1];
      img.data[j + 2] = src[i + 2];
      img.data[j + 3] = 255;
    }
    ctx.putImageData(img, 0, 0);
    const stage = canvas.closest('.sstv-stage');
    if (stage) stage.classList.add('has-image');
    state.sstvHasImage = true;
    state.sstvVersion = ver;
    state.sstvPreviewName = '';
    state.sstv.width = w;
    state.sstv.height = h;
    if (mode) state.sstv.mode = mode;
    syncSstvFields();
    updateSstvStatus();
  } catch (e) { /* ignore */ } finally {
    sstvFetching = false;
    if (state.sstvReload) {
      state.sstvReload = false;
      loadSstvImage();
    }
  }
}

function drawImageToSstvCanvas(img, w, h, previewName) {
  const off = document.createElement('canvas');
  off.width = w;
  off.height = h;
  const g = off.getContext('2d');
  g.fillStyle = '#000';
  g.fillRect(0, 0, w, h);
  const s = Math.min(w / img.width, h / img.height);
  const dw = Math.max(1, Math.round(img.width * s));
  const dh = Math.max(1, Math.round(img.height * s));
  g.drawImage(img, Math.round((w - dw) / 2), Math.round((h - dh) / 2), dw, dh);
  const data = g.getImageData(0, 0, w, h).data;
  const rgb = new Uint8Array(w * h * 3);
  for (let i = 0, j = 0; i < data.length; i += 4, j += 3) {
    rgb[j] = data[i];
    rgb[j + 1] = data[i + 1];
    rgb[j + 2] = data[i + 2];
  }
  const vc = $('sstvCanvas');
  vc.width = w;
  vc.height = h;
  vc.getContext('2d').drawImage(off, 0, 0);
  const stage = vc.closest('.sstv-stage');
  if (stage) stage.classList.add('has-image');
  state.sstvUpload = { w, h, rgb };
  state.sstvHasImage = true;
  state.sstvPreviewName = previewName || '';
  state.sstv.width = w;
  state.sstv.height = h;
  updateSstvStatus();
}

function handleSstvFile(file) {
  if (!file) return;
  const mode = $('sstvMode').value || state.sstv.mode || 'martin_m1';
  const dims = SSTV_DIMS[mode] || [320, 256];
  const url = URL.createObjectURL(file);
  const img = new Image();
  img.onload = () => {
    URL.revokeObjectURL(url);
    drawImageToSstvCanvas(img, dims[0], dims[1], file.name + ' · ' + dims[0] + '×' + dims[1]);
  };
  img.onerror = () => {
    URL.revokeObjectURL(url);
    toast('Could not load that image file.', 'err');
  };
  img.src = url;
}

function getSstvSource() {
  if (state.sstvUpload && state.sstvUpload.rgb) return state.sstvUpload;
  if (state.sstvHasImage) {
    const vc = $('sstvCanvas');
    const w = vc.width, h = vc.height;
    if (!w || !h) return null;
    const data = vc.getContext('2d').getImageData(0, 0, w, h).data;
    const rgb = new Uint8Array(w * h * 3);
    for (let i = 0, j = 0; i < data.length; i += 4, j += 3) {
      rgb[j] = data[i];
      rgb[j + 1] = data[i + 1];
      rgb[j + 2] = data[i + 2];
    }
    return { w, h, rgb };
  }
  return null;
}

function startSstvTx(mode, duration) {
  state.sstvTx = { start: Date.now() / 1000, duration: duration || SSTV_DUR[mode] || 100, mode };
  state.sstvPreviewName = '';
}

async function sstvTransmit() {
  const mode = $('sstvMode').value || state.sstv.mode || 'martin_m1';
  const src = getSstvSource();
  if (!src) { toast('Choose an image or run a test pattern first.', 'err'); return; }
  try {
    const q = '?mode=' + encodeURIComponent(mode) + '&w=' + src.w + '&h=' + src.h;
    const r = await postRaw('/api/sstv/tx' + q, src.rgb, 'application/octet-stream');
    const dur = Number(r.duration_s) || SSTV_DUR[mode] || 100;
    startSstvTx(mode, dur);
    toast('Transmitting ' + (SSTV_LABELS[mode] || mode) + ' — ' + dur.toFixed(0) + ' s', 'ok');
  } catch (e) {
    toast(e.message, 'err');
  }
}

async function sstvTestPattern() {
  const mode = $('sstvMode').value || state.sstv.mode || 'martin_m1';
  try {
    await postCmd({ action: 'sstv_test_tx', mode });
    startSstvTx(mode, SSTV_DUR[mode] || 100);
    toast('Test pattern queued — ' + (SSTV_LABELS[mode] || mode), 'ok');
  } catch (e) {
    toast(e.message, 'err');
  }
}

function sstvSavePng() {
  if (!state.sstvHasImage) { toast('No SSTV image to save yet.', 'info'); return; }
  const vc = $('sstvCanvas');
  vc.toBlob((blob) => {
    if (!blob) { toast('Could not encode PNG.', 'err'); return; }
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = 'signaldeck_sstv_' + Date.now() + '.png';
    document.body.appendChild(a);
    a.click();
    setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 1000);
  }, 'image/png');
}

/* ---------------- AX.25 ---------------- */

async function sendAx25() {
  const src = ($('axSrc').value || '').trim().toUpperCase();
  const dst = ($('axDst').value || '').trim().toUpperCase();
  const info = $('axInfo').value || '';
  if (!src || !dst) { toast('Source and destination callsigns are required.', 'err'); return; }
  if (!info) { toast('Enter an information field.', 'err'); return; }
  try {
    await postCmd({
      action: 'ax25_tx',
      src,
      src_ssid: clamp(parseInt($('axSrcSsid').value, 10) || 0, 0, 15),
      dst,
      dst_ssid: clamp(parseInt($('axDstSsid').value, 10) || 0, 0, 15),
      digis: ($('axDigis').value || '').trim().toUpperCase(),
      info
    });
    toast('AX.25 frame queued', 'ok');
  } catch (e) {
    toast(e.message, 'err');
  }
}

/* ---------------- FreeDV ---------------- */

async function fdvSetMode() {
  const val = $('fdvMode').value;
  try {
    await postCmd({ action: 'freedv_mode', mode: val });
    state.freedv.mode_id = FDV_IDS[val] != null ? FDV_IDS[val] : 0;
    state.freedv.mode_name = FDV_LABELS[val] || 'FreeDV 1600';
    state.pttOn = false;
    syncFreedvFields();
    toast('FreeDV mode: ' + state.freedv.mode_name, 'info');
  } catch (e) {
    toast(e.message, 'err');
  }
}

async function fdvTogglePtt() {
  const wantOn = !state.pttOn;
  const val = $('fdvMode').value || '1600';
  const id = FDV_IDS[val] != null ? FDV_IDS[val] : 0;
  if (wantOn && state.audio.in_dev === -2) {
    try { await postCmd({ action: 'freedv_ptt', on: true, mode: id }); } catch (e) { toast(e.message, 'err'); }
    toast('PTT needs a microphone input. Select one in Settings, or use Transmit test speech in loopback.', 'err', 5200);
    return;
  }
  try {
    await postCmd({ action: 'freedv_ptt', on: wantOn, mode: id });
    state.pttOn = wantOn;
    if ($('btnFdvPtt')) $('btnFdvPtt').classList.toggle('on', wantOn);
  } catch (e) {
    toast(e.message, 'err');
  }
}

async function fdvTestSpeech() {
  try {
    await postCmd({ action: 'freedv_test_tx' });
    toast('Transmitting 5 s FreeDV test speech', 'ok');
  } catch (e) {
    toast(e.message, 'err');
  }
}

async function fdvStop() {
  try {
    await postCmd({ action: 'freedv_abort' });
    state.pttOn = false;
    if ($('btnFdvPtt')) $('btnFdvPtt').classList.remove('on');
    toast('FreeDV transmit stopped', 'info');
  } catch (e) {
    toast(e.message, 'err');
  }
}

async function fdvDownloadWav() {
  try {
    const r = await fetch('/api/rx_wav?t=' + Date.now());
    if (!r.ok) {
      toast('No decoded speech yet — run test speech or the loopback test first.', 'info');
      return;
    }
    const blob = await r.blob();
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = 'signaldeck_rx.wav';
    document.body.appendChild(a);
    a.click();
    setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 1000);
    toast('Decoded speech WAV downloaded', 'ok');
  } catch (e) {
    toast('Could not download decoded WAV.', 'err');
  }
}

/* ---------------- audio / station settings ---------------- */

async function saveStation(partial) {
  const call = String(partial.callsign != null ? partial.callsign : state.callsign).trim().toUpperCase();
  const grid = String(partial.grid != null ? partial.grid : state.grid).trim().toUpperCase();
  const dial = partial.dial != null ? Number(partial.dial) : state.dial;
  if (!call) { toast('Callsign cannot be empty.', 'err'); syncStationFields(); return false; }
  if (!isFinite(dial) || dial <= 0.1) { toast('Enter a valid dial frequency in MHz.', 'err'); syncStationFields(); return false; }
  try {
    await postCmd({ action: 'set_station', callsign: call, grid, dial });
  } catch (e) {
    toast(e.message, 'err');
    return false;
  }
  const oldCall = state.callsign, oldGrid = state.grid;
  state.callsign = call;
  state.grid = grid;
  state.dial = dial;
  syncStationFields();
  if (oldCall !== call || oldGrid !== grid) {
    const inp = $('ftxMessage');
    if (inp) {
      const v = inp.value.trim();
      if (v === '' || v === ('CQ ' + oldCall + ' ' + oldGrid)) {
        inp.value = 'CQ ' + call + ' ' + grid;
        clearPresetActive();
        updateFtxHint();
      }
    }
  }
  return true;
}

async function applyAudioFromSidebar() {
  const inp = Number($('selInput').value);
  const outp = Number($('selOutput').value);
  const noise = Number(state.audio.loop_noise) || 0;
  try {
    await postCmd({ action: 'set_audio', input: inp, output: outp, noise });
  } catch (e) {
    toast(e.message, 'err');
    return;
  }
  state.audio.in_dev = inp;
  state.audio.out_dev = outp;
  syncAudioFields();
  updateChrome();
}

function openSettings() {
  syncStationFields();
  syncAudioFields();
  syncRigFields(true);
  const modal = $('settingsModal');
  if (modal) modal.hidden = false;
}
function closeSettings() {
  const modal = $('settingsModal');
  if (modal) modal.hidden = true;
}

async function saveSettings() {
  const call = ($('setCall').value || '').trim().toUpperCase();
  const grid = ($('setGrid').value || '').trim().toUpperCase();
  const dial = parseFloat($('setDial').value);
  if (!call) { toast('Callsign is required.', 'err'); return; }
  if (!isFinite(dial) || dial <= 0.1) { toast('Enter a valid dial frequency in MHz.', 'err'); return; }
  const ok = await saveStation({ callsign: call, grid, dial });
  if (!ok) return;
  const inp = Number($('setInput').value);
  const outp = Number($('setOutput').value);
  const noise = (Number($('setNoise').value) || 0) / 100;
  try {
    await postCmd({ action: 'set_audio', input: inp, output: outp, noise });
  } catch (e) {
    toast(e.message, 'err');
    return;
  }
  state.audio.in_dev = inp;
  state.audio.out_dev = outp;
  state.audio.loop_noise = noise;
  syncAudioFields();

  const rigPayload = {
    action: 'rig_configure',
    enabled: $('setRigEnabled').checked,
    host: ($('setRigHost').value || '127.0.0.1').trim(),
    port: clamp(parseInt($('setRigPort').value, 10) || 4532, 1, 65535),
    split: $('setRigSplit').checked,
    split_offset_khz: Number($('setSplitOffset').value) || 0,
    ptt_mode: $('setPttMode').value,
    ptt_port: ($('setPttPort').value || '').trim().toUpperCase(),
    ptt_invert: $('setPttInvert').checked,
    ptt_tail_ms: clamp(parseInt($('setPttTail').value, 10) || 0, 0, 2000)
  };
  const watchdog = clamp(parseInt($('setWatchdog').value, 10) || 180, 10, 600);
  const requireArm = $('setRequireArm').checked;
  try {
    await postCmd(rigPayload);
    await postCmd({ action: 'set_tx_safety', require_arm: requireArm, watchdog_s: watchdog });
  } catch (e) {
    toast(e.message, 'err');
    return;
  }
  Object.assign(state.rig, {
    enabled: rigPayload.enabled ? 1 : 0,
    host: rigPayload.host,
    port: rigPayload.port,
    split: rigPayload.split ? 1 : 0,
    split_offset_khz: rigPayload.split_offset_khz,
    ptt_mode: rigPayload.ptt_mode,
    ptt_port: rigPayload.ptt_port,
    ptt_invert: rigPayload.ptt_invert ? 1 : 0,
    ptt_tail_ms: rigPayload.ptt_tail_ms,
    connected: rigPayload.enabled ? state.rig.connected : 0,
    hw_ready: rigPayload.ptt_mode === 'serial_dtr' || rigPayload.ptt_mode === 'serial_rts' || rigPayload.ptt_mode === 'cm108' ? state.rig.hw_ready : 0
  });
  state.safety.require_arm = requireArm ? 1 : 0;
  state.safety.watchdog_s = watchdog;
  syncRigFields(true);
  closeSettings();
  updateChrome();
  toast('Settings saved', 'ok');
}

async function testRigConnection() {
  const btn = $('btnRigTest');
  const host = ($('setRigHost').value || '127.0.0.1').trim();
  const port = clamp(parseInt($('setRigPort').value, 10) || 4532, 1, 65535);
  if (btn) { btn.disabled = true; btn.textContent = 'Testing…'; }
  try {
    const r = await postCmd({ action: 'rig_test', host, port });
    toast(r.info || 'rigctld connected', 'ok');
  } catch (e) {
    toast(e.message, 'err', 6000);
  } finally {
    if (btn) { btn.disabled = false; btn.textContent = 'Test connection'; }
  }
}

async function toggleArmTx() {
  const st = state.status || {};
  const armed = !(st.tx_armed != null ? st.tx_armed : state.safety.armed);
  try {
    await postCmd({ action: 'set_tx_armed', armed });
    state.safety.armed = armed ? 1 : 0;
    if (armed) state.safety.tripped = 0;
    if (st.tx_armed != null) st.tx_armed = armed;
    if (armed) st.tx_tripped = false;
    updateRigUI();
    toast(armed ? 'TX armed — ready to transmit' : 'TX disarmed — transmission stopped', armed ? 'ok' : 'info');
  } catch (e) {
    toast(e.message, 'err');
  }
}

function openVoxGuide() {
  const modal = $('voxModal');
  if (modal) modal.hidden = false;
}

function closeVoxGuide() {
  const modal = $('voxModal');
  if (modal) modal.hidden = true;
}

async function playVoxTone() {
  const btn = $('btnVoxTone');
  if (btn) btn.disabled = true;
  try {
    await postCmd({ action: 'vox_test_tone' });
    toast('VOX test tone transmitted (1 kHz pulsed, 3 s)', 'ok');
  } catch (e) {
    toast(e.message, 'err', 6000);
  } finally {
    if (btn) btn.disabled = false;
  }
}

/* ---------------- selftest / wav ---------------- */

function finishSelftest(kind, text) {
  if (!state.selftestPending) return;
  if (state.selftestPending.timer) clearTimeout(state.selftestPending.timer);
  state.selftestPending = null;
  const btn = $('btnSelftest');
  if (btn) { btn.disabled = false; btn.textContent = 'Loopback test'; }
  toast(text || (kind === 'ok' ? 'Loopback test passed' : 'Loopback test failed'), kind, kind === 'ok' ? 3200 : 6000);
}
function checkSelftestLog(mode, entry) {
  if (!state.selftestPending || state.selftestPending.mode !== mode) return;
  const txt = String(entry.text || '');
  if (/self-test (passed|failed)/i.test(txt)) {
    finishSelftest(/failed/i.test(txt) ? 'err' : 'ok', txt);
  }
}
async function runSelftest() {
  const btn = $('btnSelftest');
  if (state.selftestPending) return;
  const mode = state.mode;
  if (btn) { btn.disabled = true; btn.textContent = 'Testing…'; }
  state.selftestPending = {
    mode,
    timer: setTimeout(() => {
      if (state.selftestPending) finishSelftest('info', 'Self-test is taking longer than expected — check the log.');
    }, 12000)
  };
  try {
    await postRaw('/api/selftest', JSON.stringify({ mode }), 'application/json');
    toast('Running ' + modeLabel(mode) + ' loopback test…', 'info');
  } catch (e) {
    finishSelftest('err', e.message);
  }
}

async function handleWavFile(file) {
  if (!file) return;
  const mode = state.mode;
  const q = new URLSearchParams();
  q.set('mode', mode);
  if (mode === 'rtty') {
    q.set('baud', $('rttyBaud').value);
    q.set('shift', $('rttyShift').value);
    q.set('mark', $('rttyMark').value);
    q.set('reverse', $('rttyReverse').checked ? '1' : '0');
  } else if (mode === 'cw') {
    q.set('wpm', $('cwWpm').value);
    q.set('tone', $('cwTone').value);
  } else if (mode === 'psk31') {
    q.set('tone', $('pskTone').value);
  }
  try {
    const buf = await file.arrayBuffer();
    const r = await postRaw('/api/wav?' + q.toString(), buf, 'audio/wav');
    toast(r.info || ('WAV decoded: ' + (r.count || 0)), 'ok');
    await loadLog(mode);
  } catch (e) {
    toast(e.message, 'err');
  }
}

/* ---------------- waterfall ---------------- */

const WF_MAPS = {
  heat: [
    [0.00, [3, 7, 14]], [0.14, [8, 20, 44]], [0.30, [14, 44, 92]], [0.45, [18, 86, 140]],
    [0.58, [20, 150, 170]], [0.72, [80, 220, 180]], [0.85, [240, 220, 90]], [1.00, [255, 255, 255]]
  ],
  inferno: [
    [0.00, [0, 0, 4]], [0.18, [22, 11, 57]], [0.38, [66, 10, 104]], [0.58, [120, 28, 109]],
    [0.76, [188, 55, 84]], [0.90, [249, 142, 9]], [1.00, [252, 255, 164]]
  ],
  viridis: [
    [0.00, [68, 1, 84]], [0.22, [59, 82, 139]], [0.45, [33, 145, 140]], [0.68, [94, 201, 98]],
    [0.86, [177, 222, 44]], [1.00, [253, 231, 37]]
  ],
  green: [
    [0.00, [2, 10, 5]], [0.30, [4, 48, 20]], [0.60, [18, 128, 52]], [0.82, [90, 220, 100]], [1.00, [235, 255, 220]]
  ],
  mono: [
    [0.00, [3, 6, 10]], [0.45, [80, 100, 120]], [0.75, [170, 190, 210]], [1.00, [255, 255, 255]]
  ]
};

const wf = {
  canvas: null, ctx: null,
  a: null, b: null, cur: null, next: null, curCtx: null, nextCtx: null,
  w: 0, h: 0, dpr: 1,
  raf: 0, pending: null, lut: null, seen: false,
  zoom: 1, pan: 0, map: 'heat', paused: false, peaks: true, drag: null
};

function buildWaterfallLut(name) {
  const stops = WF_MAPS[name] || WF_MAPS.heat;
  const lut = new Array(256);
  for (let i = 0; i < 256; i++) {
    const v = i / 255;
    let a = stops[0], b = stops[stops.length - 1];
    for (let k = 0; k < stops.length - 1; k++) {
      if (v >= stops[k][0] && v <= stops[k + 1][0]) { a = stops[k]; b = stops[k + 1]; break; }
    }
    const t = (v - a[0]) / Math.max(1e-6, b[0] - a[0]);
    lut[i] = [
      Math.round(a[1][0] + (b[1][0] - a[1][0]) * t),
      Math.round(a[1][1] + (b[1][1] - a[1][1]) * t),
      Math.round(a[1][2] + (b[1][2] - a[1][2]) * t)
    ];
  }
  wf.lut = lut;
}
function buildHeatLut() { buildWaterfallLut(wf.map || 'heat'); }

function getWfView() {
  const span = Math.max(500, Number(state.spectrum.span_hz) || 3000);
  const zoom = clamp(Number(wf.zoom) || 1, 1, 8);
  const viewW = span / zoom;
  const maxPan = Math.max(0, span - viewW);
  wf.pan = clamp(Number(wf.pan) || 0, 0, maxPan);
  return { span, start: wf.pan, end: wf.pan + viewW, width: viewW };
}

function clearWaterfall(showEmpty) {
  for (const c of [wf.a, wf.b]) {
    if (!c) continue;
    const g = c.getContext('2d');
    g.fillStyle = '#03060a';
    g.fillRect(0, 0, c.width, c.height);
  }
  state.spec = null;
  if (showEmpty) {
    wf.seen = false;
    if ($('wfEmpty')) $('wfEmpty').classList.remove('hidden');
  }
  drawWaterfallFrame();
}

function syncWfControls() {
  const setVal = (id, v) => { const el = $(id); if (el && String(el.value) !== String(v)) el.value = String(v); };
  setVal('wfSpan', Number(state.spectrum.span_hz) || 3000);
  setVal('wfFft', Number(state.spectrum.fft_size) || 1024);
  setVal('wfAvg', Number(state.spectrum.avg) || 1);
  setVal('wfZoom', wf.zoom || 1);
  setVal('wfMap', wf.map || 'heat');
  if ($('wfPeaks')) $('wfPeaks').checked = !!wf.peaks;
  if ($('wfPause')) {
    $('wfPause').textContent = wf.paused ? 'Resume' : 'Pause';
    $('wfPause').classList.toggle('on', wf.paused);
  }
}

async function applySpectrumConfig() {
  const span = Number($('wfSpan') ? $('wfSpan').value : 3000) || 3000;
  const fft = Number($('wfFft') ? $('wfFft').value : 1024) || 1024;
  const avg = Number($('wfAvg') ? $('wfAvg').value : 1) || 1;
  try {
    await postCmd({ action: 'spectrum_config', fft_size: fft, avg, span_hz: span });
    state.spectrum = { fft_size: fft, avg, span_hz: span };
    wf.zoom = 1; wf.pan = 0;
    clearWaterfall(true);
    syncWfControls();
  } catch (e) { toast(e.message, 'err'); }
}

function initWaterfall() {
  wf.canvas = $('waterfall');
  if (!wf.canvas) return;
  wf.ctx = wf.canvas.getContext('2d');
  wf.a = document.createElement('canvas');
  wf.b = document.createElement('canvas');
  wf.cur = wf.a;
  wf.next = wf.b;
  wf.curCtx = wf.cur.getContext('2d');
  wf.nextCtx = wf.next.getContext('2d');
  buildWaterfallLut(wf.map);
  resizeWaterfall();
  wf.canvas.addEventListener('mousedown', (e) => {
    wf.drag = { x: e.clientX, pan: wf.pan };
    e.preventDefault();
  });
  window.addEventListener('mousemove', (e) => {
    if (!wf.drag) return;
    const v = getWfView();
    const dx = e.clientX - wf.drag.x;
    const maxPan = Math.max(0, v.span - v.width);
    wf.pan = clamp(wf.drag.pan - (dx / Math.max(1, wf.w)) * v.width, 0, maxPan);
    clearWaterfall(false);
  });
  window.addEventListener('mouseup', () => { wf.drag = null; });
  wf.canvas.addEventListener('wheel', (e) => {
    e.preventDefault();
    const levels = [1, 2, 4, 8];
    const v = getWfView();
    const center = (v.start + v.end) / 2;
    let idx = levels.indexOf(wf.zoom);
    if (idx < 0) idx = 0;
    idx = clamp(idx + (e.deltaY < 0 ? 1 : -1), 0, levels.length - 1);
    wf.zoom = levels[idx];
    const span = Number(state.spectrum.span_hz) || 3000;
    const newW = span / wf.zoom;
    wf.pan = clamp(center - newW / 2, 0, Math.max(0, span - newW));
    if ($('wfZoom')) $('wfZoom').value = String(wf.zoom);
    clearWaterfall(false);
  }, { passive: false });
  wf.canvas.addEventListener('dblclick', () => {
    wf.zoom = 1; wf.pan = 0;
    syncWfControls();
    clearWaterfall(false);
  });
}

function resizeWaterfall() {
  if (!wf.canvas) return;
  const wrap = wf.canvas.parentElement;
  const w = Math.max(220, Math.round(wrap.clientWidth || 800));
  const h = Math.max(80, Math.round(wrap.clientHeight || 138));
  const dpr = Math.min(2, window.devicePixelRatio || 1);
  wf.w = w; wf.h = h; wf.dpr = dpr;
  wf.canvas.width = Math.round(w * dpr);
  wf.canvas.height = Math.round(h * dpr);
  wf.ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  for (const c of [wf.a, wf.b]) {
    c.width = w;
    c.height = h;
    const g = c.getContext('2d');
    g.fillStyle = '#03060a';
    g.fillRect(0, 0, w, h);
  }
  wf.cur = wf.a; wf.next = wf.b;
  wf.curCtx = wf.cur.getContext('2d');
  wf.nextCtx = wf.next.getContext('2d');
  drawWaterfallFrame();
}

function queueSpectrum(bins, spanHz, fftSize, avg) {
  if (!Array.isArray(bins) || !bins.length) return;
  if (spanHz && Math.abs(Number(spanHz) - (Number(state.spectrum.span_hz) || 3000)) > 0.5) {
    state.spectrum.span_hz = Number(spanHz);
    wf.zoom = 1; wf.pan = 0;
    clearWaterfall(true);
    syncWfControls();
  }
  if (fftSize) state.spectrum.fft_size = Number(fftSize);
  if (avg) state.spectrum.avg = Number(avg);
  if (wf.paused) return;
  wf.pending = bins;
  if (!wf.raf) wf.raf = requestAnimationFrame(flushWaterfall);
}
function flushWaterfall() {
  wf.raf = 0;
  const bins = wf.pending;
  wf.pending = null;
  if (bins && !wf.paused) pushSpectrum(bins);
  drawWaterfallFrame();
}
function pushSpectrum(bins) {
  if (!wf.w || !wf.nextCtx || wf.paused) return;
  const w = wf.w, h = wf.h;
  const rowH = Math.max(1, Math.round(h / 150));
  const g = wf.nextCtx;
  g.fillStyle = '#03060a';
  g.fillRect(0, 0, w, h);
  g.drawImage(wf.cur, 0, rowH);
  const n = bins.length;
  const v = getWfView();
  const img = g.createImageData(w, rowH);
  const data = img.data;
  for (let x = 0; x < w; x++) {
    const freq = v.start + ((x + 0.5) / w) * (v.end - v.start);
    let idx = Math.floor((freq / v.span) * n);
    idx = clamp(idx, 0, n - 1);
    let val = bins[idx] | 0;
    val = clamp(val, 0, 255);
    const c = wf.lut[val] || [0, 0, 0];
    for (let y = 0; y < rowH; y++) {
      const o = (y * w + x) * 4;
      data[o] = c[0]; data[o + 1] = c[1]; data[o + 2] = c[2]; data[o + 3] = 255;
    }
  }
  g.putImageData(img, 0, 0);
  const tmp = wf.cur; wf.cur = wf.next; wf.next = tmp;
  const tc = wf.curCtx; wf.curCtx = wf.nextCtx; wf.nextCtx = tc;
  wf.seen = true;
  state.spec = bins;
  if ($('wfEmpty')) $('wfEmpty').classList.add('hidden');
}

function getMarkers() {
  const mk = [];
  if (state.mode === 'ft8' || state.mode === 'ft4') {
    const f = Number($('ftxFreq') ? $('ftxFreq').value : 1000) || 1000;
    mk.push({ f, label: 'TX ' + f, color: '#ffcf8a' });
  } else if (state.mode === 'wspr') {
    mk.push({ f: 1500, label: 'WSPR 1500', color: '#8fd7e6' });
  } else if (state.mode === 'rtty') {
    const mark = Number($('rttyMark') ? $('rttyMark').value : 2125) || 2125;
    const shift = Number($('rttyShift') ? $('rttyShift').value : 170) || 170;
    mk.push({ f: mark, label: 'MARK ' + mark, color: '#ffcf8a' });
    mk.push({ f: mark + shift, label: 'SPACE ' + (mark + shift), color: '#8fd7e6' });
  } else if (state.mode === 'cw') {
    const t = Number($('cwTone') ? $('cwTone').value : 700) || 700;
    mk.push({ f: t, label: 'CW ' + t, color: '#ffcf8a' });
  } else if (state.mode === 'psk31') {
    const t = Number($('pskTone') ? $('pskTone').value : 1000) || 1000;
    mk.push({ f: t, label: 'PSK ' + t, color: '#ffcf8a' });
  } else if (state.mode === 'ax25') {
    mk.push({ f: 1200, label: 'MARK 1200', color: '#ffcf8a' });
    mk.push({ f: 2200, label: 'SPACE 2200', color: '#8fd7e6' });
  }
  if (state.audio.dual_enabled) {
    const off = Number(state.audio.slice_b_offset_hz) || 1000;
    mk.push({ f: off, label: 'B ' + Math.round(off), color: '#c3b5ff' });
  }
  return mk;
}

function drawWaterfallFrame() {
  if (!wf.ctx || !wf.w) return;
  const ctx = wf.ctx, w = wf.w, h = wf.h;
  const v = getWfView();
  const toX = (f) => ((f - v.start) / Math.max(1e-6, v.end - v.start)) * w;
  ctx.clearRect(0, 0, w, h);
  ctx.imageSmoothingEnabled = false;
  ctx.drawImage(wf.cur, 0, 0, w, h);

  if (state.spec && state.spec.length) {
    const n = state.spec.length;
    ctx.beginPath();
    for (let x = 0; x < w; x++) {
      const freq = v.start + ((x + 0.5) / w) * (v.end - v.start);
      let idx = Math.floor((freq / v.span) * n);
      idx = clamp(idx, 0, n - 1);
      const y = h - 5 - ((state.spec[idx] | 0) / 255) * (h * 0.3);
      if (x === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
    }
    ctx.strokeStyle = 'rgba(150,240,255,0.34)';
    ctx.lineWidth = 1;
    ctx.stroke();
  }

  ctx.save();
  ctx.font = '9px "Cascadia Mono", Consolas, monospace';
  ctx.textBaseline = 'bottom';
  const viewW = v.end - v.start;
  const steps = [50, 100, 200, 250, 500, 1000, 2000, 5000];
  let step = steps[steps.length - 1];
  for (const s of steps) { if (viewW / s <= 7) { step = s; break; } }
  const first = Math.ceil(v.start / step) * step;
  for (let f = first; f <= v.end + 0.001; f += step) {
    const x = Math.round(toX(f)) + 0.5;
    if (x < 0 || x > w) continue;
    ctx.strokeStyle = 'rgba(160,200,230,0.10)';
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.moveTo(x, 0);
    ctx.lineTo(x, h);
    ctx.stroke();
    const label = f === 0 ? '0 Hz' : String(Math.round(f));
    const tw = ctx.measureText(label).width;
    let tx = x + 3;
    if (f === 0 || tx + tw > w - 2) tx = Math.max(3, x - tw - 3);
    ctx.fillStyle = 'rgba(3,6,10,0.58)';
    ctx.fillRect(tx - 1, h - 13, tw + 2, 11);
    ctx.fillStyle = 'rgba(170,200,225,0.72)';
    ctx.fillText(label, tx, h - 3);
  }
  ctx.restore();

  for (const m of getMarkers()) {
    const x = toX(m.f);
    if (x < 0 || x > w) continue;
    ctx.save();
    ctx.strokeStyle = m.color || 'rgba(255,180,84,0.8)';
    ctx.setLineDash([3, 3]);
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.moveTo(x, 0);
    ctx.lineTo(x, h - 14);
    ctx.stroke();
    ctx.setLineDash([]);
    ctx.font = '9px "Cascadia Mono", Consolas, monospace';
    ctx.textBaseline = 'top';
    const tw = ctx.measureText(m.label).width;
    let tx = x + 3;
    if (tx + tw + 4 > w) tx = x - tw - 5;
    ctx.fillStyle = 'rgba(5,9,14,0.72)';
    ctx.fillRect(tx - 2, 2, tw + 4, 12);
    ctx.fillStyle = m.color || '#ffcf8a';
    ctx.fillText(m.label, tx, 3);
    ctx.restore();
  }

  if (wf.peaks && state.spec && state.spec.length) {
    const n = state.spec.length;
    const i0 = clamp(Math.floor((v.start / v.span) * n) - 1, 0, n - 1);
    const i1 = clamp(Math.ceil((v.end / v.span) * n) + 1, 0, n - 1);
    const peaks = [];
    for (let i = Math.max(1, i0); i <= Math.min(n - 2, i1); i++) {
      const val = state.spec[i] | 0;
      if (val > 80 && val >= (state.spec[i - 1] | 0) && val > (state.spec[i + 1] | 0)) {
        const f = ((i + 0.5) / n) * v.span;
        if (f >= v.start && f <= v.end) peaks.push({ f, val });
      }
    }
    peaks.sort((a, b) => b.val - a.val);
    ctx.save();
    ctx.font = '9px "Cascadia Mono", Consolas, monospace';
    ctx.textBaseline = 'top';
    for (const p of peaks.slice(0, 3)) {
      const x = toX(p.f);
      const label = Math.round(p.f) + ' Hz';
      const tw = ctx.measureText(label).width;
      const tx = clamp(x - tw / 2, 2, w - tw - 2);
      const y = 28;
      ctx.fillStyle = 'rgba(5,9,14,0.72)';
      ctx.fillRect(tx - 2, y - 1, tw + 4, 12);
      ctx.fillStyle = '#d9f6ff';
      ctx.fillText(label, tx, y);
    }
    ctx.restore();
  }
}

/* ---------------- clock / timers ---------------- */

function pad2(n) { return String(n).padStart(2, '0'); }
function tickClock() {
  const d = new Date();
  const hh = pad2(d.getUTCHours()), mm = pad2(d.getUTCMinutes()), ss = pad2(d.getUTCSeconds());
  if ($('utcClock')) $('utcClock').textContent = hh + ':' + mm + ':' + ss;
  const days = ['SUN', 'MON', 'TUE', 'WED', 'THU', 'FRI', 'SAT'];
  const dateStr = d.getUTCFullYear() + '-' + pad2(d.getUTCMonth() + 1) + '-' + pad2(d.getUTCDate());
  if ($('utcDate')) $('utcDate').textContent = dateStr + ' · ' + days[d.getUTCDay()];
  if ($('statusDate')) $('statusDate').textContent = dateStr;
}

function updateSlotTimers() {
  const now = Date.now() / 1000;
  const st = state.status || {};
  const txActive = !!st.tx_active;
  const txSec = Number(st.tx_seconds) || 0;
  const mode = state.mode;
  if (mode === 'ft8' || mode === 'ft4' || mode === 'wspr') {
    const period = mode === 'ft8' ? 15 : (mode === 'ft4' ? 7.5 : 120);
    const into = ((now % period) + period) % period;
    const remain = period - into;
    const expected = mode === 'ft8' ? 12.64 : (mode === 'ft4' ? 5.0 : 110.6);
    const queued = txActive && txSec > expected + 0.3;
    const transmitting = txActive && !queued;
    const isWspr = mode === 'wspr';
    const fill = $(isWspr ? 'wsprSlotFill' : 'ftxSlotFill');
    const text = $(isWspr ? 'wsprSlotText' : 'ftxSlotText');
    const chip = $(isWspr ? 'wsprSlotChip' : 'ftxSlotChip');
    if (fill) {
      fill.classList.toggle('tx', transmitting);
      fill.classList.toggle('queued', queued);
      let pct;
      if (transmitting) pct = clamp((txSec / expected) * 100, 0, 100);
      else pct = clamp((into / period) * 100, 0, 100);
      fill.style.width = pct + '%';
    }
    if (text) {
      if (transmitting) text.textContent = 'Transmitting · ' + txSec.toFixed(1) + ' s remaining';
      else if (queued) {
        if (isWspr) text.textContent = 'WSPR queued · starts at next even minute (+2 s)';
        else text.textContent = 'TX queued · starts at next slot in ' + remain.toFixed(1) + ' s';
      } else if (isWspr) {
        if (into < 2) text.textContent = 'WSPR window open · starts in ' + (2 - into).toFixed(1) + ' s';
        else text.textContent = 'Next WSPR slot in ' + remain.toFixed(0) + ' s (even minute + 2 s)';
      } else {
        text.textContent = 'Next ' + mode.toUpperCase() + ' slot in ' + remain.toFixed(1) + ' s';
      }
    }
    if (chip) {
      chip.classList.toggle('tx', transmitting);
      chip.classList.toggle('queued', queued);
      chip.textContent = transmitting ? 'TX' : (queued ? 'QUEUED' : (mode === 'ft4' ? '7.5 s' : (mode === 'ft8' ? '15 s' : '120 s')));
    }
  }

  const sfill = $('sstvProgFill');
  if (sfill) {
    if (state.sstvTx) {
      const elapsed = now - state.sstvTx.start;
      const p = clamp(elapsed / Math.max(0.1, state.sstvTx.duration), 0, 1);
      sfill.style.width = (p * 100) + '%';
      if (elapsed > state.sstvTx.duration + 0.6 || (!txActive && elapsed > 1.8)) {
        state.sstvTx = null;
        sfill.style.width = '0%';
        updateSstvStatus();
      } else if ($('sstvStatus')) {
        const lab = SSTV_LABELS[state.sstvTx.mode] || state.sstvTx.mode;
        $('sstvStatus').textContent = 'Transmitting ' + lab + ' · ' + Math.round(p * 100) + '%';
      }
    } else if (mode === 'sstv') {
      const prog = Number(state.sstv.progress) || 0;
      if (prog > 0.01 && prog < 0.98) {
        sfill.style.width = (prog * 100) + '%';
        if ($('sstvStatus')) $('sstvStatus').textContent = 'Receiving · ' + Math.round(prog * 100) + '%';
      } else {
        sfill.style.width = '0%';
        updateSstvStatus();
      }
    }
  }
}

/* ---------------- SSE ---------------- */

function handleEvent(msg) {
  if (!msg || !msg.type) return;
  switch (msg.type) {
    case 'hello':
      setConnected(true);
      break;
    case 'mode':
      if (msg.mode) adoptMode(msg.mode);
      break;
    case 'log':
      appendLog(msg.mode, msg.entry);
      break;
    case 'clear_log':
      if (msg.mode) {
        state.logs[msg.mode] = [];
        state.lastLogId[msg.mode] = 0;
        if (msg.mode === state.mode) renderLog(msg.mode);
      }
      break;
    case 'spectrum':
      queueSpectrum(msg.bins, msg.span_hz, msg.fft_size, msg.avg);
      break;
    case 'status':
      state.status = msg;
      if (msg.mode && msg.mode !== state.mode) adoptMode(msg.mode);
      if (msg.ftx) {
        state.ftx = {
          iterations: Number(msg.ftx.iterations) || state.ftx.iterations,
          candidates: Number(msg.ftx.candidates) || state.ftx.candidates,
          min_score: Number(msg.ftx.min_score) || 0,
          last_slot_valid: msg.ftx.last_slot_valid ? 1 : 0
        };
      }
      if (msg.qso) {
        state.qso = Object.assign({}, state.qso, msg.qso);
        state.qso.log_version = Number(msg.qso.log_version) || 0;
        state.qso.band_version = Number(msg.qso.band_version) || 0;
      }
      if (msg.sstv_version != null) {
        if (Number(msg.sstv_version) > state.sstvVersion && !state.sstvFetching) loadSstvImage();
      }
      updateChrome();
      break;
    case 'sstv_image':
      if (msg.version != null) state.sstvVersion = Math.max(0, Number(msg.version) - 1);
      if (msg.width) state.sstv.width = Number(msg.width);
      if (msg.height) state.sstv.height = Number(msg.height);
      if (msg.mode) state.sstv.mode = msg.mode;
      loadSstvImage();
      break;
    case 'error':
      toast(msg.error || 'Server error', 'err');
      break;
    default:
      break;
  }
}

function connectEvents() {
  try {
    if (state.es) { try { state.es.close(); } catch (e) { /* ignore */ } }
    const es = new EventSource('/api/events');
    state.es = es;
    es.onopen = () => { setConnected(true); };
    es.onmessage = (ev) => {
      let msg = null;
      try { msg = JSON.parse(ev.data); } catch (e) { return; }
      handleEvent(msg);
    };
    es.onerror = () => {
      setConnected(false);
      if (es.readyState === 2) {
        setTimeout(() => { if (state.es === es) connectEvents(); }, 1500);
      }
    };
  } catch (e) {
    setConnected(false);
  }
}

/* ---------------- event wiring ---------------- */

function bindEvents() {
  $('btnSettings').addEventListener('click', openSettings);
  $('btnCloseSettings').addEventListener('click', closeSettings);
  $('btnCancelSettings').addEventListener('click', closeSettings);
  $('btnSaveSettings').addEventListener('click', saveSettings);
  $('settingsModal').addEventListener('click', (ev) => {
    if (ev.target === $('settingsModal')) closeSettings();
  });
  $('btnArmTx').addEventListener('click', toggleArmTx);
  $('bandPreset').addEventListener('change', () => applyPreset($('bandPreset').value));
  $('btnRigTest').addEventListener('click', testRigConnection);
  $('btnVoxGuide').addEventListener('click', openVoxGuide);
  $('btnVoxClose').addEventListener('click', closeVoxGuide);
  $('btnVoxClose2').addEventListener('click', closeVoxGuide);
  $('btnVoxTone').addEventListener('click', playVoxTone);
  $('voxModal').addEventListener('click', (ev) => {
    if (ev.target === $('voxModal')) closeVoxGuide();
  });
  $('btnAudioTools').addEventListener('click', openAudioModal);
  $('btnAudioClose').addEventListener('click', closeAudioModal);
  $('btnAudioCancel').addEventListener('click', closeAudioModal);
  $('btnAudioSave').addEventListener('click', saveAudioModal);
  $('audioModal').addEventListener('click', (ev) => {
    if (ev.target === $('audioModal')) closeAudioModal();
  });
  $('btnRecToggle').addEventListener('click', toggleRec);
  $('btnCalIn').addEventListener('click', calibrateInputGain);
  $('btnCalTone').addEventListener('click', playCalibrationTone);
  $('btnCalReset').addEventListener('click', resetCalibration);
  $('btnBpMode').addEventListener('click', bandpassPresetForMode);
  $('btnRecStart').addEventListener('click', () => recCommand('rec_start', 'RX recording started'));
  $('btnRecStop').addEventListener('click', () => recCommand('rec_stop', 'RX recording stopped'));
  $('btnRecCapture').addEventListener('click', () => recCommand('rec_capture_rolling', 'Captured last 30 s of RX audio'));
  $('btnRecClear').addEventListener('click', () => recCommand('rec_clear', 'RX recording cleared'));
  $('btnRecDownload').addEventListener('click', recDownload);
  $('btnRecDecode').addEventListener('click', recDecode);
  $('wfSpan').addEventListener('change', applySpectrumConfig);
  $('wfFft').addEventListener('change', applySpectrumConfig);
  $('wfAvg').addEventListener('change', applySpectrumConfig);
  $('wfMap').addEventListener('change', () => {
    wf.map = $('wfMap').value || 'heat';
    buildWaterfallLut(wf.map);
    clearWaterfall(true);
  });
  $('wfZoom').addEventListener('change', () => {
    const v = getWfView();
    const center = (v.start + v.end) / 2;
    wf.zoom = clamp(Number($('wfZoom').value) || 1, 1, 8);
    const span = Number(state.spectrum.span_hz) || 3000;
    const newW = span / wf.zoom;
    wf.pan = clamp(center - newW / 2, 0, Math.max(0, span - newW));
    clearWaterfall(true);
  });
  $('wfPeaks').addEventListener('change', () => {
    wf.peaks = $('wfPeaks').checked;
    drawWaterfallFrame();
  });
  $('wfPause').addEventListener('click', () => {
    wf.paused = !wf.paused;
    if (!wf.paused) { wf.pending = null; drawWaterfallFrame(); }
    syncWfControls();
  });
  document.addEventListener('keydown', (ev) => {
    if (ev.key !== 'Escape') return;
    if (!$('audioModal').hidden) closeAudioModal();
    else if (!$('voxModal').hidden) closeVoxGuide();
    else if (!$('settingsModal').hidden) closeSettings();
  });
  $('btnQuitApp').addEventListener('click', async () => {
    if (!window.confirm('Quit SignalDeck? The local interface and KISS TNC will stop.')) return;
    try { await fetch('/api/quit', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: '{}' }); } catch (e) { /* ignore */ }
    toast('SignalDeck stopped. You can close this tab.', 'info', 5000);
    setConnected(false);
    setTimeout(() => { try { window.close(); } catch (e) { /* ignore */ } }, 600);
  });

  $('dialInput').addEventListener('change', () => {
    const v = parseFloat($('dialInput').value);
    if (isFinite(v)) saveStation({ dial: v });
    else syncStationFields();
  });
  $('ftxCall').addEventListener('change', () => saveStation({ callsign: $('ftxCall').value }));
  $('ftxGrid').addEventListener('change', () => saveStation({ grid: $('ftxGrid').value }));
  $('wsprCall').addEventListener('change', () => saveStation({ callsign: $('wsprCall').value }));
  $('wsprGrid').addEventListener('change', () => saveStation({ grid: $('wsprGrid').value }));

  $('selInput').addEventListener('change', applyAudioFromSidebar);
  $('selOutput').addEventListener('change', applyAudioFromSidebar);
  $('rngNoise').addEventListener('input', () => {
    const v = Number($('rngNoise').value) || 0;
    $('noiseVal').textContent = v + '%';
    const sn = $('setNoise');
    if (sn && document.activeElement !== sn) sn.value = String(v);
    if ($('setNoiseVal')) $('setNoiseVal').textContent = v + '%';
    state.audio.loop_noise = v / 100;
  });
  $('rngNoise').addEventListener('change', async () => {
    try { await postCmd({ action: 'set_noise', value: (Number($('rngNoise').value) || 0) / 100 }); }
    catch (e) { toast(e.message, 'err'); }
  });
  $('setNoise').addEventListener('input', () => {
    if ($('setNoiseVal')) $('setNoiseVal').textContent = ($('setNoise').value || '0') + '%';
  });

  $('btnWav').addEventListener('click', () => { if (!$('btnWav').disabled) $('fileWav').click(); });
  $('fileWav').addEventListener('change', () => {
    const f = $('fileWav').files && $('fileWav').files[0];
    $('fileWav').value = '';
    if (f) handleWavFile(f);
  });
  $('btnSelftest').addEventListener('click', runSelftest);
  $('btnClearLog').addEventListener('click', async () => {
    const mode = state.mode;
    try {
      await postCmd({ action: 'clear_log', mode });
      state.logs[mode] = [];
      renderLog(mode);
    } catch (e) { toast(e.message, 'err'); }
  });

  $('ftxFreq').addEventListener('input', () => { if (wf.seen) drawWaterfallFrame(); });
  $('ftxMessage').addEventListener('input', () => {
    clearPresetActive();
    $('ftxMessage').placeholder = 'CQ ' + state.callsign + ' ' + state.grid;
    updateFtxHint();
    scheduleFtxValidate();
  });
  $('ftxMessage').addEventListener('keydown', (ev) => { if (ev.key === 'Enter') transmitFtx(); });
  $('ftxTxBtn').addEventListener('click', transmitFtx);
  $('ftxAbortBtn').addEventListener('click', async () => {
    try { await postCmd({ action: 'ftx_abort' }); toast('Transmission aborted', 'info'); }
    catch (e) { toast(e.message, 'err'); }
  });
  $('ftxPresets').addEventListener('click', (ev) => {
    const b = ev.target.closest('.preset');
    if (b && b.dataset.preset) handleFtxPreset(b.dataset.preset);
  });
  $('ftxFeed').addEventListener('click', (ev) => {
    const row = ev.target.closest('.decode-row[data-msg]');
    if (row && row.dataset.msg) selectFtxDecode(row.dataset.msg, row.dataset.df, row.dataset.snr);
  });
  if ($('qsoCallCq')) $('qsoCallCq').addEventListener('click', callCq);
  if ($('qsoAnswerCq')) $('qsoAnswerCq').addEventListener('click', answerSelectedCq);
  if ($('qsoStop')) $('qsoStop').addEventListener('click', stopQso);
  if ($('qsoApprove')) $('qsoApprove').addEventListener('click', approveQso);
  ['qsoAuto', 'qsoReview', 'qsoStop73', 'qsoRetry', 'qsoReport', 'ftxContest'].forEach((id) => {
    const el = $(id);
    if (el) el.addEventListener('change', postQsoConfig);
  });
  if ($('ftxExchange')) {
    $('ftxExchange').addEventListener('change', postQsoConfig);
  }
  if ($('ftxApplyTuning')) $('ftxApplyTuning').addEventListener('click', () => applyFtxTuning(false));
  if ($('ftxRedecode')) $('ftxRedecode').addEventListener('click', () => applyFtxTuning(true));
  const tplHandler = (kind) => () => {
    const msg = buildFtxTemplate(kind);
    if (!msg) return;
    setFtxMessage(msg, null);
    updateFtxHint('Template loaded — review the validator, then Transmit or Call CQ.');
    scheduleFtxValidate();
  };
  if ($('ftxTplCq')) $('ftxTplCq').addEventListener('click', tplHandler('cq'));
  if ($('ftxTplExchange')) $('ftxTplExchange').addEventListener('click', tplHandler('exchange'));
  if ($('ftxTplR')) $('ftxTplR').addEventListener('click', tplHandler('r'));
  if ($('ftxTplFree')) $('ftxTplFree').addEventListener('click', tplHandler('free'));

  $('wsprTxBtn').addEventListener('click', transmitWspr);
  $('wsprAbortBtn').addEventListener('click', async () => {
    try { await postCmd({ action: 'wspr_abort' }); toast('WSPR transmission aborted', 'info'); }
    catch (e) { toast(e.message, 'err'); }
  });

  $('rttySend').addEventListener('click', async () => {
    if (await sendRtty($('rttyInput').value)) $('rttyInput').value = '';
  });
  $('rttyInput').addEventListener('keydown', async (ev) => {
    if (ev.key === 'Enter' && await sendRtty($('rttyInput').value)) $('rttyInput').value = '';
  });
  document.querySelectorAll('.rtty-macro').forEach((b) => b.addEventListener('click', () => sendRtty(macroText(b.dataset.text))));

  $('cwSend').addEventListener('click', async () => {
    if (await sendCw($('cwInput').value)) $('cwInput').value = '';
  });
  $('cwInput').addEventListener('keydown', async (ev) => {
    if (ev.key === 'Enter' && await sendCw($('cwInput').value)) $('cwInput').value = '';
  });
  document.querySelectorAll('.cw-macro').forEach((b) => b.addEventListener('click', () => sendCw(macroText(b.dataset.text))));

  $('pskSend').addEventListener('click', async () => {
    if (await sendPsk($('pskInput').value)) $('pskInput').value = '';
  });
  $('pskInput').addEventListener('keydown', async (ev) => {
    if (ev.key === 'Enter' && await sendPsk($('pskInput').value)) $('pskInput').value = '';
  });
  document.querySelectorAll('.psk-macro').forEach((b) => b.addEventListener('click', () => sendPsk(macroText(b.dataset.text))));

  $('rttyMark').addEventListener('input', () => { if (wf.seen) drawWaterfallFrame(); });
  $('rttyShift').addEventListener('change', () => { if (wf.seen) drawWaterfallFrame(); });
  $('cwTone').addEventListener('input', () => { if (wf.seen) drawWaterfallFrame(); });
  $('pskTone').addEventListener('input', () => { if (wf.seen) drawWaterfallFrame(); });

  $('sstvMode').addEventListener('change', async () => {
    const mode = $('sstvMode').value;
    state.sstv.mode = mode;
    try { await postCmd({ action: 'set_sstv_mode', mode }); toast('SSTV mode: ' + (SSTV_LABELS[mode] || mode), 'info'); }
    catch (e) { toast(e.message, 'err'); }
  });
  $('sstvFile').addEventListener('change', () => {
    const f = $('sstvFile').files && $('sstvFile').files[0];
    $('sstvFile').value = '';
    if (f) handleSstvFile(f);
  });
  $('btnSstvPick').addEventListener('click', () => $('sstvFile').click());
  $('btnSstvTx').addEventListener('click', sstvTransmit);
  $('btnSstvTest').addEventListener('click', sstvTestPattern);
  $('btnSstvSave').addEventListener('click', sstvSavePng);

  $('btnAxSend').addEventListener('click', sendAx25);
  $('axInfo').addEventListener('keydown', (ev) => { if (ev.key === 'Enter') sendAx25(); });

  $('fdvMode').addEventListener('change', fdvSetMode);
  $('btnFdvPtt').addEventListener('click', fdvTogglePtt);
  $('btnFdvTest').addEventListener('click', fdvTestSpeech);
  $('btnFdvStop').addEventListener('click', fdvStop);
  $('btnFdvWav').addEventListener('click', fdvDownloadWav);

  window.addEventListener('resize', () => {
    if (wf._rt) clearTimeout(wf._rt);
    wf._rt = setTimeout(resizeWaterfall, 120);
  });
  if (window.ResizeObserver) {
    const wrap = document.querySelector('.wf-wrap');
    if (wrap) {
      const ro = new ResizeObserver(() => {
        if (wf._rt) clearTimeout(wf._rt);
        wf._rt = setTimeout(resizeWaterfall, 100);
      });
      ro.observe(wrap);
    }
  }
}

/* ---------------- boot ---------------- */

async function init() {
  buildSidebar();
  buildPresets();
  buildWsprDbm();
  initWaterfall();
  syncWfControls();
  bindEvents();
  tickClock();
  setInterval(tickClock, 250);
  setInterval(updateSlotTimers, 100);
  updateModeUI();
  updateFtxHint();
  scheduleFtxValidate();
  updateAudioLabels();
  connectEvents();
  try {
    const r = await fetch('/api/state');
    if (r.ok) applyState(await r.json());
    await loadLog(state.mode);
  } catch (e) {
    toast('Could not load SignalDeck state: ' + e.message, 'err');
  }
  setInterval(async () => {
    if (state.connected) return;
    try {
      const r = await fetch('/api/state');
      if (r.ok) applyState(await r.json());
    } catch (e) { /* server offline */ }
  }, 2500);
}

document.addEventListener('DOMContentLoaded', init);
