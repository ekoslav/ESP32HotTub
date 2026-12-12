#include "cyd_ota.h"
#include "transport.h"
#include "storage.h"
#include "ui_screens.h"
#include <WiFi.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>
#include <Update.h>
#include <esp_mac.h>
#include <esp_task_wdt.h>

extern TFT_eSPI tft;
extern TubStatus g_tubStatus;

static AsyncWebServer s_cydServer(80);
static CydConfig* s_cfgPtr = nullptr;
static bool s_otaStarted = false;
static bool s_uploadOk = false;
static uint32_t s_pendingRebootMs = 0;
static bool s_pendingReapply = false;
static uint32_t s_pendingReapplyMs = 0;
static char s_hostname[24] = "HotTubCYD";

static const char CYD_WEB_HTML[] PROGMEM = R"HTML(
<!DOCTYPE html><html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Hot Tub CYD Settings</title>
<style>
:root{--bg:#0f172a;--card:#1e293b;--bd:#334155;--tx:#f8fafc;--mu:#94a3b8;--ac:#38bdf8}
*{box-sizing:border-box}body{margin:0;font-family:system-ui,sans-serif;background:var(--bg);color:var(--tx);padding:16px}
.wrap{max-width:680px;margin:0 auto;display:grid;gap:14px}
.card{background:var(--card);border:1px solid var(--bd);border-radius:12px;padding:16px}
h2{margin:0 0 10px;font-size:1.05rem;color:var(--ac)}
label{display:block;font-size:.82rem;color:var(--mu);margin:8px 0 4px}
input,select{background:#0f172a;color:var(--tx);border:1px solid var(--bd);border-radius:8px;padding:8px 10px;width:100%}
.chk{display:flex;align-items:center;gap:8px;margin:8px 0}.chk input{width:auto}
button{background:#0284c7;color:#fff;border:none;padding:10px 16px;border-radius:8px;font-weight:600;cursor:pointer;margin-top:10px}
.small{font-size:.82rem;color:var(--mu)}
#modalBg{display:none;position:fixed;inset:0;background:rgba(2,6,23,.72);align-items:center;justify-content:center;z-index:99;padding:16px}
#modalBox{background:var(--card);border:1px solid var(--ac);border-radius:12px;padding:20px;max-width:340px;width:100%;text-align:center}
#modalBox h3{margin:0 0 8px;color:var(--ac)}#modalBox p{margin:0 0 14px;color:var(--tx)}
</style></head><body>
<div id="modalBg" onclick="if(event.target===this)closeModal()"><div id="modalBox"><h3 id="mT">Saved</h3><p id="mM"></p><button onclick="closeModal()">OK</button></div></div>
<div class="wrap">
<div class="card">
  <h2 id="hdr">CYD Display Settings</h2>
  <div class="small" id="meta">--</div>
  <label>Display Name (shown on Main Controller)</label><input id="dName" placeholder="e.g. CYD F79C or Inside Tub">
  <label>Transport Mode</label>
  <select id="tr"><option value="0">Serial (Wired)</option><option value="1">ESP-NOW (Wireless)</option><option value="2">WiFi HTTP</option></select>
  <label>Main Controller IP (WiFi HTTP)</label><input id="cIp">
  <label>Main Controller MAC (ESP-NOW)</label><input id="cMac" placeholder="AA:BB:CC:DD:EE:FF">
  <label>ESP-NOW Channel (1-13)</label><input id="ch" type="number" min="1" max="13">
  <label>WiFi SSID</label><input id="ssid">
  <label>WiFi Password (leave blank to keep)</label><input id="pwd" type="password" placeholder="********">
  <label>Manual Brightness (10-255)</label><input id="brt" type="number" min="10" max="255">
  <label>Speaker Volume</label>
  <select id="vol"><option value="0">Mute</option><option value="1">1</option><option value="2">2</option><option value="3">3</option><option value="4">4</option><option value="5">Max</option></select>
  <label>Night Sleep Timeout (seconds)</label><input id="nSec" type="number" min="10" max="600">
  <label>Night Start Time (HH:MM)</label><input id="nStart" type="time">
  <label>Day Start Time (HH:MM)</label><input id="dStart" type="time">
  <label class="chk"><input id="autoBrt" type="checkbox"> Auto Brightness (LDR)</label>
  <label class="chk"><input id="nSleep" type="checkbox"> Night Backlight Sleep</label>
  <label class="chk"><input id="almAud" type="checkbox"> Emergency Audio Alarm</label>
  <label class="chk"><input id="rot" type="checkbox"> Rotate Screen 180&deg;</label>
  <button onclick="save()">Save Settings</button> <span class="small" id="msg"></span>
</div>
<div class="card">
  <h2>Firmware OTA Update</h2>
  <form method="POST" action="/update" enctype="multipart/form-data">
    <input type="file" name="update" accept=".bin" required>
    <button type="submit">Upload .bin</button>
  </form>
</div></div>
<script>
const pad = n => String(n).padStart(2,'0');
fetch('/api/config').then(r=>r.json()).then(c=>{
  document.getElementById('hdr').innerText = (c.displayName||c.hostname) + ' Settings';
  document.getElementById('meta').innerText = 'MAC: '+c.mac+' | IP: '+c.ip+' | Ver: '+c.version;
  document.getElementById('dName').value = c.displayName||'';
  document.getElementById('tr').value = String(c.transport);
  document.getElementById('cIp').value = c.controllerIp||'';
  document.getElementById('cMac').value = c.controllerMac||'';
  document.getElementById('ch').value = c.espnowChannel||1;
  document.getElementById('ssid').value = c.ssid||'';
  document.getElementById('brt').value = c.brightness||220;
  document.getElementById('vol').value = String(c.speakerVolume ?? 3);
  document.getElementById('nSec').value = c.nightTimeoutSec||30;
  document.getElementById('nStart').value = pad(c.nightStartHour??20)+':'+pad(c.nightStartMin??0);
  document.getElementById('dStart').value = pad(c.dayStartHour??7)+':'+pad(c.dayStartMin??0);
  document.getElementById('autoBrt').checked = !!c.autoBrightness;
  document.getElementById('nSleep').checked = !!c.nightSleepEnabled;
  document.getElementById('almAud').checked = c.alarmAudioEnabled !== false;
  document.getElementById('rot').checked = !!c.rotated180;
});
function save(){
  const [nh,nm]=(document.getElementById('nStart').value||'20:00').split(':').map(Number);
  const [dh,dm]=(document.getElementById('dStart').value||'07:00').split(':').map(Number);
  const b = {
    displayName: document.getElementById('dName').value.trim(),
    transport: parseInt(document.getElementById('tr').value),
    controllerIp: document.getElementById('cIp').value.trim(),
    controllerMac: document.getElementById('cMac').value.trim(),
    espnowChannel: parseInt(document.getElementById('ch').value)||1,
    ssid: document.getElementById('ssid').value,
    password: document.getElementById('pwd').value,
    brightness: parseInt(document.getElementById('brt').value)||220,
    speakerVolume: parseInt(document.getElementById('vol').value)??3,
    nightTimeoutSec: parseInt(document.getElementById('nSec').value)||30,
    nightStartHour: nh, nightStartMin: nm,
    dayStartHour: dh, dayStartMin: dm,
    autoBrightness: document.getElementById('autoBrt').checked,
    nightSleepEnabled: document.getElementById('nSleep').checked,
    alarmAudioEnabled: document.getElementById('almAud').checked,
    rotated180: document.getElementById('rot').checked
  };
  fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(b)})
    .then(async r=>{ const t=await r.text(); document.getElementById('msg').innerText=t; showModal(r.ok?'CYD Settings':'Error', t); })
    .catch(e=>showModal('Error', String(e)));
}
function showModal(t,m){ document.getElementById('mT').innerText=t; document.getElementById('mM').innerText=m; document.getElementById('modalBg').style.display='flex'; }
function closeModal(){ document.getElementById('modalBg').style.display='none'; }
</script></body></html>
)HTML";

