#pragma once
#include <Arduino.h>

const char WEB_UI_SHARED_HEAD[] PROGMEM = R"HTML(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Hot Tub Controller</title>
<style>
:root{--bg:#0f172a;--card:#1e293b;--bd:#334155;--tx:#f8fafc;--mu:#94a3b8;--ac:#38bdf8;--on:#f59e0b;--ok:#22c55e;--err:#ef4444;}
*{box-sizing:border-box}
body{margin:0;font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--tx);padding-bottom:40px}
nav{background:#020617;border-bottom:1px solid var(--bd);padding:12px 16px;display:flex;align-items:center;justify-content:space-between;flex-wrap:wrap;gap:10px}
nav .brand{font-weight:700;font-size:1.05rem;color:var(--ac)}
nav .links{display:flex;gap:8px}
nav a{color:var(--mu);text-decoration:none;padding:6px 12px;border-radius:8px;font-size:.9rem}
nav a.active,nav a:hover{background:var(--card);color:var(--tx)}
.wrap{max-width:860px;margin:18px auto;padding:0 14px;display:grid;gap:14px}
.card{background:var(--card);border:1px solid var(--bd);border-radius:12px;padding:16px}
.card h2{margin:0 0 12px;font-size:1.05rem;color:var(--ac)}
.grid2{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:12px}
.stat{background:rgba(15,23,42,.55);border:1px solid var(--bd);border-radius:10px;padding:12px}
.stat .lbl{font-size:.78rem;color:var(--mu);text-transform:uppercase}
.stat .val{font-size:1.55rem;font-weight:700;margin-top:4px}
.badge{display:inline-block;padding:4px 10px;border-radius:999px;font-size:.8rem;font-weight:600;background:var(--bd)}
.badge.heat{background:var(--on);color:#000}.badge.ok{background:var(--ok);color:#000}.badge.err{background:var(--err);color:#fff}
.banner{display:none;padding:12px 14px;border-radius:10px;font-weight:600;margin-bottom:4px}
.banner.err{background:rgba(239,68,68,.18);border:1px solid var(--err);color:#fecaca}
.banner.frz{background:rgba(56,189,248,.18);border:1px solid var(--ac);color:#bae6fd}
.row{display:flex;flex-wrap:wrap;gap:8px;align-items:center}
button{background:#0f172a;color:var(--tx);border:1px solid var(--bd);padding:10px 14px;border-radius:9px;font-size:.92rem;cursor:pointer;font-weight:600}
button:hover{border-color:var(--ac)}
button.on{background:var(--on);color:#000;border-color:var(--on)}
button.pri{background:#0284c7;border-color:#0284c7;color:#fff}
button.danger{background:#b91c1c;border-color:#ef4444;color:#fff}
input,select,textarea{background:#0f172a;color:var(--tx);border:1px solid var(--bd);border-radius:8px;padding:8px 10px;font-size:.9rem;width:100%}
label{display:block;font-size:.82rem;color:var(--mu);margin:8px 0 4px}
.chk{display:flex;align-items:center;gap:8px;margin:8px 0;font-size:.9rem;color:var(--tx)}
.chk input{width:auto}
#console{font-family:monospace;font-size:.8rem;height:260px;resize:vertical;white-space:pre}
.small{font-size:.82rem;color:var(--mu)}
#modalBg{display:none;position:fixed;inset:0;background:rgba(2,6,23,.72);align-items:center;justify-content:center;z-index:99;padding:16px}
#modalBox{background:var(--card);border:1px solid var(--ac);border-radius:12px;padding:20px;max-width:360px;width:100%;text-align:center;box-shadow:0 20px 40px rgba(0,0,0,.5)}
#modalBox h3{margin:0 0 8px;color:var(--ac)}#modalBox p{margin:0 0 16px;color:var(--tx)}
</style>
</head>
<body>
<div id="modalBg" onclick="if(event.target===this)closeModal()"><div id="modalBox"><h3 id="modalTitle">Saved</h3><p id="modalMsg"></p><button class="pri" onclick="closeModal()">OK</button></div></div>
<nav>
  <span class="brand" id="navBrand">Hot Tub Controller</span>
  <div class="links">
    <a href="/" id="nav-ctrl">Control</a>
    <a href="/graph" id="nav-graph">Graph</a>
    <a href="/settings" id="nav-cfg">Configuration</a>
    <a href="/system" id="nav-sys">System &amp; OTA</a>
  </div>
</nav>
<script>
function showModal(t,m){ document.getElementById('modalTitle').innerText=t; document.getElementById('modalMsg').innerText=m; document.getElementById('modalBg').style.display='flex'; }
function closeModal(){ document.getElementById('modalBg').style.display='none'; }
function setBrand(name){ if(name){ document.getElementById('navBrand').innerText=name; document.title=name; } }
fetch('/api/status').then(r=>r.json()).then(d=>setBrand(d.deviceName)).catch(()=>{});
</script>
)HTML";

const char WEB_UI_CONTROL_BODY[] PROGMEM = R"HTML(
<div class="wrap">
  <div id="faultBanner" class="banner err">
    <span id="faultText">FAULT</span>
    <button class="pri" style="margin-left:10px;padding:4px 10px" onclick="ctrl({clearFault:true})">Clear Fault</button>
  </div>
  <div id="freezeBanner" class="banner frz">FREEZE PROTECTION ACTIVE — Circulation &amp; Emergency Heat Engaged</div>

  <div class="card">
    <div class="row" style="justify-content:space-between;margin-bottom:10px">
      <span class="badge" id="heaterBadge">--</span>
      <span class="badge" id="ecoBadge">ECO OFF</span>
      <span class="badge" id="wlBadge">Wireless: 0</span>
      <span class="small" id="clockText">--</span>
    </div>
    <div class="grid2">
      <div class="stat"><div class="lbl">Water Temp (Inlet)</div><div class="val"><span id="ct">--</span> &deg;C</div></div>
      <div class="stat"><div class="lbl">Outlet Temp</div><div class="val"><span id="t2">--</span> &deg;C</div></div>
      <div class="stat"><div class="lbl">Sensor Delta</div><div class="val"><span id="delta">--</span> &deg;C</div></div>
      <div class="stat"><div class="lbl">Effective Target</div><div class="val"><span id="effTt">--</span> &deg;C</div></div>
      <div class="stat"><div class="lbl">Outside Air</div><div class="val"><span id="airT">--</span> &deg;C</div></div>
      <div class="stat"><div class="lbl">Power (<span id="pwrTag">Est</span>)</div><div class="val"><span id="pwrW">--</span> W</div></div>
    </div>
  </div>

  <div class="card">
    <h2>Target Temperature</h2>
    <div class="row">
      <button onclick="stepTemp(-0.5)">- 0.5</button>
      <input id="ttSlider" type="range" min="10" max="41" step="0.5" style="flex:1" oninput="document.getElementById('ttVal').innerText=this.value">
      <strong id="ttVal" style="min-width:48px;text-align:center">38.0</strong>
      <button onclick="stepTemp(0.5)">+ 0.5</button>
      <button class="pri" onclick="setTarget()">Apply</button>
    </div>
  </div>

  <div class="card">
    <h2>Pumps, Lights &amp; Modes</h2>
    <div class="row" style="margin-bottom:10px">
      <button id="btnP1Off" onclick="ctrl({pump1:'off'})">Pump 1 Off</button>
      <button id="btnP1Low" onclick="ctrl({pump1:'low'})">Pump 1 Low</button>
      <button id="btnP1High" onclick="ctrl({pump1:'high'})">Pump 1 High</button>
    </div>
    <div class="row">
      <button id="btnP2" onclick="toggleBtn('pump2')">Pump 2</button>
      <button id="btnP3" onclick="toggleBtn('pump3')">Pump 3</button>
      <button id="btnLight" onclick="toggleBtn('lights')">Lights</button>
      <button id="btnEco" onclick="toggleEco()">Eco Mode: --</button>
    </div>
  </div>
</div>
<script>
document.getElementById('nav-ctrl').classList.add('active');
let last = {};
function applyStatus(d){
  last = d;
  setBrand(d.deviceName);
  document.getElementById('ct').innerText = d.sensor1_valid ? d.current_temp : 'FAULT';
  document.getElementById('t2').innerText = d.sensor2_valid ? d.temp2 : 'FAULT';
  document.getElementById('delta').innerText = d.delta;
  document.getElementById('effTt').innerText = d.effective_target;
  document.getElementById('airT').innerText = d.air_temp_valid ? d.air_temp : '--';
  document.getElementById('pwrW').innerText = (d.power_w !== undefined) ? d.power_w : '--';
  document.getElementById('pwrTag').innerText = (d.power_mode === 1) ? 'CT' : 'Est';
  document.getElementById('clockText').innerText = (d.datetime||'') + ' (' + (d.touPeriod||'') + ')';
  if(document.activeElement.id !== 'ttSlider'){
    document.getElementById('ttSlider').value = d.target_temp;
    document.getElementById('ttVal').innerText = d.target_temp;
  }
  const hb = document.getElementById('heaterBadge');
  hb.innerText = 'Heater: ' + d.heaterStatus;
  hb.className = 'badge ' + (d.heaterStatus==='HEATING'?'heat':(d.heaterStatus==='LOCKOUT'?'err':'ok'));
  const eb = document.getElementById('ecoBadge');
  eb.innerText = d.ecoEnabled ? (d.ecoActive ? 'ECO SETBACK' : 'ECO OFF-PEAK') : 'ECO OFF';
  eb.className = 'badge ' + (d.ecoActive ? 'heat' : '');
  const wb = document.getElementById('wlBadge');
  wb.innerText = 'Wireless: ' + (d.wirelessCount||0);
  wb.className = 'badge ' + ((d.wirelessCount||0)>0 ? 'ok' : '');
  const fb = document.getElementById('faultBanner');
  if(d.fault && d.fault !== 'NONE'){ fb.style.display='block'; document.getElementById('faultText').innerText='FAULT: '+d.fault; }
  else { fb.style.display='none'; }
  document.getElementById('freezeBanner').style.display = d.freezing ? 'block' : 'none';
  document.getElementById('btnP1Off').className = d.pump1==='off'?'on':'';
  document.getElementById('btnP1Low').className = d.pump1==='low'?'on':'';
  document.getElementById('btnP1High').className = d.pump1==='high'?'on':'';
  document.getElementById('btnP2').className = d.pump2==='on'?'on':'';
  document.getElementById('btnP3').className = d.pump3==='on'?'on':'';
  document.getElementById('btnLight').className = d.lights==='on'?'on':'';
  const be = document.getElementById('btnEco');
  be.innerText = d.ecoEnabled ? 'Eco Mode: ON' : 'Eco Mode: OFF';
  be.className = d.ecoEnabled ? 'on' : '';
}
function ctrl(body){
  fetch('/api/control',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)})
    .then(r=>r.json()).then(applyStatus).catch(()=>{});
}
function stepTemp(delta){
  const sl=document.getElementById('ttSlider');
  let v=Math.min(41,Math.max(10,parseFloat(sl.value)+delta));
  sl.value=v; document.getElementById('ttVal').innerText=v.toFixed(1);
  ctrl({targetTemp:v});
}
function setTarget(){ ctrl({targetTemp:parseFloat(document.getElementById('ttSlider').value)}); }
function toggleBtn(k){ const b={}; b[k]=(last[k]!=='on'); ctrl(b); }
function toggleEco(){ ctrl({ecoEnabled: !last.ecoEnabled}); }
fetch('/api/status').then(r=>r.json()).then(applyStatus);
const ws = new WebSocket((location.protocol==='https:'?'wss://':'ws://')+location.host+'/ws');
ws.onmessage = e => { try{ const m=JSON.parse(e.data); if(m.type==='status') applyStatus(m.data); }catch(_){} };
</script></body></html>
)HTML";


const char WEB_UI_SETTINGS_BODY[] PROGMEM = R"HTML(
<div class="wrap">
  <div class="card">
    <h2>WiFi &amp; Timezone</h2>
    <div class="grid2">
      <div><label>WiFi SSID</label><input id="ssid"></div>
      <div><label>WiFi Password (leave blank to keep)</label><input id="pwd" type="password" placeholder="********"></div>
    </div>
    <label>Timezone</label>
    <select id="tz">
      <option value="America/St_Johns">Newfoundland (NST/NDT)</option>
      <option value="America/Halifax">Atlantic (AST/ADT)</option>
      <option value="America/Moncton">New Brunswick (AST/ADT)</option>
      <option value="America/Glace_Bay">Nova Scotia (AST/ADT)</option>
      <option value="America/Toronto">Eastern / Toronto (EST/EDT)</option>
      <option value="America/Ottawa">Ontario / Ottawa (EST/EDT)</option>
      <option value="America/Thunder_Bay">Western Ontario (EST/EDT)</option>
      <option value="America/Nipigon">Northern Ontario (EST/EDT)</option>
      <option value="America/Winnipeg">Central (CST/CDT)</option>
      <option value="America/Regina">Saskatchewan (CST)</option>
      <option value="America/Edmonton">Mountain (MST/MDT)</option>
      <option value="America/Yellowknife">NWT (MST/MDT)</option>
      <option value="America/Vancouver">Pacific (PST/PDT)</option>
      <option value="America/Whitehorse">Yukon (MST)</option>
      <option value="UTC">UTC</option>
    </select>
    <div class="grid2" style="margin-top:8px">
      <div><label>Location (Postal Code or City for Outside Air Temp)</label><input id="wLoc" placeholder="e.g. L6W 1R6 or Brampton"></div>
      <div class="grid2">
        <div><label>Latitude (auto)</label><input id="wLat" type="number" step="0.0001"></div>
        <div><label>Longitude (auto)</label><input id="wLon" type="number" step="0.0001"></div>
      </div>
    </div>
  </div>

  <div class="card">
    <h2>Heating Envelope &amp; Thermistor Calibration</h2>
    <label class="chk"><input id="heatDis" type="checkbox"> Disable Heater (Safety / Summer Mode)</label>
    <div class="grid2">
      <div><label>Target Temp (&deg;C)</label><input id="tt" type="number" step="0.5" min="10" max="41"></div>
      <div><label>Heat ON Offset (&deg;C below target)</label><input id="hOn" type="number" step="0.1" min="0.2" max="3"></div>
      <div><label>Heat OFF Offset (&deg;C below target)</label><input id="hOff" type="number" step="0.1" min="0" max="1.5"></div>
      <div><label>OTA Base URL</label><input id="otaUrl"></div>
      <div><label>Board Pull-up Resistor (&Omega;)</label><input id="puOhms" type="number" step="100" min="1000" max="200000"></div>
      <div><label>Sensor 1 R25 (&Omega;, e.g. 32000 or 10000)</label><input id="s1R25" type="number" step="100" min="1000" max="200000"></div>
      <div><label>Sensor 2 R25 (&Omega;, e.g. 32000 or 10000)</label><input id="s2R25" type="number" step="100" min="1000" max="200000"></div>
      <div><label>Sensor 1 Offset (&deg;C)</label><input id="s1Off" type="number" step="0.1" min="-10" max="10"></div>
      <div><label>Sensor 2 Offset (&deg;C)</label><input id="s2Off" type="number" step="0.1" min="-10" max="10"></div>
    </div>
    <p class="small" id="liveSens" style="margin-top:10px">Live: S1=-- | S2=--</p>
    <div class="row" style="margin-top:8px">
      <input id="cal1" type="number" step="0.1" placeholder="Actual Water &deg;C" style="width:160px">
      <button onclick="calSensor(1)">Calibrate Sensor 1</button>
      <input id="cal2" type="number" step="0.1" placeholder="Actual Outlet &deg;C" style="width:160px">
      <button onclick="calSensor(2)">Calibrate Sensor 2</button>
    </div>
  </div>

  <div class="card">
    <h2>Economy ("Eco") Time-of-Use Schedule</h2>
    <label class="chk"><input id="ecoEn" type="checkbox"> Enable Economy Mode</label>
    <div class="grid2">
      <div>
        <label>Eco Profile</label>
        <select id="ecoProf">
          <option value="1">Alectra / Ontario OEB TOU (Auto Winter/Summer/Holidays)</option>
          <option value="0">Custom Daily Window</option>
        </select>
      </div>
      <div><label>Eco Setback Target (&deg;C)</label><input id="ecoTt" type="number" step="0.5" min="10" max="41"></div>
      <div><label>Custom Off-Peak Start (HH:MM)</label><input id="ecoStart" type="time"></div>
      <div><label>Custom Off-Peak End (HH:MM)</label><input id="ecoEnd" type="time"></div>
    </div>
    <label class="chk"><input id="ecoMid" type="checkbox"> Heat to Full Target during Mid-Peak (Ontario TOU)</label>
    <label class="chk"><input id="ecoWknd" type="checkbox"> Treat Weekends as Off-Peak All Day (Custom)</label>
  </div>

  <div class="card">
    <h2>Electricity &amp; Power Monitoring</h2>
    <div class="grid2">
      <div>
        <label>Power Source Mode</label>
        <select id="pwrMode">
          <option value="0">Estimate (from Relay States)</option>
          <option value="1">Measured (Split-Core CT Clamps GPIO 34/35)</option>
        </select>
      </div>
      <div><label>Line Voltage per Leg (V, e.g. 120)</label><input id="lnVolt" type="number" step="1" min="80" max="260"></div>
      <div><label>CT Calibration (Amps per 1V RMS, e.g. 50 for SCT-013-050)</label><input id="ctApv" type="number" step="0.5" min="1" max="500"></div>
      <div><label>Est. Heater (W)</label><input id="wHeat" type="number" step="50" min="0" max="15000"></div>
      <div><label>Est. Pump 1 Low (W)</label><input id="wP1L" type="number" step="10" min="0" max="5000"></div>
      <div><label>Est. Pump 1 High (W)</label><input id="wP1H" type="number" step="10" min="0" max="5000"></div>
      <div><label>Est. Pump 2 (W)</label><input id="wP2" type="number" step="10" min="0" max="5000"></div>
      <div><label>Est. Pump 3 (W)</label><input id="wP3" type="number" step="10" min="0" max="5000"></div>
      <div><label>Est. Light (W)</label><input id="wLgt" type="number" step="5" min="0" max="500"></div>
      <div><label>Est. Controller Idle (W)</label><input id="wIdle" type="number" step="1" min="0" max="200"></div>
    </div>
  </div>

  <div class="card">
    <h2>Syslog Server &amp; Remote Logging</h2>
    <div class="grid2">
      <div><label>Syslog Server IP / Host (blank = disabled)</label><input id="sysSrv" placeholder="e.g. 192.168.6.10"></div>
      <div><label>Syslog UDP Port</label><input id="sysPort" type="number" min="1" max="65535"></div>
      <div><label>Log Prefix / Tag</label><input id="sysPref" placeholder="HotTub"></div>
    </div>
  </div>

  <div class="card">
    <h2>Wireless Controllers (ESP-NOW Peers)</h2>
    <div class="row">
      <input id="peerMac" placeholder="AA:BB:CC:DD:EE:FF" style="width:210px">
      <button onclick="peerCmd('espnowadd')">Add Peer</button>
      <button onclick="peerCmd('espnowdel')">Remove Peer</button>
    </div>
    <div id="peerList" class="small" style="margin-top:10px">--</div>
  </div>

  <div class="row">
    <button class="pri" onclick="saveAll(false)">Save Settings</button>
    <button class="on" onclick="saveAll(true)">Save &amp; Reconnect WiFi</button>
    <span class="small" id="saveMsg"></span>
  </div>
</div>
<script>
document.getElementById('nav-cfg').classList.add('active');
const pad = n => String(n).padStart(2,'0');
function loadCfg(){
  fetch('/api/config').then(r=>r.json()).then(c=>{
    document.getElementById('ssid').value = c.ssid||'';
    document.getElementById('tz').value = c.timezone||'America/Toronto';
    document.getElementById('wLoc').value = c.weatherLocation||'L6W 1R6';
    document.getElementById('wLat').value = c.weatherLat ?? 43.6746;
    document.getElementById('wLon').value = c.weatherLon ?? -79.7240;
    document.getElementById('tt').value = c.targetTemp;
    document.getElementById('heatDis').checked = !!c.heaterDisabled;
    document.getElementById('hOn').value = c.heatOnOffset;
    document.getElementById('hOff').value = c.heatOffOffset;
    document.getElementById('otaUrl').value = c.otaBaseUrl||'';
    document.getElementById('sysSrv').value = c.syslogServer||'';
    document.getElementById('sysPort').value = c.syslogPort||514;
    document.getElementById('sysPref').value = c.syslogPrefix||'HotTub';
    document.getElementById('puOhms').value = c.pullupOhms||10000;
    document.getElementById('s1R25').value = c.sensor1R25Ohms||10000;
    document.getElementById('s2R25').value = c.sensor2R25Ohms||10000;
    document.getElementById('s1Off').value = c.sensor1Offset||0;
    document.getElementById('s2Off').value = c.sensor2Offset||0;
    document.getElementById('ecoEn').checked = !!c.ecoEnabled;
    document.getElementById('ecoProf').value = String(c.ecoProfile);
    document.getElementById('ecoTt').value = c.ecoTargetTemp;
    document.getElementById('ecoStart').value = pad(c.ecoStartHour)+':'+pad(c.ecoStartMin);
    document.getElementById('ecoEnd').value = pad(c.ecoEndHour)+':'+pad(c.ecoEndMin);
    document.getElementById('ecoMid').checked = !!c.ecoHeatOnMidPeak;
    document.getElementById('ecoWknd').checked = !!c.ecoWeekendsOffPeak;
    document.getElementById('pwrMode').value = String(c.powerMode ?? 0);
    document.getElementById('lnVolt').value = c.lineVoltage ?? 120;
    document.getElementById('ctApv').value = c.ctAmpsPerVolt ?? 50;
    document.getElementById('wHeat').value = c.heaterWatts ?? 4000;
    document.getElementById('wP1L').value = c.pump1LowWatts ?? 250;
    document.getElementById('wP1H').value = c.pump1HighWatts ?? 1500;
    document.getElementById('wP2').value = c.pump2Watts ?? 1500;
    document.getElementById('wP3').value = c.pump3Watts ?? 1200;
    document.getElementById('wLgt').value = c.lightWatts ?? 20;
    document.getElementById('wIdle').value = c.idleWatts ?? 15;
    const det = c.espnowPeerDetails || [];
    if(det.length === 0){
      document.getElementById('peerList').innerText = 'No registered wireless controllers.';
    } else {
      document.getElementById('peerList').innerHTML = det.map(p =>
        '<div style="margin:4px 0"><strong>' + p.name + '</strong> (' + p.mac + ') - ' +
        (p.online ? '<span style="color:#22c55e">ONLINE</span> (' + p.rssi + ' dBm, ' + p.lastSeenSec + 's ago)'
                  : '<span style="color:#94a3b8">OFFLINE</span>') + '</div>'
      ).join('');
    }
  });
}
function saveAll(reconn){
  const [sh,sm]=(document.getElementById('ecoStart').value||'19:00').split(':').map(Number);
  const [eh,em]=(document.getElementById('ecoEnd').value||'07:00').split(':').map(Number);
  const body = {
    ssid: document.getElementById('ssid').value,
    password: document.getElementById('pwd').value,
    timezone: document.getElementById('tz').value,
    weatherLocation: document.getElementById('wLoc').value.trim()||'L6W 1R6',
    weatherLat: parseFloat(document.getElementById('wLat').value)||43.6746,
    weatherLon: parseFloat(document.getElementById('wLon').value)||-79.7240,
    targetTemp: parseFloat(document.getElementById('tt').value),
    heaterDisabled: document.getElementById('heatDis').checked,
    heatOnOffset: parseFloat(document.getElementById('hOn').value),
    heatOffOffset: parseFloat(document.getElementById('hOff').value),
    otaBaseUrl: document.getElementById('otaUrl').value,
    syslogServer: document.getElementById('sysSrv').value.trim(),
    syslogPort: parseInt(document.getElementById('sysPort').value)||514,
    syslogPrefix: document.getElementById('sysPref').value.trim()||'HotTub',
    pullupOhms: parseInt(document.getElementById('puOhms').value)||10000,
    sensor1R25Ohms: parseInt(document.getElementById('s1R25').value)||10000,
    sensor2R25Ohms: parseInt(document.getElementById('s2R25').value)||10000,
    sensor1Offset: parseFloat(document.getElementById('s1Off').value)||0,
    sensor2Offset: parseFloat(document.getElementById('s2Off').value)||0,
    ecoEnabled: document.getElementById('ecoEn').checked,
    ecoProfile: parseInt(document.getElementById('ecoProf').value),
    ecoTargetTemp: parseFloat(document.getElementById('ecoTt').value),
    ecoStartHour: sh, ecoStartMin: sm, ecoEndHour: eh, ecoEndMin: em,
    ecoHeatOnMidPeak: document.getElementById('ecoMid').checked,
    ecoWeekendsOffPeak: document.getElementById('ecoWknd').checked,
    powerMode: parseInt(document.getElementById('pwrMode').value)||0,
    lineVoltage: parseFloat(document.getElementById('lnVolt').value)||120,
    ctAmpsPerVolt: parseFloat(document.getElementById('ctApv').value)||50,
    heaterWatts: parseInt(document.getElementById('wHeat').value)||0,
    pump1LowWatts: parseInt(document.getElementById('wP1L').value)||0,
    pump1HighWatts: parseInt(document.getElementById('wP1H').value)||0,
    pump2Watts: parseInt(document.getElementById('wP2').value)||0,
    pump3Watts: parseInt(document.getElementById('wP3').value)||0,
    lightWatts: parseInt(document.getElementById('wLgt').value)||0,
    idleWatts: parseInt(document.getElementById('wIdle').value)||0,
    reconnectWifi: reconn
  };
  fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)})
    .then(async r=>{ const t=await r.text(); document.getElementById('saveMsg').innerText=t; showModal(r.ok?'Configuration':'Error', t); })
    .catch(e=>showModal('Error', String(e)));
}
function calSensor(n){
  const v=document.getElementById('cal'+n).value;
  if(!v) return;
  fetch('/serial',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({command:'calibratesensor'+n+' '+v})})
    .then(r=>r.text()).then(t=>{ document.getElementById('saveMsg').innerText=t; showModal('Calibration', t); loadCfg(); refreshLiveSens(); });
}
function refreshLiveSens(){
  fetch('/api/status').then(r=>r.json()).then(d=>{
    const s1 = (d.sensor1_valid ? d.current_temp+' C' : 'FAULT') + ' ('+d.raw_mv1+' mV)';
    const s2 = (d.sensor2_valid ? d.temp2+' C' : 'FAULT') + ' ('+d.raw_mv2+' mV)';
    document.getElementById('liveSens').innerText = 'Live: S1=' + s1 + ' | S2=' + s2;
  }).catch(()=>{});
}
function peerCmd(c){
  const m=document.getElementById('peerMac').value.trim();
  fetch('/serial',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({command:c+' '+m})})
    .then(r=>r.text()).then(t=>{ document.getElementById('saveMsg').innerText=t; loadCfg(); });
}
loadCfg();
refreshLiveSens();
setInterval(refreshLiveSens, 3000);
</script></body></html>
)HTML";


