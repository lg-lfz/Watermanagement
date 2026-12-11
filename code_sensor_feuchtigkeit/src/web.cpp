#include "web.h"
#include "net.h"
#include "sensors.h"
#include "storage.h"
#include <LittleFS.h>
#include <math.h>

static AsyncWebServer server(80);

static String escapeJson(const String& s) {
  String out;
  out.reserve(s.length());
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '\\' || c == '"') out += '\\';
    out += c;
  }
  return out;
}

static String joinMeasurementsPath(const char* dirPath, const String& entryName) {
  String clean = entryName;
  while (clean.startsWith("/")) clean.remove(0, 1);

  String base = String(MEASUREMENTS_DIR);
  while (base.endsWith("/")) base.remove(base.length() - 1);
  if (!base.startsWith("/")) base = "/" + base;

  const String prefix = base.substring(1) + "/";
  if (clean.startsWith(prefix)) return "/" + clean;
  return base + "/" + clean;
}

// ---------- Startseite ----------

static void handleRoot(AsyncWebServerRequest* req) {
  String html;
  html.reserve(6500);

  html =
    "<!DOCTYPE html><html lang='de'><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>ESP Logger</title>"
    "<style>"
    "body{font-family:sans-serif;margin:16px;max-width:780px;color:#1f2933}"
    ".cards{display:flex;flex-wrap:wrap;gap:12px;margin:12px 0}"
    ".card{border:1px solid #ccc;border-radius:8px;padding:12px 16px;min-width:150px}"
    ".card .l{font-size:.85em;color:#666}"
    ".card .v{font-size:1.8em;font-weight:bold}"
    ".muted{color:#666;font-size:.9em}"
    "button{padding:8px 14px;border:0;border-radius:6px;font-size:.95em;cursor:pointer;margin-right:8px}"
    ".btn-start{background:#1f7a3e;color:#fff}"
    ".btn-stop{background:#b42318;color:#fff}"
    "button:disabled{opacity:.45;cursor:not-allowed}"
    "table{width:100%;border-collapse:collapse;margin-top:8px}"
    "th,td{padding:6px 8px;border-bottom:1px solid #e5e7eb;text-align:left}"
    "</style></head><body>"
    "<h2>ESP8266 Bodenfeuchte-Logger (CAP-SHYG)</h2>"
    "<div class='cards'>";

  for (int i = 0; i < NUM_VALUES; i++) {
    html += "<div class='card'><div class='l'>" + String(VALUE_LABELS[i]) + " (Live)</div>"
            "<div class='v'><span id='v" + String(i) + "'>&ndash;</span> " +
            String(VALUE_UNITS[i]) + "</div></div>";
  }

  html += "</div>"
          "<p class='muted'>Zeit: <span id='t'>&ndash;</span> &middot; "
          "Live-Alter: <span id='age'>&ndash;</span> s<br>"
          "Netz: <span id='net'>&ndash;</span></p>"
          "<p id='tsbox' style='display:none'>"
          "<button onclick='setTime()'>Uhrzeit vom Browser übernehmen</button> "
          "<span class='muted' id='tsmsg'></span></p>";

  html += "<hr><h3>5-Minuten-Messreihe</h3>"
          "<div>"
          "<button class='btn-start' id='btnStart' onclick='cmd(\"/api/start\")'>Messung starten</button>"
          "<button class='btn-stop' id='btnStop' onclick='cmd(\"/api/stop\")'>Messung stoppen &amp; speichern</button>"
          "</div>"
          "<p class='muted' id='recStatus'>Status wird geladen...</p>"
          "<div style='margin:12px 0'><canvas id='plotCanvas' width='740' height='220' style='width:100%;max-width:740px;border:1px solid #e5e7eb;border-radius:6px'></canvas></div>";

  size_t used = 0, total = 0;
  fsUsage(used, total);
  html += "<hr><h3>Gespeicherte Messdateien</h3>"
          "<p class='muted'>Speicher: <span id='fsUsed'>" + String(used / 1024) + "</span> / " +
          "<span id='fsTotal'>" + String(total / 1024) + "</span> KB</p>"
          "<div id='fileTableWrap'>Lade Dateien...</div>";

  html += "<script>"
    "function parseNum(s){if(!s)return NaN;return parseFloat(s.replace(',','.'));}"
    "function drawPlot(labels,vals){"
      "const c=document.getElementById('plotCanvas');"
      "if(!c||!c.getContext)return;"
      "const ctx=c.getContext('2d');"
      "const w=c.width,h=c.height;"
      "ctx.clearRect(0,0,w,h);"
      "ctx.strokeStyle='#cbd5e1';ctx.lineWidth=1;"
      "ctx.beginPath();ctx.moveTo(42,14);ctx.lineTo(42,h-26);ctx.lineTo(w-12,h-26);ctx.stroke();"
      "ctx.fillStyle='#475569';ctx.font='11px sans-serif';"
      "ctx.fillText('100%',6,20);ctx.fillText('50%',12,Math.round((14+h-26)/2));ctx.fillText('0%',16,h-24);"
      "if(!vals.length){ctx.fillText('Noch keine 5-Minuten-Messwerte in aktiver Messung',56,42);return;}"
      "const px0=44,px1=w-16,py0=14,py1=h-26;"
      "ctx.strokeStyle='#1565c0';ctx.lineWidth=2;ctx.beginPath();"
      "vals.forEach((v,idx)=>{"
        "const clamped=Math.max(0,Math.min(100,isNaN(v)?0:v));"
        "const x=vals.length===1?(px0+px1)/2:px0+(idx/(vals.length-1))*(px1-px0);"
        "const y=py1-(clamped/100)*(py1-py0);"
        "if(idx===0)ctx.moveTo(x,y);else ctx.lineTo(x,y);"
      "});"
      "ctx.stroke();"
      "ctx.fillStyle='#334155';"
      "ctx.fillText(labels[0]||'',px0,h-8);"
      "if(labels.length>1)ctx.fillText(labels[labels.length-1]||'',Math.max(px0,px1-85),h-8);"
    "}"
    "async function refreshChart(){"
      "try{"
        "const r=await fetch('/api/active.csv',{cache:'no-store'});"
        "const txt=await r.text();"
        "const lines=txt.trim().split(/\\r?\\n/).filter(Boolean);"
        "const labels=[],vals=[];"
        "for(let i=1;i<lines.length;i++){"
          "const p=lines[i].split(';');"
          "if(p.length>=3){labels.push(p[1]||p[0]);vals.push(parseNum(p[2]));}"
        "}"
        "drawPlot(labels,vals);"
      "}catch(e){}"
    "}"
    "async function refreshFiles(){"
      "try{"
        "const r=await fetch('/api/files',{cache:'no-store'});"
        "const d=await r.json();"
        "if(document.getElementById('fsUsed')){"
          "document.getElementById('fsUsed').textContent=Math.round(d.used_bytes/1024);"
          "document.getElementById('fsTotal').textContent=Math.round(d.total_bytes/1024);"
        "}"
        "if(!d.files||!d.files.length){"
          "document.getElementById('fileTableWrap').innerHTML='<p class=\"muted\">Noch keine gespeicherten Messdateien vorhanden.</p>';"
          "return;"
        "}"
        "let rows='<table><tr><th>Datei</th><th>Größe</th><th>Aktionen</th></tr>';"
        "for(const f of d.files){"
          "const enc=encodeURIComponent(f.path);"
          "rows+='<tr><td>'+f.name+'</td><td>'+f.size+' B</td>'"
          "+'<td><a href=\"/download?f='+enc+'\">CSV Download</a> &middot; '"
          "+'<a href=\"/delete?f='+enc+'\" onclick=\"return confirm(\\'Datei löschen?\\')\">Löschen</a></td></tr>';"
        "}"
        "rows+='</table>';"
        "document.getElementById('fileTableWrap').innerHTML=rows;"
      "}catch(e){}"
    "}"
    "async function cmd(url){"
      "try{await fetch(url,{method:'POST'});}catch(e){}"
      "await upd();await refreshChart();await refreshFiles();"
    "}"
    "function upd(){"
      "fetch('/api/values',{cache:'no-store'}).then(r=>r.json()).then(d=>{"
        "document.getElementById('t').textContent=d.time||'nicht synchronisiert';"
        "document.getElementById('age').textContent=d.age_s;"
        "document.getElementById('net').textContent=d.net;"
        "document.getElementById('tsbox').style.display=(!d.time||d.ap)?'block':'none';"
        "d.values.forEach((x,i)=>{"
          "document.getElementById('v'+i).textContent="
            "x.value===null?'–':x.value.toLocaleString('de-DE',"
            "{minimumFractionDigits:x.dec,maximumFractionDigits:x.dec});"
        "});"
        "document.getElementById('btnStart').disabled=!!d.recording;"
        "document.getElementById('btnStop').disabled=!d.recording;"
        "document.getElementById('recStatus').textContent=d.recording"
          "?('Messung läuft | Gespeicherte 5-Min-Werte: '+d.samples+' | Nächster Wert in: '+d.next_in_s+' s')"
          ":('Messung gestoppt | Letzte gespeicherte Datei: '+(d.last_saved||'keine'));"
      "}).catch(()=>{document.getElementById('t').textContent='keine Verbindung';});"
    "}"
    "function setTime(){"
      "fetch('/api/settime',{method:'POST',"
        "body:new URLSearchParams({epoch:Math.floor(Date.now()/1000)})})"
      ".then(r=>{document.getElementById('tsmsg').textContent=r.ok?'gesetzt':'Fehler';upd();});"
    "}"
    "drawPlot([],[]);upd();refreshChart();refreshFiles();"
    "setInterval(upd," + String(SAMPLE_INTERVAL_MS) + ");"
    "setInterval(refreshChart,5000);"
    "setInterval(refreshFiles,5000);"
    "</script></body></html>";

  req->send(200, "text/html; charset=utf-8", html);
}