static void startServices() {
  if (s_otaStarted || !s_cfgPtr) return;

  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(s_hostname, sizeof(s_hostname), "HotTubCYD_%02X%02X", mac[4], mac[5]);

  MDNS.begin(s_hostname);
  ArduinoOTA.setHostname(s_hostname);
  ArduinoOTA.onProgress([](unsigned int, unsigned int) {
    esp_task_wdt_reset();
  });
  ArduinoOTA.begin();

  DefaultHeaders::Instance().addHeader("Connection", "close");
  s_cydServer.on("/", HTTP_GET, [](AsyncWebServerRequest* req) {
    const size_t totalLen = strlen_P(CYD_WEB_HTML);
    AsyncWebServerResponse* res = req->beginChunkedResponse("text/html",
      [totalLen](uint8_t* buffer, size_t maxLen, size_t index) -> size_t {
        if (index >= totalLen) return 0;
        size_t n = totalLen - index;
        if (n > maxLen) n = maxLen;
        memcpy_P(buffer, CYD_WEB_HTML + index, n);
        return n;
      });
    req->send(res);
  });

  s_cydServer.on("/api/config", HTTP_GET, [](AsyncWebServerRequest* req) {
    JsonDocument doc;
    doc["hostname"] = s_hostname;
    doc["mac"] = transportGetMacString();
    doc["ip"] = WiFi.localIP().toString();
    doc["version"] = CYD_FIRMWARE_VERSION;
    doc["displayName"] = s_cfgPtr->displayName;
    doc["transport"] = static_cast<int>(s_cfgPtr->transport);
    doc["rotated180"] = s_cfgPtr->rotated180;
    doc["brightness"] = s_cfgPtr->brightness;
    doc["autoBrightness"] = s_cfgPtr->autoBrightness;
    doc["nightSleepEnabled"] = s_cfgPtr->nightSleepEnabled;
    doc["alarmAudioEnabled"] = s_cfgPtr->alarmAudioEnabled;
    doc["speakerVolume"] = s_cfgPtr->speakerVolume;
    doc["nightTimeoutSec"] = s_cfgPtr->nightTimeoutSec;
    doc["nightStartHour"] = s_cfgPtr->nightStartHour;
    doc["nightStartMin"] = s_cfgPtr->nightStartMin;
    doc["dayStartHour"] = s_cfgPtr->dayStartHour;
    doc["dayStartMin"] = s_cfgPtr->dayStartMin;
    doc["ssid"] = s_cfgPtr->ssid;
    doc["controllerIp"] = s_cfgPtr->controllerIp;
    char cmac[18];
    snprintf(cmac, sizeof(cmac), "%02X:%02X:%02X:%02X:%02X:%02X",
             s_cfgPtr->controllerMac[0], s_cfgPtr->controllerMac[1], s_cfgPtr->controllerMac[2],
             s_cfgPtr->controllerMac[3], s_cfgPtr->controllerMac[4], s_cfgPtr->controllerMac[5]);
    doc["controllerMac"] = cmac;
    doc["espnowChannel"] = s_cfgPtr->espnowChannel;
    String out;
    serializeJson(doc, out);
    req->send(200, "application/json", out);
  });

  s_cydServer.on("/api/config", HTTP_POST,
    [](AsyncWebServerRequest* req) { (void)req; },
    nullptr,
    [](AsyncWebServerRequest* req, uint8_t* data, size_t len, size_t index, size_t total) {
      if (index + len != total) return;
      String body(reinterpret_cast<const char*>(data), len);
      JsonDocument doc;
      if (deserializeJson(doc, body)) {
        req->send(400, "text/plain", "Bad JSON");
        return;
      }
      if (doc["displayName"].is<const char*>()) strlcpy(s_cfgPtr->displayName, doc["displayName"].as<const char*>(), sizeof(s_cfgPtr->displayName));
      if (doc["transport"].is<int>()) {
        int t = doc["transport"].as<int>();
        if (t >= 0 && t <= 2) s_cfgPtr->transport = static_cast<TransportMode>(t);
      }
      if (doc["rotated180"].is<bool>()) s_cfgPtr->rotated180 = doc["rotated180"].as<bool>();
      if (doc["brightness"].is<int>()) s_cfgPtr->brightness = constrain(doc["brightness"].as<int>(), 10, 255);
      if (doc["autoBrightness"].is<bool>()) s_cfgPtr->autoBrightness = doc["autoBrightness"].as<bool>();
      if (doc["nightSleepEnabled"].is<bool>()) s_cfgPtr->nightSleepEnabled = doc["nightSleepEnabled"].as<bool>();
      if (doc["alarmAudioEnabled"].is<bool>()) s_cfgPtr->alarmAudioEnabled = doc["alarmAudioEnabled"].as<bool>();
      if (doc["speakerVolume"].is<int>()) s_cfgPtr->speakerVolume = constrain(doc["speakerVolume"].as<int>(), 0, 5);
      if (doc["nightTimeoutSec"].is<int>()) s_cfgPtr->nightTimeoutSec = constrain(doc["nightTimeoutSec"].as<int>(), 10, 600);
      if (doc["nightStartHour"].is<int>()) s_cfgPtr->nightStartHour = constrain(doc["nightStartHour"].as<int>(), 0, 23);
      if (doc["nightStartMin"].is<int>()) s_cfgPtr->nightStartMin = constrain(doc["nightStartMin"].as<int>(), 0, 59);
      if (doc["dayStartHour"].is<int>()) s_cfgPtr->dayStartHour = constrain(doc["dayStartHour"].as<int>(), 0, 23);
      if (doc["dayStartMin"].is<int>()) s_cfgPtr->dayStartMin = constrain(doc["dayStartMin"].as<int>(), 0, 59);
      if (doc["ssid"].is<const char*>()) strlcpy(s_cfgPtr->ssid, doc["ssid"].as<const char*>(), sizeof(s_cfgPtr->ssid));
      if (doc["password"].is<const char*>()) {
        const char* p = doc["password"].as<const char*>();
        if (p && strlen(p) > 0) strlcpy(s_cfgPtr->password, p, sizeof(s_cfgPtr->password));
      }
      if (doc["controllerIp"].is<const char*>()) strlcpy(s_cfgPtr->controllerIp, doc["controllerIp"].as<const char*>(), sizeof(s_cfgPtr->controllerIp));
      if (doc["controllerMac"].is<const char*>()) {
        int v[6];
        if (sscanf(doc["controllerMac"].as<const char*>(), "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6) {
          for (int i = 0; i < 6; i++) s_cfgPtr->controllerMac[i] = static_cast<uint8_t>(v[i]);
        }
      }
      if (doc["espnowChannel"].is<int>()) s_cfgPtr->espnowChannel = constrain(doc["espnowChannel"].as<int>(), 1, 13);

      cydStorageSave(*s_cfgPtr);
      // Defer UI redraw & transportReconfigure to loopTask so AsyncTCP doesn't
      // contend on the TFT SPI bus or tear down WiFi before sending the reply.
      s_pendingReapply = true;
      s_pendingReapplyMs = millis();
      req->send(200, "text/plain", "Saved");
    });

  s_cydServer.on("/update", HTTP_POST,
    [](AsyncWebServerRequest* req) {
      bool ok = s_uploadOk && !Update.hasError();
      req->send(ok ? 200 : 500, "text/plain", ok ? "Update OK. Rebooting..." : "Update Failed");
      if (ok) s_pendingRebootMs = millis();
    },
    [](AsyncWebServerRequest* req, String filename, size_t index, uint8_t* data, size_t len, bool final) {
      (void)req; (void)filename;
      if (index == 0) {
        s_uploadOk = false;
        if (len > 0 && data[0] != 0xE9) return;
        if (!Update.begin(UPDATE_SIZE_UNKNOWN)) return;
        s_uploadOk = true;
      }
      if (s_uploadOk && len > 0) {
        if (Update.write(data, len) != len) s_uploadOk = false;
      }
      if (final && s_uploadOk) {
        if (!Update.end(true)) s_uploadOk = false;
      }
    });

  s_cydServer.begin();
  s_otaStarted = true;
}

void cydOtaInit(CydConfig& cfg) {
  s_cfgPtr = &cfg;
  if (WiFi.status() == WL_CONNECTED) {
    startServices();
  }
}

void cydOtaUpdate() {
  if (s_pendingRebootMs > 0 && (millis() - s_pendingRebootMs >= 300)) {
    ESP.restart();
  }
  if (s_pendingReapply && s_cfgPtr && (millis() - s_pendingReapplyMs >= 150)) {
    s_pendingReapply = false;
    uiApplyRotationAndBrightness(tft, *s_cfgPtr);
    uiDrawCurrentScreen(tft, *s_cfgPtr, g_tubStatus);
    transportReconfigure(*s_cfgPtr);
  }
  if (!s_otaStarted && WiFi.status() == WL_CONNECTED) {
    startServices();
  }
  if (s_otaStarted) {
    ArduinoOTA.handle();
  }
}