const char WEB_UI_SYSTEM_BODY[] PROGMEM = R"HTML(
<div class="wrap">
  <div class="card">
    <h2>Diagnostics &amp; Device Name</h2>
    <div class="row" style="margin-bottom:12px">
      <input id="devName" placeholder="Default: Hot Tub [MAC4]" style="flex:1">
      <button class="pri" onclick="saveName()">Save Name</button>
      <span class="small" id="nameMsg"></span>
    </div>
    <div class="grid2">
      <div class="stat"><div class="lbl">Firmware</div><div class="val" id="dVer" style="font-size:1.1rem">--</div></div>
      <div class="stat"><div class="lbl">IP / Hostname</div><div class="val" id="dNet" style="font-size:1.05rem">--</div></div>
      <div class="stat"><div class="lbl">Free Heap / Uptime</div><div class="val" id="dMem" style="font-size:1.05rem">--</div></div>
      <div class="stat"><div class="lbl">Reset Reason</div><div class="val" id="dRst" style="font-size:1.05rem">--</div></div>
    </div>
  </div>

  <div class="card">
    <h2>Live Console &amp; CLI</h2>
    <textarea id="console" readonly></textarea>
    <div class="row" style="margin-top:8px">
      <input id="cmdIn" placeholder="e.g., help | simtemp 30 31 | status" style="flex:1" onkeydown="if(event.key==='Enter')sendCli()">
      <button class="pri" onclick="sendCli()">Send</button>
      <button onclick="clearLogs()">Clear Log</button>
    </div>
  </div>

  <div class="card">
    <h2>Firmware Update (Local Upload &amp; Remote OTA)</h2>
    <div class="row" style="margin-bottom:10px">
      <input type="file" id="binFile" accept=".bin" style="flex:1">
      <button class="pri" onclick="uploadBin()">Upload .bin</button>
    </div>
    <div id="upProg" class="small" style="margin-bottom:10px"></div>
    <div class="row">
      <button onclick="runCli('checkupdate')">Check Remote Update</button>
      <button class="on" onclick="runCli('firmwareupgrade')">Remote Upgrade</button>
      <button class="danger" onclick="runCli('reboot')">Reboot</button>
      <button class="danger" onclick="if(confirm('Erase all settings?'))runCli('factoryreset CONFIRM')">Factory Reset</button>
    </div>
  </div>