// ---------- JSON-API ----------

static void handleApiValues(AsyncWebServerRequest* req) {
  String now = formatLocalTime("%d.%m.%Y %H:%M:%S");

  String json = "{\"time\":";
  json += now.length() ? "\"" + now + "\"" : String("null");
  json += ",\"net\":\"" + escapeJson(networkInfo()) + "\"";
  json += ",\"ap\":" + String(apActive() ? "true" : "false");
  json += ",\"age_s\":" + String(haveValues ? (millis() - currentValuesMillis) / 1000 : 0);
  json += ",\"recording\":" + String(isRecording() ? "true" : "false");
  json += ",\"samples\":" + String(getRecordedSampleCount());
  json += ",\"next_in_s\":" + String(getNextLogInSec());
  json += ",\"last_saved\":\"" + escapeJson(getLastSavedMeasurement()) + "\"";
  json += ",\"values\":[";
  for (int i = 0; i < NUM_VALUES; i++) {
    if (i) json += ",";
    float v = currentValues[i];
    json += "{\"name\":\"" + escapeJson(String(CSV_HEADER_VALUES[i])) +
            "\",\"unit\":\"" + escapeJson(String(VALUE_UNITS[i])) +
            "\",\"dec\":" + String(VALUE_DECIMALS[i]) +
            ",\"value\":" + ((haveValues && !isnan(v)) ? String(v, VALUE_DECIMALS[i]) : String("null")) + "}";
  }
  json += "]}";

  req->send(200, "application/json; charset=utf-8", json);
}

