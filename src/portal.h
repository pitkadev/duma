// Setup from a phone: Duma opens its own Wi-Fi network, the phone joins it (a QR code on the
// screen) and gets a settings page (a captive portal: it usually opens by itself). The page sets
// the home Wi-Fi, the AI service and its key, the voice key and the voice. Keys are never sent back
// to the page: an empty key field keeps the saved key.
//
// While the setup screen is open, the same page is also served on Duma's address in the home
// Wi-Fi (if it is connected), so a phone that stays online can use it too.
#pragma once
#include <ArduinoJson.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_random.h>

#include <functional>

namespace portal {

static const char PAGE[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Duma setup</title>
<style>
:root{--bg:#0b0d11;--card:#151920;--line:#2a303b;--text:#e3e7ee;--dim:#8d97a5;--acc:#4f94dc;--good:#3cbf73;--bad:#e06464}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--text);font:16px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
main{max-width:560px;margin:0 auto;padding:18px 16px 40px}
h1{font-size:24px;margin:6px 0 2px}h2{font-size:15px;text-transform:uppercase;letter-spacing:.06em;color:var(--dim);margin:0 0 10px}
.sub{color:var(--dim);margin:0 0 18px}
section{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:16px;margin:0 0 14px}
label{display:block;font-size:14px;color:var(--dim);margin:10px 0 4px}label:first-of-type{margin-top:0}
input,select{width:100%;padding:11px 12px;border-radius:10px;border:1px solid var(--line);background:#0e1116;color:var(--text);font:inherit}
input:focus,select:focus{outline:2px solid var(--acc);border-color:transparent}
.row{display:flex;gap:10px;align-items:center}.row input[type=checkbox]{width:22px;height:22px;margin:0;accent-color:var(--acc)}
.row label{margin:0;color:var(--text);font-size:16px}
.hint{font-size:13px;color:var(--dim);margin:6px 0 0}.hint a{color:var(--acc)}
.ok{color:var(--good)}.bad{color:var(--bad)}
button{width:100%;padding:14px;border:0;border-radius:12px;background:var(--acc);color:#fff;font:600 17px system-ui,sans-serif;margin-top:4px}
button:disabled{opacity:.5}
#msg{text-align:center;margin:14px 0 0;min-height:1.4em}
.hidden{display:none}
</style></head><body><main>
<h1>Duma</h1><p class="sub">Set up your Cardputer. Nothing here leaves the device except to the services you choose.</p>
<form id="f" autocomplete="off">
<section><h2>Wi-Fi</h2>
<label for="ssid">Network Duma uses to reach the internet</label>
<select id="ssid"></select>
<input id="ssid2" class="hidden" placeholder="Network name" style="margin-top:8px">
<label for="pass">Password</label>
<input id="pass" type="password" placeholder="Wi-Fi password">
<p class="hint" id="wifihint"></p>
</section>
<section><h2>AI service</h2>
<label for="provider">Service</label>
<select id="provider"></select>
<div id="urlbox" class="hidden"><label for="url">API address (OpenAI-compatible chat completions)</label>
<input id="url" placeholder="https://example.com/v1/chat/completions"></div>
<label for="key">API key</label>
<input id="key" type="password" placeholder="Paste your key">
<p class="hint" id="keyhint"></p>
<label for="model">Model</label>
<input id="model" list="models">
<datalist id="models"></datalist>
</section>
<section><h2>Voice</h2>
<label for="groq">Groq key for voice input (hold Opt and speak)</label>
<input id="groq" type="password" placeholder="Paste your Groq key">
<p class="hint" id="groqhint"></p>
<label for="voice">Voice for reading answers</label>
<select id="voice"></select>
<div class="row" style="margin-top:12px"><input type="checkbox" id="speak"><label for="speak">Read answers aloud</label></div>
<div class="row" style="margin-top:10px"><input type="checkbox" id="russian"><label for="russian">Russian letters on the keyboard (hold Tab)</label></div>
</section>
<button id="save">Save</button><p id="msg"></p>
</form>
<script>
const $=id=>document.getElementById(id);let S;
function opt(sel,v,t){const o=document.createElement('option');o.value=v;o.textContent=t||v;sel.appendChild(o);return o}
function prov(){return S.providers.find(p=>p.name==$('provider').value)}
function onProvider(first){const p=prov();$('urlbox').classList.toggle('hidden',p.name!='Custom');
 if(!first){$('model').value=p.model;$('url').value=p.url}
 $('models').innerHTML='';for(const m of p.models||[])opt($('models'),m);
 $('key').placeholder=p.has_key?'Saved. Leave empty to keep':(p.name=='Custom'?'Key (if your server needs one)':'Paste your key');
 $('keyhint').innerHTML=p.keys?'Get a key at <a href="'+p.keys+'" target="_blank">'+p.keys.replace('https://','')+'</a>':'';
 groqHint()}
function groqHint(){const g=$('provider').value=='Groq';
 const gk=S.providers.find(p=>p.name=='Groq').has_key;
 $('groq').placeholder=S.has_groq_key?'Saved. Leave empty to keep':(g?'Not needed: the Groq key above is used':gk?'Not needed: your saved Groq key is used':'Paste your Groq key');
 $('groqhint').innerHTML=g?'Groq is chosen above, so its key also does voice input.':'Voice input uses Groq Whisper. A free key: <a href="https://console.groq.com/keys" target="_blank">console.groq.com/keys</a>'}
function onSsid(){const o=$('ssid').value=='\u0000other';$('ssid2').classList.toggle('hidden',!o);
 const known=S.saved.includes($('ssid').value);$('pass').placeholder=known?'Saved. Leave empty to keep':'Wi-Fi password';}
fetch('/state').then(r=>r.json()).then(s=>{S=s;
 const sel=$('ssid');const seen=new Set();
 if(s.connected){opt(sel,s.connected,s.connected+' (connected)');seen.add(s.connected)}
 for(const n of s.nets)if(!seen.has(n)){seen.add(n);opt(sel,n,n+(s.saved.includes(n)?' (saved)':''))}
 for(const n of s.saved)if(!seen.has(n)){seen.add(n);opt(sel,n,n+' (saved, not in range)')}
 opt(sel,'\u0000other','Other network...');if(!seen.size)sel.value='\u0000other';
 $('wifihint').textContent=s.connected?'Connected to '+s.connected+'.':(s.saved.length?'':'Duma has no Wi-Fi saved yet.');
 for(const p of s.providers)opt($('provider'),p.name);$('provider').value=s.provider;
 for(const v of s.voices)opt($('voice'),v);$('voice').value=s.voice;
 $('model').value=s.model;$('url').value=s.api_url;$('speak').checked=s.speak;$('russian').checked=s.russian;
 onProvider(true);onSsid()});
$('ssid').onchange=onSsid;$('provider').onchange=()=>onProvider(false);
$('f').onsubmit=e=>{e.preventDefault();const b={};
 let ssid=$('ssid').value=='\u0000other'?$('ssid2').value.trim():$('ssid').value;
 if(ssid){const w={ssid};if($('pass').value)w.pass=$('pass').value;b.wifi=[w]}
 b.provider=$('provider').value;b.model=$('model').value.trim();
 if(b.provider=='Custom')b.api_url=$('url').value.trim();
 if($('key').value.trim())b.api_key=$('key').value.trim();
 if($('groq').value.trim())b.groq_key=$('groq').value.trim();
 b.voice=$('voice').value;b.speak=$('speak').checked;b.russian=$('russian').checked;
 if(b.provider!='Custom'&&!prov().has_key&&!b.api_key){$('msg').className='bad';$('msg').textContent='Paste the API key first.';return}
 $('save').disabled=true;$('msg').className='';$('msg').textContent='Saving...';
 fetch('/save',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(b)}).then(r=>r.json()).then(r=>{
  $('msg').className='ok';$('msg').textContent='Saved! '+(ssid?'Duma is joining '+ssid+' now. ':'')+'You can close this page.'})
 .catch(()=>{$('save').disabled=false;$('msg').className='bad';$('msg').textContent='Could not reach Duma. Is the phone still on its Wi-Fi?'})};
</script></main></body></html>)HTML";

static DNSServer dns;
static WebServer *server = nullptr;
static String apName, apPass;
static bool running = false;
static uint32_t savedAt = 0;  // when settings came in (0: not yet)

// Fills the page's starting values (never the keys themselves).
static std::function<void(JsonDocument &)> fillState;
// Applies what the page sent.
static std::function<void(JsonDocument &)> onSave;

static String randomDigits(int n) {
  String s;
  for (int i = 0; i < n; i++) s += char('0' + esp_random() % 10);
  return s;
}

// Phones probe a fixed address to find captive portals; any unknown address gets the page.
static void redirect() {
  server->sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/", true);
  server->send(302, "text/plain", "");
}

static void start(std::function<void(JsonDocument &)> state, std::function<void(JsonDocument &)> save, int channel) {
  if (running) return;
  fillState = state;
  onSave = save;
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char name[16];
  snprintf(name, sizeof name, "Duma-%02X%02X", mac[4], mac[5]);
  apName = name;
  apPass = randomDigits(8);  // a new one every time the setup screen opens
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(apName.c_str(), apPass.c_str(), channel);
  delay(100);
  dns.setErrorReplyCode(DNSReplyCode::NoError);
  dns.start(53, "*", WiFi.softAPIP());

  server = new WebServer(80);
  server->on("/", HTTP_GET, []() {
    server->sendHeader("Cache-Control", "no-store");
    server->send_P(200, "text/html", PAGE);
  });
  server->on("/state", HTTP_GET, []() {
    JsonDocument doc;
    fillState(doc);
    String out;
    serializeJson(doc, out);
    server->sendHeader("Cache-Control", "no-store");
    server->send(200, "application/json", out);
  });
  server->on("/save", HTTP_POST, []() {
    JsonDocument doc;
    if (deserializeJson(doc, server->arg("plain"))) {
      server->send(400, "application/json", "{\"ok\":false}");
      return;
    }
    onSave(doc);
    savedAt = millis();
    server->send(200, "application/json", "{\"ok\":true}");
  });
  server->onNotFound(redirect);
  server->begin();
  savedAt = 0;
  running = true;
}

static void poll() {
  if (!running) return;
  dns.processNextRequest();
  server->handleClient();
}

static void stop() {
  if (!running) return;
  server->stop();
  delete server;
  server = nullptr;
  dns.stop();
  WiFi.softAPdisconnect(true);  // turns the access point off; a home connection stays
  running = false;
}

static bool phoneJoined() { return running && WiFi.softAPgetStationNum() > 0; }

// What the QR code says: first how to join Duma's network, then (once a phone is on it) the page.
static String joinQr() { return "WIFI:T:WPA;S:" + apName + ";P:" + apPass + ";;"; }
static String pageUrl() { return "http://" + WiFi.softAPIP().toString() + "/"; }

}  // namespace portal