</div>
<script>
document.getElementById('nav-sys').classList.add('active');
function appendLog(line){
  const ta=document.getElementById('console');
  ta.value += line + '\n';
  if(ta.value.length > 16000) ta.value = ta.value.slice(-12000);
  ta.scrollTop = ta.scrollHeight;
}
function loadDiagnostics(d){
  setBrand(d.deviceName);
  if(document.activeElement.id!=='devName') document.getElementById('devName').value = d.deviceName||'';
  document.getElementById('dVer').innerText = d.version||'--';
  document.getElementById('dNet').innerText = (d.ip||'') + ' (' + (d.hostname||'') + ')';
  document.getElementById('dMem').innerText = Math.round((d.freeHeap||0)/1024)+' KB / '+(d.uptimeSec||0)+'s';
  const rsn=[
    '(UNKNOWN) - Unknown reset reason',
    '(POWERON) - Normal power-on / USB plug-in',
    '(EXT) - External reset pin',
    '(SW) - Normal software reboot (OTA update or reboot command)',
    '(PANIC) - Software exception / crash panic',
    '(INT_WDT) - Interrupt watchdog timeout',
    '(TASK_WDT) - 10s Task Watchdog timeout',
    '(WDT) - Other watchdog reset',
    '(DEEPSLEEP) - Wake from deep sleep',
    '(BROWNOUT) - Supply voltage brownout dip'
  ];
  document.getElementById('dRst').innerText = (d.resetReason ?? '--') + ' ' + (rsn[d.resetReason]||'');
}
function sendCli(){
  const inp=document.getElementById('cmdIn');
  const c=inp.value.trim(); if(!c) return;
  inp.value=''; runCli(c);
}
function runCli(c){
  appendLog('> '+c);
  fetch('/serial',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({command:c})})
    .then(r=>r.text()).then(t=>{ if(t) appendLog(t); });
}
function saveName(){
  const n=document.getElementById('devName').value.trim();
  fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({deviceName:n})})
    .then(async r=>{
      const t=await r.text();
      document.getElementById('nameMsg').innerText=t;
      showModal(r.ok?'Device Name':'Error', t);
      fetch('/api/status').then(r=>r.json()).then(loadDiagnostics);
    });
}
function clearLogs(){
  fetch('/api/logs',{method:'DELETE'}).then(()=>{ document.getElementById('console').value=''; });
}
function uploadBin(){
  const f=document.getElementById('binFile').files[0];
  if(!f){ alert('Select a .bin file'); return; }
  const fd=new FormData(); fd.append('update',f);
  const xhr=new XMLHttpRequest();
  xhr.open('POST','/update');
  xhr.upload.onprogress=e=>{ if(e.lengthComputable) document.getElementById('upProg').innerText='Uploading: '+Math.round(e.loaded*100/e.total)+'%'; };
  xhr.onload=()=>{ document.getElementById('upProg').innerText=xhr.responseText; };
  xhr.onerror=()=>{ document.getElementById('upProg').innerText='Upload failed'; };
  xhr.send(fd);
}
fetch('/api/status').then(r=>r.json()).then(loadDiagnostics);
fetch('/api/logs').then(r=>r.text()).then(t=>{ if(t) document.getElementById('console').value=t; });
const ws = new WebSocket((location.protocol==='https:'?'wss://':'ws://')+location.host+'/ws');
ws.onmessage = e => {
  try{
    const m=JSON.parse(e.data);
    if(m.type==='status') loadDiagnostics(m.data);
    else if(m.type==='log') appendLog(m.line);
  }catch(_){}
};
</script></body></html>
)HTML";