static void handleApiStart(AsyncWebServerRequest* req) {
  bool ok = startMeasurement();
  req->send(ok ? 200 : 400, "application/json; charset=utf-8", ok ? "{\"ok\":true}" : "{\"ok\":false}");
}

static void handleApiStop(AsyncWebServerRequest* req) {
  bool ok = stopMeasurement();
  req->send(ok ? 200 : 400, "application/json; charset=utf-8", ok ? "{\"ok\":true}" : "{\"ok\":false}");
}

static void handleApiActiveCsv(AsyncWebServerRequest* req) {
  if (!LittleFS.exists(ACTIVE_LOG_PATH)) {
    req->send(200, "text/csv; charset=utf-8", "");
    return;
  }
  req->send(LittleFS, ACTIVE_LOG_PATH, "text/csv; charset=utf-8", false);
}

static void handleApiFiles(AsyncWebServerRequest* req) {
  size_t used = 0, total = 0;
  fsUsage(used, total);

  String json = "{\"used_bytes\":" + String(used) + ",\"total_bytes\":" + String(total) + ",\"files\":[";
  bool first = true;

  if (LittleFS.exists(MEASUREMENTS_DIR)) {
    Dir mDir = LittleFS.openDir(MEASUREMENTS_DIR);
    while (mDir.next()) {
      String p = joinMeasurementsPath(MEASUREMENTS_DIR, mDir.fileName());
      if (!isSafeLogPath(p)) continue;

      String displayName = p;
      const String prefix = String(MEASUREMENTS_DIR) + "/";
      if (displayName.startsWith(prefix)) displayName.remove(0, prefix.length());

      if (!first) json += ",";
      first = false;
      json += "{\"path\":\"" + escapeJson(p) +
              "\",\"name\":\"" + escapeJson(displayName) +
              "\",\"size\":" + String(mDir.fileSize()) + "}";
    }
  }

  Dir rDir = LittleFS.openDir("/");
  while (rDir.next()) {
    String p = normPath(rDir.fileName());
    if (!isSafeLogPath(p)) continue;

    if (!first) json += ",";
    first = false;
    json += "{\"path\":\"" + escapeJson(p) +
            "\",\"name\":\"" + escapeJson(p.substring(1)) +
            "\",\"size\":" + String(rDir.fileSize()) + "}";
  }

  json += "]}";
  req->send(200, "application/json; charset=utf-8", json);
}

