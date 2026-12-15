#pragma once
#include <Arduino.h>

static const char WEB_PAGE[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="vi">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Vườn rau – Node 3</title>
<style>
  :root{--bg:#f3f6f2;--card:#fff;--ink:#1f2d1f;--muted:#6b7a6b;--ok:#2e7d32;--warn:#e65100;--bad:#c62828;--accent:#388e3c}
  *{box-sizing:border-box}
  body{margin:0;font-family:system-ui,-apple-system,"Segoe UI",Roboto,sans-serif;background:var(--bg);color:var(--ink)}
  header{padding:16px 20px;background:var(--accent);color:#fff}
  header h1{margin:0;font-size:1.25rem} header small{opacity:.85}
  main{max-width:720px;margin:0 auto;padding:16px;display:grid;gap:14px}
  .grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(140px,1fr));gap:12px}
  .card{background:var(--card);border-radius:12px;padding:14px;box-shadow:0 1px 3px rgba(0,0,0,.08)}
  .label{font-size:.8rem;color:var(--muted)}
  .value{font-size:1.6rem;font-weight:600;margin-top:4px}
  .unit{font-size:.9rem;color:var(--muted);font-weight:400}
  .row{display:flex;align-items:center;justify-content:space-between;gap:10px;padding:10px 0}
  .row+.row{border-top:1px solid #eee}
  button{border:0;border-radius:999px;padding:10px 18px;font-size:1rem;font-weight:600;cursor:pointer;min-width:110px;background:#e0e0e0;color:#333}
  button.on{background:var(--ok);color:#fff}
  button:disabled{opacity:.5;cursor:wait}
  .pill{display:inline-block;padding:2px 10px;border-radius:999px;font-size:.8rem;font-weight:600;background:#eee}
  .pill.ok{background:#e8f5e9;color:var(--ok)} .pill.warn{background:#fff3e0;color:var(--warn)} .pill.bad{background:#ffebee;color:var(--bad)}
  #banner{display:none;padding:10px 14px;border-radius:10px;font-size:.9rem}
  #banner.warn{display:block;background:#fff3e0;color:var(--warn)}
  #banner.bad{display:block;background:#ffebee;color:var(--bad)}
  table{width:100%;font-size:.9rem;border-collapse:collapse} td{padding:5px 0} td:last-child{text-align:right;color:var(--muted)}
  footer{text-align:center;font-size:.75rem;color:var(--muted);padding:8px}
  @media(max-width:480px){.value{font-size:1.35rem}}
</style>
</head>
<body>
<header><h1>🌱 Vườn rau – Node 3</h1><small>Giám sát khí hậu · truy cập cục bộ trong mạng LAN</small></header>
<main>
  <div id="banner"></div>

  <div class="grid">
    <div class="card"><div class="label">Nhiệt độ</div><div class="value"><span id="temp">--</span> <span class="unit">°C</span></div></div>
    <div class="card"><div class="label">Độ ẩm không khí</div><div class="value"><span id="humi">--</span> <span class="unit">%</span></div></div>
    <div class="card"><div class="label">Ánh sáng</div><div class="value"><span id="light">--</span> <span class="unit">%</span></div></div>
    <div class="card"><div class="label">Độ ẩm đất (Node 1)</div><div class="value"><span id="soil">--</span> <span class="unit">%</span></div></div>
    </div>

  <div class="card">
    <div class="row">
      <div><b>Quạt</b><div class="label">Tự bật khi nhiệt độ &gt; <span id="tmax">--</span> °C</div></div>
      <button id="btnFan" onclick="toggle('fan')">--</button>
    </div>
    <div class="row">
      <div><b>Đèn</b><div class="label">Tự bật khi ánh sáng &lt; <span id="lmin">--</span> %</div></div>
      <button id="btnLamp" onclick="toggle('lamp')">--</button>
    </div>
        <div class="row">
      <div><b>Bơm (Node 1)</b><div class="label">Tự tưới khi đất &lt; <span id="smin">--</span> %</div></div>
      <button id="btnPump" onclick="togglePump()">--</button>
    </div>
  </div>

  <div class="card">
    <table>
      <tr><td>Kết nối CoreIOT</td><td><span id="mqtt" class="pill">--</span></td></tr>
      <tr><td>Cảm biến DHT20</td><td><span id="sensor" class="pill">--</span></td></tr>
      <tr><td>Wi-Fi RSSI</td><td id="rssi">--</td></tr>
      <tr><td>Địa chỉ IP</td><td id="ip">--</td></tr>
      <tr><td>Thời gian chạy</td><td id="uptime">--</td></tr>
      <tr><td>Firmware</td><td id="fw">--</td></tr>
    </table>
  </div>
  <footer>Cập nhật lúc <span id="updated">--</span></footer>
</main>

<script>
let state = {};
const $ = id => document.getElementById(id);
const fmt = v => (v === null || v === undefined) ? '--' : v;

function fmtUptime(s) {
  const d = Math.floor(s / 86400), h = Math.floor(s % 86400 / 3600), m = Math.floor(s % 3600 / 60);
  return (d ? d + ' ngày ' : '') + h + ' giờ ' + m + ' phút';
}
function pill(el, cls, text) { el.className = 'pill ' + cls; el.textContent = text; }
function setBtn(el, on) { el.textContent = on ? 'Đang BẬT' : 'Đang TẮT'; el.classList.toggle('on', !!on); }
function banner(cls, text) { const b = $('banner'); b.className = cls; b.textContent = text; }

function render(s) {
  state = s;
  $('temp').textContent  = fmt(s.temp);
  $('humi').textContent  = fmt(s.humi);
  $('light').textContent = fmt(s.light);
  $('tmax').textContent  = fmt(s.temp_max);
  $('lmin').textContent  = fmt(s.light_min);
  setBtn($('btnFan'),  s.fan);
  setBtn($('btnLamp'), s.lamp);

  pill($('mqtt'),   s.mqtt ? 'ok' : 'bad', s.mqtt ? 'Đã kết nối' : 'Mất kết nối');
  pill($('sensor'), s.sensor_ok ? 'ok' : 'bad', s.sensor_ok ? 'Bình thường' : 'Lỗi đọc');
  $('rssi').textContent   = s.wifi_rssi + ' dBm';
  $('ip').textContent     = fmt(s.ip);
  $('uptime').textContent = fmtUptime(s.uptime || 0);
  $('fw').textContent     = fmt(s.fw);
  $('updated').textContent = new Date().toLocaleTimeString('vi-VN');
  if (!s.mqtt) banner('warn', 'Mất kết nối CoreIOT – vẫn điều khiển được tại chỗ, nhưng RuleChain tạm ngừng.');
  else         banner('', '');
  $('soil').textContent = s.n1_known ? fmt(s.n1_soil) : '--';
  $('smin').textContent = fmt(s.soil_min);
  setBtn($('btnPump'), s.n1_pump);
  $('btnPump').disabled = !s.mqtt;          // mất CoreIOT thì không gửi được lệnh tới Node 1
}

async function refresh() {
  try {
    const r = await fetch('/api/state', { cache: 'no-store' });
    if (!r.ok) throw new Error(r.status);
    render(await r.json());
  } catch (e) {
    banner('bad', 'Không liên lạc được với Node 3 – kiểm tra thiết bị và mạng Wi-Fi.');
  }
}

async function post(url) {
  const btns = document.querySelectorAll('button');
  btns.forEach(b => b.disabled = true);
  try {
    const r = await fetch(url, { method: 'POST' });
    if (r.ok) render(await r.json());
    else banner('bad', 'Lệnh bị từ chối (mã ' + r.status + ').');
  } catch (e) {
    banner('bad', 'Không gửi được lệnh tới Node 3.');
    } finally {
    btns.forEach(b => b.disabled = false);
    $('btnPump').disabled = !state.mqtt;
  }

function toggle(dev)  { post('/api/' + dev + '?on=' + (state[dev] ? 0 : 1)); }
function togglePump() { post('/api/pump?on=' + (state.n1_pump ? 0 : 1)); }
refresh();
setInterval(refresh, 2000);
</script>
</body>
</html>
)rawliteral";