const char WEB_UI_GRAPH_BODY[] PROGMEM = R"HTML(
<div class="wrap">
  <div class="card">
    <div class="row" style="justify-content:space-between;margin-bottom:8px">
      <h2 style="margin:0">48-Hour Temperature History (15-min avg)</h2>
      <span class="small" id="gLoc">--</span>
    </div>
    <div class="grid2" style="margin-bottom:12px">
      <div class="stat"><div class="lbl" style="color:#38bdf8">Water Temp (Now / Min / Max)</div><div class="val" style="font-size:1.15rem" id="gWStat">--</div></div>
      <div class="stat"><div class="lbl" style="color:#f59e0b">Outside Air (Now / Min / Max)</div><div class="val" style="font-size:1.15rem" id="gAStat">--</div></div>
      <div class="stat"><div class="lbl" style="color:#c084fc">Power (<span id="gPMode">Est</span>: Now / 48h kWh)</div><div class="val" style="font-size:1.15rem" id="gPStat">--</div></div>
    </div>
    <canvas id="tChart" style="width:100%;height:340px;background:#0f172a;border:1px solid #334155;border-radius:10px;display:block"></canvas>
    <div class="row" style="justify-content:space-between;margin-top:8px">
      <div class="small">
        <span style="color:#38bdf8">&#9632; Water (&deg;C)</span> &nbsp;
        <span style="color:#f59e0b">&#9632; Air (&deg;C)</span> &nbsp;
        <span style="color:#c084fc">&#9632; Power (kW)</span> &nbsp;|&nbsp;
        <span style="color:#86efac">&#9632; Low</span> &nbsp;
        <span style="color:#fdba74">&#9632; Mid</span> &nbsp;
        <span style="color:#fca5a5">&#9632; High</span>
      </div>
      <div class="small" id="gTip">Tap or hover chart for details</div>
    </div>
  </div>