static void handleSetTime(AsyncWebServerRequest* req) {
  if (!req->hasParam("epoch", true)) {
    req->send(400, "text/plain", "epoch fehlt");
    return;
  }
  uint32_t epoch = strtoul(req->getParam("epoch", true)->value().c_str(), nullptr, 10);
  if (setTimeFromEpoch(epoch)) req->send(200, "text/plain", "OK");
  else                         req->send(400, "text/plain", "ungueltige Zeit");
}

// ---------- Dateien ----------

static void handleDownload(AsyncWebServerRequest* req) {
  String p = req->hasParam("f") ? req->getParam("f")->value() : "";
  if (!isSafeLogPath(p) || !LittleFS.exists(p)) {
    req->send(404, "text/plain", "Nicht gefunden");
    return;
  }
  req->send(LittleFS, p, "text/csv", true);
}

static void handleDelete(AsyncWebServerRequest* req) {
  String p = req->hasParam("f") ? req->getParam("f")->value() : "";
  if (isSafeLogPath(p) && LittleFS.exists(p)) {
    LittleFS.remove(p);
  }
  req->redirect("/");
}

// ---------- Setup ----------

void setupWebServer() {
  server.on("/",               HTTP_GET,  handleRoot);
  server.on("/api/values",     HTTP_GET,  handleApiValues);
  server.on("/api/start",      HTTP_POST, handleApiStart);
  server.on("/api/stop",       HTTP_POST, handleApiStop);
  server.on("/api/active.csv", HTTP_GET,  handleApiActiveCsv);
  server.on("/api/files",      HTTP_GET,  handleApiFiles);
  server.on("/api/settime",    HTTP_POST, handleSetTime);
  server.on("/download",       HTTP_GET,  handleDownload);
  server.on("/delete",         HTTP_GET,  handleDelete);
  server.onNotFound([](AsyncWebServerRequest* req) {
    req->send(404, "text/plain", "Nicht gefunden");
  });
  server.begin();
}
