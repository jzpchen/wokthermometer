#pragma once

#include <Arduino.h>

static const char WEB_DASHBOARD_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Wok Thermometer & Stove Watch</title>
<style>
  :root{--bg:#0f1117;--card:#181c26;--border:#2a3040;--text:#e6edf3;--muted:#8b949e;--accent:#f59e0b;--ok:#22c55e;--danger:#ef4444;}
  *{box-sizing:border-box;font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;}
  body{margin:0;padding:16px;background:var(--bg);color:var(--text);display:flex;justify-content:center;}
  .wrap{width:100%;max-width:480px;display:flex;flex-direction:column;gap:14px;}
  .card{background:var(--card);border:1px solid var(--border);border-radius:14px;padding:16px;}
  .row{display:flex;justify-content:space-between;align-items:center;gap:8px;}
  .temp{font-size:64px;font-weight:700;line-height:1;letter-spacing:-2px;}
  .unit{font-size:26px;color:var(--muted);margin-left:4px;}
  .badge{padding:4px 10px;border-radius:999px;font-size:12px;font-weight:700;background:#262c3a;color:var(--text);}
  .badge.ok{background:#14532d;color:#86efac;}
  .badge.hot{background:#78350f;color:#fde68a;}
  .badge.danger{background:#7f1d1d;color:#fecaca;}
  .bar-bg{height:10px;background:#262c3a;border-radius:999px;overflow:hidden;margin-top:12px;}
  .bar-fill{height:100%;width:0%;background:linear-gradient(90deg,#3b82f6,#f59e0b,#ef4444);transition:width .2s;}
  canvas{width:100%;height:auto;border-radius:10px;background:#090b10;cursor:crosshair;display:block;image-rendering:pixelated;touch-action:none;}
  .hint{font-size:12px;color:var(--muted);margin-top:6px;}
  .controls{display:grid;grid-template-columns:1fr 1fr;gap:8px;margin-top:10px;}
  .bgrid{display:grid;grid-template-columns:1fr 1fr;gap:8px;margin-top:8px;}
  .btile{background:#11151e;border:1px solid var(--border);border-radius:10px;padding:10px;cursor:pointer;transition:border-color .15s;}
  .btile.sel{border-color:#22c55e;box-shadow:0 0 0 1px #22c55e inset;}
  .btile.hot{border-color:#d97706;}
  .btile.alarm{border-color:#ef4444;background:#2a1215;}
  .bname{font-size:11px;color:var(--muted);font-weight:600;}
  .btemp{font-size:24px;font-weight:700;margin-top:2px;}
  .bstat{font-size:11px;margin-top:2px;color:var(--muted);}
  button{background:#262c3a;color:var(--text);border:1px solid var(--border);border-radius:10px;padding:10px 12px;font-size:14px;font-weight:600;cursor:pointer;}
  button:hover{background:#323a4d;}
  button.primary{background:#b45309;border-color:#d97706;}
  button.danger{background:#991b1b;border-color:#dc2626;}
  label{font-size:13px;color:var(--muted);display:flex;justify-content:space-between;margin-top:10px;}
  input[type=range]{width:100%;accent-color:var(--accent);}
  input[type=url],input[type=text]{width:100%;background:#11151e;color:var(--text);border:1px solid var(--border);border-radius:8px;padding:9px 10px;font-size:13px;margin-top:6px;}
  .meta{font-size:12px;color:var(--muted);display:grid;grid-template-columns:1fr 1fr;gap:6px;}
</style>
</head>
<body>
<div class="wrap">
  <div class="card">
    <div class="row">
      <div style="font-weight:700;font-size:15px;">Wok Thermometer (Right-Front)</div>
      <span id="zoneBadge" class="badge">COOL</span>
    </div>
    <div class="row" style="margin-top:10px;align-items:baseline;">
      <div><span id="tempVal" class="temp">--</span><span class="unit">&deg;F</span></div>
      <div style="text-align:right;">
        <div style="font-size:12px;color:var(--muted);">TARGET</div>
        <div id="tgtText" style="font-size:22px;font-weight:700;color:var(--accent);">400&deg;F</div>
      </div>
    </div>
    <div class="bar-bg"><div id="barFill" class="bar-fill"></div></div>
    <div class="row hint">
      <span id="roiRange">ROI: -- / -- &deg;F</span>
      <span id="watchText">Stove Watch: IDLE</span>
    </div>
  </div>

  <div class="card">
    <div class="row">
      <div style="font-weight:700;font-size:14px;">4-Burner Stove Watch</div>
      <span id="selHint" class="badge ok">Aiming: RF</span>
    </div>
    <div class="bgrid">
      <div id="bt3" class="btile" onclick="selectBurner(3)"><div class="bname">LR &middot; Left-Rear</div><div class="btemp" id="bv3">--&deg;F</div><div class="bstat" id="bs3">IDLE</div></div>
      <div id="bt1" class="btile" onclick="selectBurner(1)"><div class="bname">RR &middot; Right-Rear</div><div class="btemp" id="bv1">--&deg;F</div><div class="bstat" id="bs1">IDLE</div></div>
      <div id="bt2" class="btile" onclick="selectBurner(2)"><div class="bname">LF &middot; Left-Front</div><div class="btemp" id="bv2">--&deg;F</div><div class="bstat" id="bs2">IDLE</div></div>
      <div id="bt0" class="btile sel" onclick="selectBurner(0)"><div class="bname">RF &middot; Right-Front Wok</div><div class="btemp" id="bv0">--&deg;F</div><div class="bstat" id="bs0">IDLE</div></div>
    </div>
  </div>

  <div class="card">
    <div class="row" style="margin-bottom:8px;">
      <div style="font-weight:700;font-size:14px;">32&times;24 Thermal View &amp; Burner ROIs</div>
      <span id="sensorBadge" class="badge">BENCH</span>
    </div>
    <canvas id="hm" width="320" height="240"></canvas>
    <div class="hint" id="aimPrompt">Select a burner above, then tap/click the image to center its ROI circle.</div>
    <label>Selected ROI Radius (<span id="radBurner">RF</span>) <span id="radVal">5.0 px</span></label>
    <input id="radSlider" type="range" min="2.0" max="9.0" step="0.2" value="5.0">
    <label>View Roll (Straighten) <span id="rotVal">-12&deg;</span></label>
    <input id="rotSlider" type="range" min="-30" max="30" step="1" value="-12">
  </div>

  <div class="card">
    <div style="font-weight:700;font-size:14px;">Controls &amp; Alert Settings</div>
    <label>Wok Target Temp <span id="tgtSliderVal">400 &deg;F</span></label>
    <input id="tgtSlider" type="range" min="200" max="500" step="5" value="400">
    <label>Emissivity (&epsilon;) <span id="emissVal">0.91</span></label>
    <input id="emissSlider" type="range" min="0.70" max="0.99" step="0.01" value="0.91">
    <label>Unattended Alert Timeout <span id="toVal">20 min</span></label>
    <input id="toSlider" type="range" min="5" max="60" step="1" value="20">
    <label>Hot Burner Threshold <span id="hotVal">250 &deg;F</span></label>
    <input id="hotSlider" type="range" min="150" max="350" step="10" value="250">
    <label>Runaway Pan Alarm <span id="runVal">515 &deg;F</span></label>
    <input id="runSlider" type="range" min="450" max="560" step="5" value="515">

    <label>Optional Phone Push URL (ntfy.sh or Webhook)</label>
    <input id="pushUrl" type="url" placeholder="https://ntfy.sh/your-private-topic">
    <div class="controls">
      <button id="btnSavePush" class="primary">Save Push URL</button>
      <button id="btnTestPush">Test Push</button>
    </div>
    <div class="hint" id="pushStatus">Leave blank for local-only alerts (OLED + Buzzer + Web UI).</div>

    <div class="controls">
      <button id="btnDemo">Toggle Demo Mode</button>
      <button id="btnBeep">Test Beep</button>
      <button id="btnAlarm" class="danger">Test Siren (5s)</button>
      <button id="btnStop">Mute / Stop</button>
    </div>
  </div>

  <div class="card">
    <div class="meta">
      <div id="mIp">IP: --</div>
      <div id="mRssi">Wi-Fi: -- dBm</div>
      <div id="mUp">Uptime: --s</div>
      <div><a href="/update" style="color:#60a5fa;text-decoration:none;">Web Firmware OTA &rarr;</a></div>
    </div>
  </div>
</div>

<script>
const ZONES = ["COOL","WARM","OIL READY","SEAR","SMOKE!","NO WOK!"];
const WATCH = ["IDLE","MONITORING","UNATTENDED!","RUNAWAY!","MUTED"];
const BIDS  = ["RF","RR","LF","LR"];
const cv = document.getElementById("hm");
const ctx = cv.getContext("2d");
let cur = { roi_cx:26.5, roi_cy:16.5, roi_r:5.0, demo:false, burners:[] };
let selBurner = 0;
let lastPixels = null;
let dragging = false;
let pushEditing = false;
let pollTimer = null;

function ironbow(t) {
  t = Math.max(0, Math.min(1, t));
  const r = Math.round(255 * Math.min(1, Math.max(0, 1.8 * t - 0.1)));
  const g = Math.round(255 * Math.min(1, Math.max(0, 2.0 * t - 0.75)));
  const b = Math.round(255 * Math.min(1, Math.max(0, Math.sin(t * Math.PI) * 0.85 * (1 - t * 0.7) + (t > 0.85 ? (t - 0.85) * 6 : 0))));
  return [r, g, b];
}

function selectBurner(idx) {
  selBurner = idx;
  for (let i = 0; i < 4; i++) {
    document.getElementById("bt" + i).classList.toggle("sel", i === selBurner);
  }
  document.getElementById("selHint").textContent = "Aiming: " + BIDS[selBurner];
  document.getElementById("radBurner").textContent = BIDS[selBurner];
  if (cur.burners && cur.burners[selBurner]) {
    const r = cur.burners[selBurner].r;
    document.getElementById("radSlider").value = r.toFixed(1);
    document.getElementById("radVal").textContent = r.toFixed(1) + " px";
  }
  if (lastPixels) drawFrame(lastPixels, cur.burners);
}

function drawFrame(pixels, burners) {
  if (!pixels || pixels.length !== 768) {
    ctx.fillStyle = "#090b10";
    ctx.fillRect(0, 0, 320, 240);
    ctx.fillStyle = "#64748b";
    ctx.font = "14px sans-serif";
    ctx.textAlign = "center";
    ctx.fillText("No thermal frame (Enable Demo Mode or connect MLX90640)", 160, 120);
    return;
  }
  let lo = 1e9, hi = -1e9;
  for (let i = 0; i < 768; i++) { if (pixels[i] < lo) lo = pixels[i]; if (pixels[i] > hi) hi = pixels[i]; }
  const span = Math.max(15, hi - lo);
  for (let y = 0; y < 24; y++) {
    for (let x = 0; x < 32; x++) {
      const [r, g, b] = ironbow((pixels[y * 32 + x] - lo) / span);
      ctx.fillStyle = `rgb(${r},${g},${b})`;
      ctx.fillRect(x * 10, y * 10, 10, 10);
    }
  }
  if (!burners || burners.length === 0) return;
  for (let i = 0; i < burners.length; i++) {
    const b = burners[i];
    const cx = (b.cx + 0.5) * 10, cy = (b.cy + 0.5) * 10, rad = b.r * 10;
    const alarming = (b.watch === 2 || b.watch === 3);
    const isSel = (i === selBurner);
    ctx.strokeStyle = alarming ? "#ef4444" : (i === 0 ? "#22c55e" : (isSel ? "#38bdf8" : "rgba(148,163,184,0.85)"));
    ctx.lineWidth = isSel || alarming ? 2.5 : 1.5;
    ctx.beginPath(); ctx.arc(cx, cy, rad, 0, Math.PI * 2); ctx.stroke();
    if (isSel) {
      ctx.beginPath(); ctx.moveTo(cx - 5, cy); ctx.lineTo(cx + 5, cy); ctx.moveTo(cx, cy - 5); ctx.lineTo(cx, cy + 5); ctx.stroke();
    }
    ctx.font = "bold 11px sans-serif";
    ctx.textAlign = "center";
    ctx.fillStyle = "#000";
    ctx.fillText(b.id, cx + 1, Math.max(12, cy - rad - 3) + 1);
    ctx.fillStyle = ctx.strokeStyle;
    ctx.fillText(b.id, cx, Math.max(12, cy - rad - 3));
  }
}

async function postCfg(params) {
  const qs = new URLSearchParams(params).toString();
  try {
    await fetch("/api/config?" + qs, { method: "POST", body: "" });
  } catch (e) {}
  schedulePoll(50);
}

function schedulePoll(ms) {
  if (pollTimer) clearTimeout(pollTimer);
  pollTimer = setTimeout(poll, ms);
}

async function poll() {
  try {
    const s = await (await fetch("/api/status")).json();
    cur = s;
    const live = (s.mlx_ok || s.demo);
    document.getElementById("tempVal").textContent = live ? Math.round(s.pan_temp_f) : "--";
    document.getElementById("tgtText").textContent = Math.round(s.target_f) + "\u00B0F";
    document.getElementById("roiRange").textContent = live
      ? `ROI: ${Math.round(s.min_roi_f)}\u00B0 / ${Math.round(s.max_roi_f)}\u00B0F`
      : "ROI: waiting for sensor";
    const ab = (typeof s.alarm_burner === "number" && s.alarm_burner >= 0) ? (" (" + BIDS[s.alarm_burner] + ")") : "";
    document.getElementById("watchText").textContent = "Stove Watch: " + (WATCH[s.watch_state] || "IDLE") + ab;
    const zb = document.getElementById("zoneBadge");
    zb.textContent = live ? (s.alarm_burner >= 0 ? (BIDS[s.alarm_burner] + " " + WATCH[s.watch_state]) : (ZONES[s.zone] || "COOL")) : "BENCH";
    zb.className = "badge " + (s.zone >= 4 || s.watch_state === 2 || s.watch_state === 3 ? "danger" : s.zone >= 2 ? "hot" : "ok");
    const sb = document.getElementById("sensorBadge");
    sb.textContent = s.mlx_ok ? "MLX90640 LIVE" : (s.demo ? "DEMO MODE" : "NO MLX90640");
    sb.className = "badge " + (s.mlx_ok ? "ok" : "hot");

    const frac = Math.max(0, Math.min(1, (s.pan_temp_f - 150) / Math.max(10, s.target_f - 150)));
    document.getElementById("barFill").style.width = (live ? frac * 100 : 0) + "%";

    if (s.burners && s.burners.length === 4) {
      for (let i = 0; i < 4; i++) {
        const b = s.burners[i];
        document.getElementById("bv" + i).textContent = live ? (Math.round(b.temp_f) + "\u00B0F") : "--\u00B0F";
        let stTxt = WATCH[b.watch] || "IDLE";
        if (b.watch === 1 || b.watch === 2) stTxt += " \u00B7 " + Math.floor(b.hot_s / 60) + "m";
        document.getElementById("bs" + i).textContent = stTxt;
        const tile = document.getElementById("bt" + i);
        tile.classList.toggle("alarm", b.watch === 2 || b.watch === 3);
        tile.classList.toggle("hot", b.temp_f >= 150 && b.watch !== 2 && b.watch !== 3);
      }
    }

    if (!dragging) {
      document.getElementById("tgtSlider").value = s.target_f;
      document.getElementById("tgtSliderVal").textContent = Math.round(s.target_f) + " \u00B0F";
      document.getElementById("emissSlider").value = s.emissivity.toFixed(2);
      document.getElementById("emissVal").textContent = s.emissivity.toFixed(2);
      const selR = (s.burners && s.burners[selBurner]) ? s.burners[selBurner].r : s.roi_r;
      document.getElementById("radSlider").value = selR.toFixed(1);
      document.getElementById("radVal").textContent = selR.toFixed(1) + " px";
      if (typeof s.rot_deg === "number") {
        document.getElementById("rotSlider").value = Math.round(s.rot_deg);
        document.getElementById("rotVal").textContent = Math.round(s.rot_deg) + "\u00B0";
      }
      if (typeof s.watch_min === "number") {
        document.getElementById("toSlider").value = s.watch_min;
        document.getElementById("toVal").textContent = s.watch_min + " min";
      }
      if (typeof s.watch_hot_f === "number") {
        document.getElementById("hotSlider").value = Math.round(s.watch_hot_f);
        document.getElementById("hotVal").textContent = Math.round(s.watch_hot_f) + " \u00B0F";
      }
      if (typeof s.watch_run_f === "number") {
        document.getElementById("runSlider").value = Math.round(s.watch_run_f);
        document.getElementById("runVal").textContent = Math.round(s.watch_run_f) + " \u00B0F";
      }
    }
    if (!pushEditing && typeof s.push_url === "string") {
      document.getElementById("pushUrl").value = s.push_url;
    }

    document.getElementById("mIp").textContent = "IP: " + s.ip;
    document.getElementById("mRssi").textContent = "Wi-Fi: " + s.rssi + " dBm";
    document.getElementById("mUp").textContent = "Uptime: " + s.uptime_s + "s";

    if (live) {
      const f = await (await fetch("/api/frame")).json();
      lastPixels = f.f;
      drawFrame(lastPixels, s.burners);
    } else {
      lastPixels = null;
      drawFrame(null, null);
    }
  } catch (e) {}
  schedulePoll(500);
}

cv.addEventListener("pointerdown", (ev) => {
  ev.preventDefault();
  const rect = cv.getBoundingClientRect();
  const cx = Math.max(2, Math.min(29, ((ev.clientX - rect.left) / rect.width) * 32 - 0.5));
  const cy = Math.max(2, Math.min(21, ((ev.clientY - rect.top) / rect.height) * 24 - 0.5));
  if (cur.burners && cur.burners[selBurner]) {
    cur.burners[selBurner].cx = cx;
    cur.burners[selBurner].cy = cy;
  }
  if (lastPixels) drawFrame(lastPixels, cur.burners);
  postCfg({ b: selBurner, cx: cx.toFixed(1), cy: cy.toFixed(1) });
});

for (const id of ["tgtSlider","emissSlider","radSlider","rotSlider","toSlider","hotSlider","runSlider"]) {
  const el = document.getElementById(id);
  el.addEventListener("pointerdown", () => dragging = true);
  el.addEventListener("pointerup", () => dragging = false);
}
document.getElementById("tgtSlider").addEventListener("input", e => document.getElementById("tgtSliderVal").textContent = e.target.value + " \u00B0F");
document.getElementById("tgtSlider").addEventListener("change", e => postCfg({ target: e.target.value }));
document.getElementById("emissSlider").addEventListener("input", e => document.getElementById("emissVal").textContent = Number(e.target.value).toFixed(2));
document.getElementById("emissSlider").addEventListener("change", e => postCfg({ emiss: e.target.value }));
document.getElementById("radSlider").addEventListener("input", e => document.getElementById("radVal").textContent = Number(e.target.value).toFixed(1) + " px");
document.getElementById("radSlider").addEventListener("change", e => postCfg({ b: selBurner, r: e.target.value }));
document.getElementById("rotSlider").addEventListener("input", e => document.getElementById("rotVal").textContent = e.target.value + "\u00B0");
document.getElementById("rotSlider").addEventListener("change", e => postCfg({ rot: e.target.value }));
document.getElementById("toSlider").addEventListener("input", e => document.getElementById("toVal").textContent = e.target.value + " min");
document.getElementById("toSlider").addEventListener("change", e => postCfg({ timeout_m: e.target.value }));
document.getElementById("hotSlider").addEventListener("input", e => document.getElementById("hotVal").textContent = e.target.value + " \u00B0F");
document.getElementById("hotSlider").addEventListener("change", e => postCfg({ hot_f: e.target.value }));
document.getElementById("runSlider").addEventListener("input", e => document.getElementById("runVal").textContent = e.target.value + " \u00B0F");
document.getElementById("runSlider").addEventListener("change", e => postCfg({ run_f: e.target.value }));

const pushEl = document.getElementById("pushUrl");
pushEl.addEventListener("focus", () => pushEditing = true);
pushEl.addEventListener("blur", () => pushEditing = false);
document.getElementById("btnSavePush").onclick = async () => {
  await postCfg({ push_url: pushEl.value.trim() });
  document.getElementById("pushStatus").textContent = pushEl.value.trim() ? "Push URL saved to flash!" : "Push URL cleared (local-only mode).";
};
document.getElementById("btnTestPush").onclick = async () => {
  const st = document.getElementById("pushStatus");
  st.textContent = "Sending test push...";
  try {
    const r = await fetch("/api/push_test", { method: "POST", body: "" });
    st.textContent = r.ok ? "Test push sent! Check your phone." : "Save a valid Push URL first.";
  } catch (e) { st.textContent = "Error sending test push."; }
};

document.getElementById("btnDemo").onclick  = () => postCfg({ demo: cur.demo ? 0 : 1 });
document.getElementById("btnBeep").onclick  = () => fetch("/beep");
document.getElementById("btnAlarm").onclick = () => fetch("/alarm");
document.getElementById("btnStop").onclick  = () => fetch("/alarm/stop");

poll();
</script>
</body>
</html>
)HTML";