</div>
<script>
document.getElementById('nav-graph').classList.add('active');
let gData = null;
function fmtTime(ep, nowEp){
  if(ep > 1700000000){
    const d = new Date(ep * 1000);
    return d.toLocaleTimeString([], {hour:'2-digit', minute:'2-digit'});
  }
  const minsAgo = Math.max(0, Math.round((nowEp - ep)/60));
  if(minsAgo === 0) return 'Now';
  const h = Math.floor(minsAgo/60), m = minsAgo%60;
  return '-' + (h>0 ? h+'h'+String(m).padStart(2,'0')+'m' : m+'m');
}
function calcStats(arr){
  const v = arr.filter(x => x !== null && !isNaN(x));
  if(!v.length) return '--';
  return v[v.length-1].toFixed(1) + ' / ' + Math.min(...v).toFixed(1) + ' / ' + Math.max(...v).toFixed(1) + ' \u00b0C';
}
function drawChart(hoverX){
  if(!gData) return;
  const cv = document.getElementById('tChart');
  const dpr = window.devicePixelRatio || 1;
  const w = cv.clientWidth, h = cv.clientHeight;
  cv.width = Math.round(w * dpr); cv.height = Math.round(h * dpr);
  const ctx = cv.getContext('2d');
  ctx.scale(dpr, dpr);
  ctx.clearRect(0, 0, w, h);

  const pts = gData.points || [];
  const padL = 44, padR = 46, padT = 16, padB = 28;
  const pw = w - padL - padR, ph = h - padT - padB;
  if(pts.length === 0){
    ctx.fillStyle = '#94a3b8'; ctx.font = '14px system-ui'; ctx.textAlign = 'center';
    ctx.fillText('Collecting 15-minute samples...', w/2, h/2);
    return;
  }

  let vals = [];
  pts.forEach(p => { if(p.w !== null) vals.push(p.w); if(p.a !== null) vals.push(p.a); });
  if(!vals.length) vals = [0, 40];
  let minV = Math.floor(Math.min(...vals) - 2);
  let maxV = Math.ceil(Math.max(...vals) + 2);
  if(maxV - minV < 10){ minV -= 5; maxV += 5; }

  const minT = pts[0].t, maxT = Math.max(pts[pts.length-1].t, minT + 60);
  const xOf = t => padL + ((t - minT) / (maxT - minT)) * pw;
  const yOf = v => padT + ph - ((v - minV) / (maxV - minV)) * ph;

  // Pastel TOU electricity rate background bands
  const rateBg = {
    1: 'rgba(134, 239, 172, 0.16)', // Low / Off-Peak (pastel green)
    2: 'rgba(253, 186, 116, 0.20)', // Mid-Peak (pastel orange)
    3: 'rgba(252, 165, 165, 0.22)'  // High / On-Peak (pastel red)
  };
  for(let i=0; i<pts.length; i++){
    const bg = rateBg[pts[i].r];
    if(!bg) continue;
    const x0 = (i === 0) ? padL : (xOf(pts[i-1].t) + xOf(pts[i].t)) / 2;
    const x1 = (i === pts.length - 1) ? (w - padR) : (xOf(pts[i].t) + xOf(pts[i+1].t)) / 2;
    ctx.fillStyle = bg;
    ctx.fillRect(x0, padT, Math.max(1, x1 - x0), ph);
  }

  // Grid & Y labels (Left: Temp °C, Right: Power kW)
  const pVals = pts.map(p => (p.p !== undefined && p.p !== null) ? p.p / 1000 : 0);
  const maxKw = Math.max(2, Math.ceil(Math.max(0, ...pVals)));
  const yOfKw = kw => padT + ph - (kw / maxKw) * ph;

  ctx.strokeStyle = '#1e293b'; ctx.lineWidth = 1;
  ctx.font = '11px system-ui';
  for(let i=0; i<=5; i++){
    const v = minV + (maxV - minV) * (i/5);
    const y = yOf(v);
    ctx.beginPath(); ctx.moveTo(padL, y); ctx.lineTo(w - padR, y); ctx.stroke();
    ctx.fillStyle = '#94a3b8'; ctx.textAlign = 'right';
    ctx.fillText(v.toFixed(0)+'°', padL - 6, y + 4);
    const kw = maxKw * (i/5);
    ctx.fillStyle = '#c084fc'; ctx.textAlign = 'left';
    ctx.fillText(kw.toFixed(1)+'kW', w - padR + 4, y + 4);
  }

  // X labels
  ctx.textAlign = 'center';
  const ticks = Math.min(6, Math.max(2, pts.length));
  for(let i=0; i<ticks; i++){
    const idx = Math.round(i * (pts.length - 1) / (ticks - 1));
    const p = pts[idx];
    const x = xOf(p.t);
    ctx.fillText(fmtTime(p.t, gData.nowEpoch), x, h - 8);
  }

  const drawSeries = (key, col) => {
    ctx.strokeStyle = col; ctx.lineWidth = 2.2;
    ctx.beginPath();
    let started = false;
    pts.forEach(p => {
      if(p[key] === null){ started = false; return; }
      const x = xOf(p.t), y = yOf(p[key]);
      if(!started){ ctx.moveTo(x, y); started = true; } else ctx.lineTo(x, y);
    });
    ctx.stroke();
    if(pts.length === 1 && pts[0][key] !== null){
      ctx.fillStyle = col;
      ctx.beginPath(); ctx.arc(xOf(pts[0].t), yOf(pts[0][key]), 4, 0, Math.PI*2); ctx.fill();
    }
  };
  drawSeries('a', '#f59e0b');
  drawSeries('w', '#38bdf8');

  // Power (kW) on right axis
  ctx.strokeStyle = '#c084fc'; ctx.lineWidth = 1.8;
  ctx.beginPath();
  let pStarted = false;
  pts.forEach(p => {
    if(p.p === undefined || p.p === null){ pStarted = false; return; }
    const x = xOf(p.t), y = yOfKw(p.p / 1000);
    if(!pStarted){ ctx.moveTo(x, y); pStarted = true; } else ctx.lineTo(x, y);
  });
  ctx.stroke();

  if(hoverX !== undefined && hoverX >= padL && hoverX <= w - padR){
    let best = pts[0], bestD = Infinity;
    pts.forEach(p => { const d = Math.abs(xOf(p.t) - hoverX); if(d < bestD){ bestD = d; best = p; } });
    const bx = xOf(best.t);
    ctx.strokeStyle = '#64748b'; ctx.lineWidth = 1; ctx.setLineDash([4,4]);
    ctx.beginPath(); ctx.moveTo(bx, padT); ctx.lineTo(bx, padT + ph); ctx.stroke();
    ctx.setLineDash([]);
    const rateName = {1:'Off-Peak', 2:'Mid-Peak', 3:'On-Peak'}[best.r] || '';
    const pKw = (best.p !== undefined && best.p !== null) ? (best.p/1000).toFixed(2)+' kW' : '--';
    document.getElementById('gTip').innerText =
      fmtTime(best.t, gData.nowEpoch) + (rateName ? ' ('+rateName+')' : '') +
      ' | Water: ' + (best.w!==null?best.w.toFixed(1)+'°C':'--') +
      ' | Air: ' + (best.a!==null?best.a.toFixed(1)+'°C':'--') +
      ' | Power: ' + pKw;
  }
}
function loadGraph(){
  fetch('/api/history').then(r=>r.json()).then(d=>{
    gData = d;
    const pts = d.points || [];
    document.getElementById('gLoc').innerText = (d.location||'') + ' (' + d.lat.toFixed(2) + ', ' + d.lon.toFixed(2) + ') | ' + pts.length + ' pts';
    document.getElementById('gWStat').innerText = calcStats(pts.map(p=>p.w));
    document.getElementById('gAStat').innerText = calcStats(pts.map(p=>p.a));
    document.getElementById('gPMode').innerText = (d.powerMode === 1) ? 'CT' : 'Est';
    let kwh = 0;
    for(let i=0; i<pts.length-1; i++){
      const dtH = Math.min(1, Math.max(0, (pts[i+1].t - pts[i].t) / 3600));
      kwh += ((pts[i].p || 0) / 1000) * dtH;
    }
    const nowKw = ((d.powerW || 0) / 1000).toFixed(2);
    document.getElementById('gPStat').innerText = nowKw + ' kW / ' + kwh.toFixed(2) + ' kWh';
    drawChart();
  }).catch(()=>{});
}
const cvEl = document.getElementById('tChart');
cvEl.addEventListener('mousemove', e => { const r = cvEl.getBoundingClientRect(); drawChart(e.clientX - r.left); });
cvEl.addEventListener('touchstart', e => { if(e.touches[0]){ const r = cvEl.getBoundingClientRect(); drawChart(e.touches[0].clientX - r.left); } }, {passive:true});
window.addEventListener('resize', () => drawChart());
fetch('/api/status').then(r=>r.json()).then(d=>setBrand(d.deviceName)).catch(()=>{});
loadGraph();
setInterval(loadGraph, 60000);
</script></body></html>
)HTML";
