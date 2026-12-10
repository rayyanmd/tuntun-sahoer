#pragma once
// Web debugger page (debug build only). Self-contained: the phone has no internet on the board's AP.
static const char kDebugPage[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<title>Tuntun Sahoer debugger</title>
<style>
:root{
  --bg:#E9EDF0; --panel:#F7F9FA; --ink:#14202B; --muted:#5B6873; --rule:#C9D1D7;
  --floor:#1F5FBF; --none:#0E7C66; --obstacle:#E8B400; --dropoff:#C8233A; --fast:#6C2BD9;
}
*{box-sizing:border-box}
html,body{margin:0;background:var(--bg);color:var(--ink);
  font:15px/1.4 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif;font-variant-numeric:tabular-nums}
main{max-width:560px;margin:0 auto;padding:env(safe-area-inset-top) 0 24px}
.cam{position:relative;background:#000;aspect-ratio:4/3}
.cam img,.cam canvas{position:absolute;inset:0;width:100%;height:100%}
.cam img{object-fit:fill}
.cam .note{position:absolute;inset:0;display:flex;align-items:center;justify-content:center;
  color:#fff;padding:24px;text-align:center}
.strip{display:flex;justify-content:space-between;align-items:baseline;padding:12px 16px;
  color:#fff;background:var(--none);transition:background-color .15s}
.strip b{font-size:28px;font-weight:700;letter-spacing:-.01em}
.strip span{font-size:17px;font-weight:600}
.strip.obstacle{background:var(--obstacle);color:var(--ink)}
.strip.dropoff{background:var(--dropoff)}
.strip.fast{background:var(--fast)}
.strip.offline{background:var(--muted)}
#tape{display:block;width:100%;height:170px;background:var(--panel);border-bottom:1px solid var(--rule)}
section{padding:14px 16px 4px}
h2{font-size:13px;font-weight:600;color:var(--muted);margin:0 0 6px}
dl{display:grid;grid-template-columns:repeat(3,1fr);gap:10px 12px;margin:0 0 10px}
dl div{min-width:0}
dt{font-size:12px;color:var(--muted)}
dd{margin:0;font-size:17px;font-weight:600;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
dd.wide{white-space:normal}
.span2{grid-column:span 2}.span3{grid-column:span 3}
.bad{color:var(--dropoff)}
ul{list-style:none;margin:0 0 10px;padding:0}
li{display:flex;justify-content:space-between;padding:6px 0;border-top:1px solid var(--rule)}
li:first-child{border-top:0}
.empty{color:var(--muted)}
.grid4{display:grid;grid-template-columns:1fr 1fr;gap:8px}
.grid4 button{margin:0}
.probs li{display:grid;grid-template-columns:7.5em 1fr 3em;align-items:center;gap:10px}
.bar{height:10px;background:var(--rule);border-radius:5px;overflow:hidden}
.bar i{display:block;height:100%;background:var(--ink)}
.probs li.top .bar i{background:var(--floor)}
.probs li.top span{font-weight:700}
code{font-size:13px}
.hint{margin:0 0 10px;color:var(--muted);font-size:14px;max-width:60ch}
button{font:inherit;font-weight:600;color:#fff;background:var(--floor);border:0;border-radius:10px;
  padding:12px 18px;min-height:44px;margin-bottom:12px}
button:disabled{background:var(--muted)}
button:focus-visible{outline:3px solid var(--ink);outline-offset:2px}
@media (prefers-reduced-motion:reduce){.strip{transition:none}}
</style>
</head>
<body>
<main>
  <div class="cam">
    <img id="stream" alt="Camera view">
    <canvas id="overlay"></canvas>
    <div class="note" id="camnote">Connecting to camera…</div>
  </div>
  <div class="strip offline" id="strip"><b id="hz">Connecting</b><span id="dist">–</span></div>
  <canvas id="tape" aria-label="Distance over the last 10 seconds"></canvas>

  <section>
    <dl>
      <div><dt>Floor</dt><dd id="floor">–</dd></div>
      <div><dt>Closing speed</dt><dd id="speed">–</dd></div>
      <div><dt>Sensor cycle</dt><dd id="loop">–</dd></div>
      <div><dt>Playing</dt><dd id="playing">–</dd></div>
      <div class="span2"><dt>Last said</dt><dd id="phrase" class="wide">–</dd></div>
      <div><dt>Floor learned</dt><dd id="baseline">–</dd></div>
      <div><dt>Echo</dt><dd id="sensor">–</dd></div>
      <div><dt>Button</dt><dd id="button">–</dd></div>
    </dl>
  </section>

  <section>
    <h2>Record sensor data</h2>
    <p class="hint">Hold the device still, then record. The file goes to your Downloads; send it for diagnosis.</p>
    <button id="rec" type="button">Record 20 seconds</button>
    <dl id="recsum" hidden>
      <div><dt>Readings</dt><dd id="r-n">–</dd></div>
      <div><dt>No echo</dt><dd id="r-none">–</dd></div>
      <div><dt>Noisy pulses</dt><dd id="r-noisy">–</dd></div>
      <div><dt>Raw min–max</dt><dd id="r-range">–</dd></div>
      <div><dt>Big jumps</dt><dd id="r-jumps">–</dd></div>
      <div><dt>Hazard time</dt><dd id="r-hz">–</dd></div>
    </dl>
  </section>

  <section>
    <h2>What the model sees</h2>
    <ul id="dets" class="probs"><li class="empty">No model installed yet</li></ul>
  </section>

  <section>
    <h2>Collect training photos</h2>
    <p class="hint">Point the device the way it is worn, then save the current camera frame under the right class. Files are named for Edge Impulse (e.g. <code>human.1733…jpg</code>).</p>
    <div class="grid4">
      <button type="button" data-cls="human">Human</button>
      <button type="button" data-cls="car">Mobil</button>
      <button type="button" data-cls="motorcycle">Motor</button>
      <button type="button" data-cls="clear">Lainnya</button>
    </div>
    <p class="hint" id="capnote" aria-live="polite"></p>
  </section>

  <section>
    <h2>Board</h2>
    <dl>
      <div><dt>Model</dt><dd id="model">–</dd></div>
      <div><dt>Inference</dt><dd id="infer">–</dd></div>
      <div><dt>Frames</dt><dd id="fps">–</dd></div>
      <div><dt>Free RAM</dt><dd id="heap">–</dd></div>
      <div><dt>Free PSRAM</dt><dd id="psram">–</dd></div>
      <div><dt>Phones</dt><dd id="clients">–</dd></div>
      <div class="span2"><dt>Last restart</dt><dd id="reset">–</dd></div>
      <div><dt>Uptime</dt><dd id="uptime">–</dd></div>
    </dl>
  </section>
</main>
<script>
(() => {
  const $ = id => document.getElementById(id);
  const css = n => getComputedStyle(document.documentElement).getPropertyValue(n).trim();
  const HZ = {none:'Clear', obstacle:'Obstacle', dropoff:'Drop-off', fast:'Fast object'};
  const PLAY = {idle:'Nothing', camera:'Announcement', priority:'Message', obstacle:'Obstacle beep', dropoff:'Drop-off warning', fast:'Fast beeps'};
  const LBL = {human:'Human', car:'Mobil', motorcycle:'Motor', obstacle:'Obstacle', stairs_up:'Stairs up', stairs_down:'Stairs down', clear:'Lainnya'};
  const MAX_M = 4, HISTORY_MS = 10000, OBSTACLE_M = 1.5, BAND_M = 0.25;
  let last = null, history = [], inflight = false, offline = false;

  // ---- camera stream ----
  const img = $('stream'), note = $('camnote');
  const streamUrl = () => `${location.protocol}//${location.hostname}:81/stream?t=${Date.now()}`;
  img.onload = () => { note.hidden = true; };
  img.onerror = () => { note.hidden = false; note.textContent = 'Camera stream lost. Reconnecting…'; setTimeout(() => img.src = streamUrl(), 1000); };
  img.src = streamUrl();
  const reconnectStream = () => { note.hidden = false; note.textContent = 'Reconnecting camera…'; img.src = streamUrl(); };
  // A dropped MJPEG stream often just freezes without an error event: tap the view to reconnect.
  document.querySelector('.cam').addEventListener('click', reconnectStream);

  // ---- overlay: model crop + boxes ----
  const ov = $('overlay'), octx = ov.getContext('2d');
  function drawOverlay(s) {
    const w = ov.clientWidth, h = ov.clientHeight, dpr = devicePixelRatio || 1;
    if (ov.width !== w * dpr) { ov.width = w * dpr; ov.height = h * dpr; }
    octx.setTransform(dpr, 0, 0, dpr, 0, 0);
    octx.clearRect(0, 0, w, h);
    // The model sees the centre square of the 320x240 frame: x 40..280.
    const cx = w * 40 / 320, cw = w * 240 / 320;
    octx.fillStyle = 'rgba(0,0,0,.35)';
    octx.fillRect(0, 0, cx, h); octx.fillRect(cx + cw, 0, w - cx - cw, h);
    octx.strokeStyle = 'rgba(255,255,255,.6)'; octx.lineWidth = 1; octx.strokeRect(cx + .5, .5, cw - 1, h - 1);
    if (!s || !s.model || !s.dets.length) return;
    const top = s.dets.reduce((a, b) => b.conf > a.conf ? b : a);
    const text = `${LBL[top.label] || top.label} ${top.conf.toFixed(2)}`;
    octx.font = '700 18px system-ui,sans-serif';
    const tw = octx.measureText(text).width + 16;
    octx.fillStyle = top.label === 'clear' ? css('--none') : (top.label === 'human' || top.label === 'car' || top.label === 'motorcycle') ? css('--obstacle') : css('--dropoff');
    octx.fillRect(cx + 8, 8, tw, 30);
    octx.fillStyle = (top.label === 'human' || top.label === 'car' || top.label === 'motorcycle') ? css('--ink') : '#fff';
    octx.fillText(text, cx + 16, 29);
  }

  // ---- range waterfall: distance across, time downward ----
  const tape = $('tape'), tctx = tape.getContext('2d');
  function drawTape(s) {
    const w = tape.clientWidth, h = tape.clientHeight, dpr = devicePixelRatio || 1;
    if (tape.width !== w * dpr) { tape.width = w * dpr; tape.height = h * dpr; }
    tctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    tctx.clearRect(0, 0, w, h);
    const pad = 16, axisY = 22, plotH = h - axisY - 6;
    const X = m => pad + Math.min(Math.max(m, 0), MAX_M) / MAX_M * (w - 2 * pad);
    const now = performance.now();
    // floor band
    if (s) {
      tctx.fillStyle = 'rgba(31,95,191,.16)';
      tctx.fillRect(X(s.floor - BAND_M), axisY, X(s.floor + BAND_M) - X(s.floor - BAND_M), plotH);
      tctx.fillStyle = css('--floor'); tctx.fillRect(X(s.floor) - 1, axisY, 2, plotH);
    }
    // obstacle threshold
    tctx.strokeStyle = css('--obstacle'); tctx.lineWidth = 2; tctx.setLineDash([5, 4]);
    tctx.beginPath(); tctx.moveTo(X(OBSTACLE_M), axisY); tctx.lineTo(X(OBSTACLE_M), axisY + plotH); tctx.stroke();
    tctx.setLineDash([]);
    // axis
    tctx.fillStyle = css('--muted'); tctx.font = '12px system-ui,sans-serif'; tctx.textAlign = 'center';
    for (let m = 0; m <= MAX_M; m++) tctx.fillText(m === 0 ? '0 m' : m, X(m), 14);
    tctx.fillText('1.5', X(OBSTACLE_M), 14);
    // history
    history = history.filter(p => now - p.t < HISTORY_MS);
    for (const p of history) {
      const age = (now - p.t) / HISTORY_MS, y = axisY + age * plotH;
      tctx.globalAlpha = 1 - age * 0.8;
      tctx.fillStyle = p.d < 0 ? css('--dropoff') : css('--ink');
      if (p.d < 0) tctx.fillRect(w - pad - 3, y - 1, 6, 2);
      else { tctx.beginPath(); tctx.arc(X(p.d), y, 2.2, 0, 7); tctx.fill(); }
    }
    tctx.globalAlpha = 1;
    // current reading
    if (s && s.dist >= 0) {
      tctx.fillStyle = css('--ink'); tctx.beginPath(); tctx.arc(X(s.dist), axisY + 6, 7, 0, 7); tctx.fill();
    }
  }

  // ---- telemetry ----
  const m = v => v < 0 ? 'no echo' : `${v.toFixed(2)} m`;
  const kb = v => `${Math.round(v / 1024)} KB`;
  function render(s) {
    const strip = $('strip');
    strip.className = 'strip ' + s.hazard;
    $('hz').textContent = HZ[s.hazard] || s.hazard;
    $('dist').textContent = m(s.dist);
    $('floor').textContent = `${s.floor.toFixed(2)} m`;
    $('speed').textContent = `${s.speed.toFixed(1)} m/s`;
    $('loop').textContent = `${s.loopMs} ms`; $('loop').className = s.loopMs > 50 ? 'bad' : '';
    $('playing').textContent = PLAY[s.playing] || s.playing;
    $('phrase').textContent = s.lastPhrase ? `“${s.lastPhrase}”` : 'Nothing yet';
    $('baseline').textContent = s.baseline ? 'Yes' : 'Learning';
    $('sensor').textContent = s.sensorFail ? 'Not working' : 'OK'; $('sensor').className = s.sensorFail ? 'bad' : '';
    $('button').textContent = s.buttonMs ? `${Math.round((s.t - s.buttonMs) / 1000)} s ago` : 'Not pressed';
    $('model').textContent = s.model ? 'Installed' : 'None yet';
    $('infer').textContent = s.model ? `${s.inferMs} ms` : '–';
    $('fps').textContent = `${s.fps.toFixed(1)} fps`;
    $('heap').textContent = kb(s.heap); $('psram').textContent = kb(s.psram);
    $('clients').textContent = s.clients;
    $('reset').textContent = s.reset; $('reset').className = s.reset === 'brownout' ? 'bad' : '';
    $('uptime').textContent = `${Math.floor(s.t / 60000)}m ${Math.floor(s.t / 1000) % 60}s`;
    const ul = $('dets');
    if (!s.model) { ul.innerHTML = '<li class="empty">No model installed yet</li>'; }
    else {
      // only the classes the installed model outputs, in a fixed display order
      const rank = ['human', 'car', 'motorcycle', 'obstacle', 'stairs_up', 'stairs_down', 'clear'];
      const order = [...new Set(s.dets.map(d => d.label))].sort((a, b) => rank.indexOf(a) - rank.indexOf(b));
      const by = Object.fromEntries(s.dets.map(d => [d.label, d.conf]));
      const best = s.dets.length ? s.dets.reduce((a, b) => b.conf > a.conf ? b : a).label : null;
      ul.replaceChildren(...order.map(k => {
        const li = document.createElement('li'), v = by[k] || 0;
        li.className = k === best ? 'top' : '';
        li.innerHTML = '<span></span><div class="bar"><i></i></div><b></b>';
        li.children[0].textContent = LBL[k];
        li.children[1].firstChild.style.width = `${Math.round(v * 100)}%`;
        li.children[2].textContent = v.toFixed(2);
        return li;
      }));
    }
  }

  async function poll() {
    if (inflight) return;
    inflight = true;
    const ctl = new AbortController(), timer = setTimeout(() => ctl.abort(), 1500);
    try {
      const r = await fetch('/status', {cache:'no-store', signal: ctl.signal});
      last = await r.json();
      if (offline) { offline = false; reconnectStream(); }  // Wi-Fi came back: the old stream is dead
      history.push({t: performance.now(), d: last.dist});
      render(last);
    } catch (e) {
      offline = true;
      $('strip').className = 'strip offline'; $('hz').textContent = 'Board not reachable'; $('dist').textContent = 'Check Wi-Fi';
    } finally { clearTimeout(timer); inflight = false; }
  }

  // ---- recorder: every raw ultrasonic cycle for 20 s, downloaded as JSON ----
  const COLS = ['idx','t','widthUs','edges','rises','rawCm','filtCm','floorCm','speedCms','hazard','playing'];
  const HZ_IDX = ['none','obstacle','dropoff','fast'];
  $('rec').addEventListener('click', async () => {
    const btn = $('rec'); btn.disabled = true;
    let after = 0, rows = [];
    try { after = (await (await fetch('/raw?after=0', {cache:'no-store'})).json()).next; } catch (e) {}
    const start = Date.now(), status0 = last;
    while (Date.now() - start < 20000) {
      btn.textContent = `Recording… ${Math.ceil((20000 - (Date.now() - start)) / 1000)} s`;
      try {
        const j = await (await fetch(`/raw?after=${after}`, {cache:'no-store'})).json();
        rows.push(...j.s); after = j.next;
      } catch (e) {}
      await new Promise(r => setTimeout(r, 400));
    }
    const file = {device:'tuntun-sahoer', recordedAt:new Date().toISOString(), columns:COLS, status:status0, samples:rows};
    const a = document.createElement('a');
    a.href = URL.createObjectURL(new Blob([JSON.stringify(file)], {type:'application/json'}));
    a.download = `tuntun-sensor-${Date.now()}.json`; document.body.appendChild(a); a.click(); a.remove();
    // on-page summary
    const n = rows.length, raw = rows.map(r => r[5]), valid = raw.filter(v => v >= 0);
    const noisy = rows.filter(r => r[3] > 2 || r[4] > 1).length;
    let jumps = 0; for (let i = 1; i < valid.length; i++) if (Math.abs(valid[i] - valid[i-1]) > 30) jumps++;
    const hz = {}; rows.forEach(r => hz[HZ_IDX[r[9]]] = (hz[HZ_IDX[r[9]]] || 0) + 1);
    const pct = v => n ? `${Math.round(v * 100 / n)}%` : '–';
    $('r-n').textContent = n;
    $('r-none').textContent = pct(n - valid.length);
    $('r-noisy').textContent = pct(noisy);
    $('r-range').textContent = valid.length ? `${Math.min(...valid)}–${Math.max(...valid)} cm` : 'none';
    $('r-jumps').textContent = jumps;
    $('r-hz').textContent = Object.entries(hz).map(([k, v]) => `${k} ${pct(v)}`).join(', ');
    $('recsum').hidden = false;
    btn.disabled = false; btn.textContent = 'Record 20 seconds';
  });

  // ---- training photo capture ----
  document.querySelectorAll('[data-cls]').forEach(b => b.addEventListener('click', async () => {
    const cls = b.dataset.cls, capnote = $('capnote');
    try {
      const r = await fetch(`/capture?t=${Date.now()}`, {cache:'no-store'});
      if (!r.ok) throw new Error(await r.text());
      const a = document.createElement('a');
      a.href = URL.createObjectURL(await r.blob());
      a.download = `${cls}.${Date.now()}.jpg`; document.body.appendChild(a); a.click(); a.remove();
      counts[cls] = (counts[cls] || 0) + 1;
      capnote.textContent = `Saved ${LBL[cls]}. This session: ` + Object.entries(counts).map(([k, v]) => `${LBL[k]} ${v}`).join(', ');
    } catch (e) { capnote.textContent = `Photo not saved: ${e.message || 'camera not reachable'}`; }
  }));
  const counts = {};

  function frame() { drawOverlay(last); drawTape(last); requestAnimationFrame(frame); }
  setInterval(poll, 200); poll(); requestAnimationFrame(frame);
})();
</script>
</body>
</html>
)HTML";
