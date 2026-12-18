#pragma once

#include <Arduino.h>

static const char INDEX_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="ru">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP Mirtek</title>
<style>
:root{--bg:#0f172a;--card:#1e293b;--muted:#94a3b8;--text:#e2e8f0;--ok:#22c55e;--warn:#f59e0b;--err:#ef4444;--acc:#38bdf8}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--text);font:14px/1.4 system-ui,Segoe UI,Roboto,sans-serif}
header{padding:14px 18px;background:#111c33;display:flex;gap:14px;align-items:center;flex-wrap:wrap;border-bottom:1px solid #334155}
header h1{font-size:18px;margin:0;flex:1}
.pill{padding:4px 10px;border-radius:999px;background:#334155;font-size:12px;white-space:nowrap}
.pill.ok{background:rgba(34,197,94,.2);color:#86efac}.pill.err{background:rgba(239,68,68,.2);color:#fca5a5}
.pill.scan{background:rgba(245,158,11,.2);color:#fcd34d}
main{padding:14px 18px;max-width:1200px;margin:0 auto}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:12px;margin-bottom:16px}
.card{background:var(--card);border:1px solid #334155;border-radius:10px;padding:12px}
.card h2{font-size:12px;text-transform:uppercase;letter-spacing:.06em;color:var(--muted);margin:0 0 8px}
.energy-head{display:flex;align-items:baseline;gap:6px;margin:2px 0 10px}
.energy-val{font-size:30px;font-weight:700;line-height:1.1;letter-spacing:-.01em}
.energy-unit{font-size:13px;color:var(--muted);white-space:nowrap}
.row{display:flex;justify-content:space-between;align-items:baseline;gap:10px;padding:3px 0;border-bottom:1px dashed rgba(148,163,184,.15)}
.row:last-child{border-bottom:0}.row .k{color:var(--muted)}
.row .v{text-align:right;white-space:nowrap}
.u{font-size:12px;color:var(--muted);margin-left:6px;font-weight:400}
td,th{font-variant-numeric:tabular-nums}
.actions{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:16px}
button{background:#334155;color:var(--text);border:1px solid #475569;border-radius:8px;padding:8px 14px;cursor:pointer;font-size:14px}
button:hover{background:#475569}button.primary{background:#0369a1;border-color:#0284c7}button.primary:hover{background:#0284c7}
button.danger{background:#7f1d1d;border-color:#991b1b}
form .fgrid{display:grid;grid-template-columns:repeat(auto-fit,minmax(240px,1fr));gap:10px}
label{display:block;font-size:12px;color:var(--muted);margin-bottom:3px}
input[type=text],input[type=password],input[type=number],select{width:100%;background:#0f172a;border:1px solid #334155;border-radius:7px;color:var(--text);padding:8px 10px}
.profilebar{display:flex;gap:8px;flex-wrap:wrap;align-items:end;margin-bottom:12px}
.profilebar>div{flex:1;min-width:220px}
input[type=file]{color:var(--muted)}.note{font-size:12px;color:var(--muted);margin-top:8px}
#msg{margin:8px 0;color:#86efac}#msg.err{color:#fca5a5}
table{width:100%;border-collapse:collapse}td,th{text-align:left;padding:4px 6px;border-bottom:1px solid rgba(148,163,184,.12)}
</style>
</head>
<body>
<header>
  <h1>ESP Mirtek</h1>
  <span class="pill" id="conn">—</span>
  <span class="pill" id="chan">канал —</span>
  <span class="pill" id="err">—</span>
  <span class="pill" id="rssi">RSSI —</span>
</header>
<main>
  <div class="actions">
    <button class="primary" onclick="pollNow()">Опросить счётчик</button>
    <button onclick="scanNow()">Найти канал</button>
    <button onclick="refresh()">Обновить</button>
  </div>

  <div class="grid">
    <div class="card">
      <h2>Энергия</h2>
      <div class="energy-head"><span class="energy-val" data-f="total_energy" data-d="2">—</span><span class="energy-unit">кВт·ч</span></div>
      <div class="row"><span class="k">Т1</span><span class="v"><span data-f="tariff1" data-d="2">—</span><small class="u">кВт·ч</small></span></div>
      <div class="row"><span class="k">Т2</span><span class="v"><span data-f="tariff2" data-d="2">—</span><small class="u">кВт·ч</small></span></div>
    </div>
    <div class="card">
      <h2>Мгновенные</h2>
      <div class="row"><span class="k">P</span><span class="v"><b data-f="active_power" data-d="0">—</b><small class="u">Вт</small></span></div>
      <div class="row"><span class="k">Q</span><span class="v"><span data-f="reactive_power" data-d="0">—</span><small class="u">вар</small></span></div>
      <div class="row"><span class="k">Частота</span><span class="v"><span data-f="frequency" data-d="2">—</span><small class="u">Гц</small></span></div>
      <div class="row"><span class="k">cos φ</span><span class="v" data-f="cos_phi" data-d="3">—</span></div>
    </div>
    <div class="card">
      <h2>Фазы</h2>
      <table>
        <tr><th></th><th>L1</th><th>L2</th><th>L3</th></tr>
        <tr><td>U, В</td><td data-f="voltage_l1" data-d="2">—</td><td data-f="voltage_l2" data-d="2">—</td><td data-f="voltage_l3" data-d="2">—</td></tr>
        <tr><td>I, А</td><td data-f="current_l1" data-d="3">—</td><td data-f="current_l2" data-d="3">—</td><td data-f="current_l3" data-d="3">—</td></tr>
        <tr><td>P, Вт</td><td data-f="phase_power_l1" data-d="0">—</td><td data-f="phase_power_l2" data-d="0">—</td><td data-f="phase_power_l3" data-d="0">—</td></tr>
        <tr><td>Q, вар</td><td data-f="phase_reactive_power_l1" data-d="0">—</td><td data-f="phase_reactive_power_l2" data-d="0">—</td><td data-f="phase_reactive_power_l3" data-d="0">—</td></tr>
        <tr><td>cos φ</td><td data-f="phase_cos_l1" data-d="3">—</td><td data-f="phase_cos_l2" data-d="3">—</td><td data-f="phase_cos_l3" data-d="3">—</td></tr>
      </table>
      <div class="row"><span class="k">Температура</span><span class="v"><span data-f="meter_temperature" data-d="0">—</span><small class="u">°C</small></span></div>
    </div>
    <div class="card">
      <h2>Диагностика</h2>
      <div class="row"><span class="k">Канал</span><span data-f="channel">—</span></div>
      <div class="row"><span class="k">LQI</span><span data-f="lqi">—</span></div>
      <div class="row"><span class="k">Время счётчика</span><span data-f="meter_time">—</span></div>
      <div class="row"><span class="k">Тип</span><span data-f="meter_role">—</span></div>
      <div class="row"><span class="k">Реле</span><span data-f="relay">—</span></div>
      <div class="row"><span class="k">Пломбы</span><span data-f="seal">—</span></div>
      <div class="row"><span class="k">Питание</span><span class="v"><span data-f="battery_voltage" data-d="2">—</span><small class="u">В</small></span></div>
      <div class="row"><span class="k">Прошивка</span><span data-f="firmware_version">—</span></div>
      <div class="row"><span class="k">Board / Group</span><span data-f="hardware">—</span></div>
      <div class="row"><span class="k">UART модули</span><span data-f="uart_modules">—</span></div>
      <div class="row"><span class="k">Опрос, мс</span><span data-f="duration_ms">—</span></div>
    </div>
  </div>

  <div class="card" style="margin-bottom:16px">
    <h2>Журнал</h2>
    <pre id="log" style="margin:0;max-height:300px;overflow:auto;white-space:pre-wrap;font:12px/1.35 Consolas,monospace;color:#cbd5e1;background:#0f172a;border:1px solid #334155;border-radius:7px;padding:8px">—</pre>
  </div>

  <div class="card">
    <h2>Настройки</h2>
    <form id="cfg" onsubmit="saveCfg(event)">
      <div class="profilebar">
        <div><label>Активный счётчик (профиль)</label><select id="profile_sel" onchange="selectProfile()"></select></div>
        <button type="button" onclick="addProfile()">Добавить счётчик</button>
        <button type="button" class="danger" onclick="deleteProfile()">Удалить счётчик</button>
      </div>
      <div class="fgrid">
        <div><label>Название профиля</label><input type="text" id="profile_name"></div>
        <div><label>Протокол / счётчик</label>
          <select id="protocol" onchange="updateProtocolUi()">
            <option value="0">Миртек (432 МГц)</option>
            <option value="1">Нартис RF433 (433 МГц, старый)</option>
            <option value="2">Нартис RF433-2 (443 МГц)</option>
          </select>
        </div>
        <div><label>Номер / серийный счётчика</label><input type="text" id="meter_address" inputmode="numeric" autocomplete="off"></div>
        <div><label>Сдвиг частоты, Гц (0 — без поправки)</label><input type="number" id="freq_offset_hz" step="1"></div>
        <div><label>Интервал опроса, с</label><input type="number" id="poll_interval_s" min="30"></div>
        <div><label><input type="checkbox" id="scan_all_channels" onchange="toggleScanMode()"> Сканировать все каналы 0–255 (только Миртек; применяется сразу)</label></div>
        <div><label>Wi-Fi SSID</label><input type="text" id="wifi_ssid"></div>
        <div><label>Wi-Fi пароль (пусто — не менять)</label><input type="password" id="wifi_pass" autocomplete="new-password"></div>
        <div><label>MQTT хост</label><input type="text" id="mqtt_host"></div>
        <div><label>MQTT порт</label><input type="number" id="mqtt_port" min="1" max="65535"></div>
        <div><label>MQTT пользователь</label><input type="text" id="mqtt_user"></div>
        <div><label>MQTT пароль (пусто — не менять)</label><input type="password" id="mqtt_pass" autocomplete="new-password"></div>
        <div><label>MQTT префикс топиков</label><input type="text" id="mqtt_prefix"></div>
        <div><label>Имя устройства</label><input type="text" id="hostname"></div>
        <div><label><input type="checkbox" id="mqtt_discovery"> Home Assistant MQTT discovery</label></div>
        <div><label>Логин WebUI</label><input type="text" id="web_user" autocomplete="username"></div>
        <div><label>Пароль WebUI (пусто — не менять)</label><input type="password" id="web_pass" autocomplete="new-password"></div>
      </div>
      <div class="note">Пароли при чтении не отображаются. Смена Wi-Fi требует перезагрузки.</div>
      <div id="msg"></div>
      <div class="actions" style="margin-top:10px">
        <button class="primary" type="submit">Сохранить</button>
        <button type="button" class="danger" onclick="reboot()">Перезагрузить</button>
        <button type="button" class="danger" onclick="resetCfg()">Сбросить настройки</button>
      </div>
    </form>
    <hr style="border-color:#334155;margin:14px 0">
    <h2>Обновление прошивки (OTA)</h2>
    <input type="file" id="fw" accept=".bin">
    <button type="button" onclick="uploadFw()">Залить</button>
    <div id="otamsg" class="note"></div>
  </div>
</main>
<script>
const $ = id => document.getElementById(id);
function fmtNum(v, d) {
  let s = Number(v).toFixed(d);
  const p = s.split('.');
  p[0] = p[0].replace(/\B(?=(\d{3})+(?!\d))/g, '\u00A0');
  return p.join('.');
}
let profiles = [], activeProfile = 0;
const PROTO_NAMES = ['Миртек', 'Нартис RF433', 'Нартис RF433-2'];
function protoName(p) { return PROTO_NAMES[Number(p)] || 'Миртек'; }
async function refresh() {
  try {
    const r = await fetch('/api/status', {cache:'no-store'});
    if (!r.ok) throw new Error('HTTP ' + r.status);
    const s = await r.json();
    const conn = $('conn');
    conn.textContent = s.scanning ? 'ПОИСК КАНАЛА' : (s.online ? 'НА СВЯЗИ' : 'НЕТ СВЯЗИ');
    conn.className = 'pill ' + (s.scanning ? 'scan' : (s.online ? 'ok' : 'err'));
    $('chan').textContent = s.channel ? ('канал ' + s.channel) : (protoName(s.protocol || 0) + ' / RF');
    $('err').textContent = s.error || '—';
    $('rssi').textContent = (s.rssi !== undefined) ? ('RSSI ' + s.rssi + ' dBm') : 'RSSI —';
    document.querySelectorAll('[data-f]').forEach(el => {
      const k = el.dataset.f, v = s[k];
      if (v === undefined || v === null || v === '') { el.textContent = '—'; return; }
      if (typeof v === 'number' && el.dataset.d !== undefined) el.textContent = fmtNum(v, Number(el.dataset.d));
      else el.textContent = v;
    });
    $('rssi').className = 'pill';
    const m = $('msg'), mt = m.textContent;
    if (s.scanning) {
      if (!mt.startsWith('Поиск') && !mt.startsWith('Запущен поиск') && !mt.startsWith('Режим:'))
        showMsg('Поиск канала… идёт перебор ' + (s.channel ?? '—'));
    } else if (mt.startsWith('Запущен поиск') || mt.startsWith('Поиск канала') || mt.startsWith('Режим:')) {
      showMsg(s.online ? ('Поиск завершён: канал ' + s.channel) : 'Поиск завершён: счётчик не отвечает', !s.online);
    }
  } catch (e) {
    $('conn').textContent = 'НЕТ СВЯЗИ С ESP'; $('conn').className = 'pill err';
  }
}
async function loadCfg() {
  try {
    const r = await fetch('/api/config', {cache:'no-store'});
    const c = await r.json();
    ['wifi_ssid','mqtt_host','mqtt_port','mqtt_user','mqtt_prefix','hostname','web_user'].forEach(k => {
      if ($(k) && c[k] !== undefined) $(k).value = c[k];
    });
    $('mqtt_discovery').checked = !!c.mqtt_discovery;
    $('wifi_pass').placeholder = c.wifi_pass_set ? 'задан (пусто — не менять)' : 'не задан';
    $('mqtt_pass').placeholder = c.mqtt_pass_set ? 'задан (пусто — не менять)' : 'не задан';
    $('web_pass').placeholder = c.web_pass_set ? 'задан (пусто — не менять)' : 'не задан';
  } catch (e) {}
}
async function loadProfiles() {
  try {
    const r = await fetch('/api/profiles', {cache:'no-store'});
    const j = await r.json();
    profiles = j.profiles || [];
    activeProfile = j.active || 0;
    const sel = $('profile_sel');
    sel.innerHTML = '';
    profiles.forEach((p, i) => {
      const o = document.createElement('option');
      o.value = i;
      o.textContent = (i === activeProfile ? '● ' : '') + (p.name || ('Счётчик ' + (i + 1))) + ' — ' + protoName(p.protocol);
      if (i === activeProfile) o.selected = true;
      sel.appendChild(o);
    });
    applyProfileToForm(profiles[activeProfile]);
  } catch (e) {}
}
function applyProfileToForm(p) {
  if (!p) return;
  $('profile_name').value = p.name || '';
  $('protocol').value = String(p.protocol || 0);
  $('meter_address').value = p.address || '';
  $('freq_offset_hz').value = p.freq_offset_hz || 0;
  $('poll_interval_s').value = p.poll_interval_s || 300;
  $('scan_all_channels').checked = !!p.scan_all_channels;
  updateProtocolUi();
}
function updateProtocolUi() {
  const p = Number($('protocol').value);
  $('scan_all_channels').disabled = p !== 0;
  $('meter_address').placeholder = p === 0 ? 'номер счётчика Миртек' : '12 цифр с шильдика';
}
async function selectProfile() {
  const idx = Number($('profile_sel').value);
  try {
    await fetch('/api/profiles', {method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify({action:'select', index: idx})});
    await loadProfiles();
    showMsg('Активный счётчик: ' + (profiles[activeProfile]?.name || ''));
    setTimeout(refresh, 300);
  } catch (e) { showMsg('Нет связи с ESP', true); }
}
async function addProfile() {
  try {
    const r = await fetch('/api/profiles', {method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify({action:'add'})});
    const j = await r.json();
    if (!j.ok) { showMsg('Ошибка: ' + (j.error || 'сервер'), true); return; }
    await loadProfiles();
    showMsg('Добавлен профиль — заполните поля и нажмите «Сохранить».');
  } catch (e) { showMsg('Нет связи с ESP', true); }
}
async function deleteProfile() {
  if (profiles.length <= 1) { showMsg('Нельзя удалить единственный профиль', true); return; }
  if (!confirm('Удалить профиль «' + (profiles[activeProfile]?.name || '') + '»?')) return;
  try {
    await fetch('/api/profiles', {method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify({action:'delete', index: activeProfile})});
    await loadProfiles();
    showMsg('Профиль удалён.');
    setTimeout(refresh, 300);
  } catch (e) { showMsg('Нет связи с ESP', true); }
}
async function refreshLogs() {
  try {
    const r = await fetch('/api/logs', {cache:'no-store'});
    const j = await r.json();
    const el = $('log');
    const text = (j.lines || []).join('\n') || '—';
    if (el.textContent !== text) {
      el.textContent = text;
      el.scrollTop = el.scrollHeight;
    }
  } catch (e) {}
}
function showMsg(t, err) { const m = $('msg'); m.textContent = t; m.className = err ? 'err' : ''; }
async function post(path) {
  const r = await fetch(path, {method:'POST'});
  return await r.json();
}
async function pollNow() {
  showMsg('Запрос опроса отправлен…');
  await post('/api/poll');
  setTimeout(refresh, 300);
}
async function scanNow() {
  showMsg('Запущен поиск канала…');
  await post('/api/scan');
  setTimeout(refresh, 300);
}
async function toggleScanMode() {
  if ($('scan_all_channels').disabled) return;
  const all = $('scan_all_channels').checked;
  try {
    const r = await fetch('/api/config', {
      method:'POST',
      headers:{'Content-Type':'application/json'},
      body: JSON.stringify({scan_all_channels: all})
    });
    const j = await r.json();
    if (!j.ok) { showMsg('Ошибка: ' + (j.error || 'сервер'), true); return; }
  } catch (e) { showMsg('Нет связи с ESP', true); return; }
  showMsg(all ? 'Режим: все каналы 0–255, поиск запущен' : 'Режим: сетка 45 каналов, поиск запущен');
  setTimeout(refresh, 300);
}
async function saveCfg(ev) {
  ev.preventDefault();
  const body = {
    profile_name: $('profile_name').value,
    protocol: Number($('protocol').value) || 0,
    meter_address: $('meter_address').value.trim(),
    freq_offset_hz: Number($('freq_offset_hz').value) || 0,
    poll_interval_s: Number($('poll_interval_s').value) || 300,
    wifi_ssid: $('wifi_ssid').value,
    mqtt_host: $('mqtt_host').value,
    mqtt_port: Number($('mqtt_port').value) || 1883,
    mqtt_user: $('mqtt_user').value,
    mqtt_prefix: $('mqtt_prefix').value,
    hostname: $('hostname').value,
    mqtt_discovery: $('mqtt_discovery').checked,
    scan_all_channels: $('scan_all_channels').checked,
    web_user: $('web_user').value
  };
  if ($('wifi_pass').value) body.wifi_pass = $('wifi_pass').value;
  if ($('mqtt_pass').value) body.mqtt_pass = $('mqtt_pass').value;
  if ($('web_pass').value) body.web_pass = $('web_pass').value;
  const r = await fetch('/api/config', {method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify(body)});
  const j = await r.json();
  if (j.ok) {
    let m = 'Сохранено.';
    if (j.reboot_required) m += ' Перезагрузите устройство для смены Wi-Fi.';
    if (j.auth_changed) m += ' Логин/пароль WebUI изменены — войдите заново.';
    showMsg(m);
    $('wifi_pass').value = ''; $('mqtt_pass').value = ''; $('web_pass').value = '';
    loadCfg(); loadProfiles();
  } else showMsg('Ошибка: ' + (j.error || 'сервер'), true);
}
async function reboot() {
  if (!confirm('Перезагрузить ESP?')) return;
  try { await post('/api/restart'); } catch (e) {}
  showMsg('Перезагрузка…');
}
async function resetCfg() {
  if (!confirm('Сбросить ВСЕ настройки (Wi-Fi, MQTT, счётчик, логин/пароль) и перезагрузить?')) return;
  try { await fetch('/api/reset', {method:'POST'}); } catch (e) {}
  showMsg('Настройки сброшены, устройство перезагружается. Подключитесь к точке Mirtek-ESP-XXXX / mirtek1234 и откройте 192.168.4.1');
}
async function uploadFw() {
  const f = $('fw').files[0];
  if (!f) { $('otamsg').textContent = 'Выберите .bin файл'; return; }
  $('otamsg').textContent = 'Загрузка…';
  try {
    const fd = new FormData();
    fd.append('firmware', f);
    const r = await fetch('/api/ota', {method:'POST', body: fd});
    const t = await r.text();
    $('otamsg').textContent = t || (r.ok ? 'OK, устройство перезагружается' : 'Ошибка');
  } catch (e) { $('otamsg').textContent = 'Загрузка прошла, устройство перезагружается'; }
}
loadProfiles(); loadCfg(); refresh(); refreshLogs(); setInterval(refresh, 1500); setInterval(refreshLogs, 1000);
</script>
</body>
</html>
)HTML";
