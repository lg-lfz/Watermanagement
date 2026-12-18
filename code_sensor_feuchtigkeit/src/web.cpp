#include "web.h"
#include "net.h"
#include "sensors.h"
#include "storage.h"
#include <LittleFS.h>
#include <math.h>
#include <memory>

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

static void handleRootLarge(AsyncWebServerRequest* req) {
  String html;
  html.reserve(22000);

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
    ".storage-status{margin:10px 0;padding:10px 12px;border-left:4px solid #2563eb;background:#eff6ff;font-size:1.08em}"
    ".storage-status strong{font-size:1.12em}"
    ".plot-wrap{position:relative;margin:12px 0}"
    ".plot-tooltip{display:none;position:absolute;pointer-events:none;background:#111827;color:#fff;"
      "padding:5px 8px;border-radius:4px;font-size:.82em;white-space:nowrap}"
    "input.download-name{width:190px;padding:6px;border:1px solid #cbd5e1;border-radius:5px;margin-right:6px}"
    ".download-button{padding:6px 10px;background:#e5e7eb}"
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
          "<p id='rangeWarning' style='display:none;background:#fee2e2;color:#991b1b;"
          "padding:10px 12px;border:1px solid #f87171;border-radius:6px;"
          "font-weight:bold'>Warnung: Die gemessenen Werte liegen außerhalb des Messbereichs des Sensors "
          "(gültiger Bereich: 300 bis 700). Gemessener A0-Rohwert: "
          "<span id='rangeWarningRaw'>&ndash;</span></p>"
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
          "<div class='plot-wrap'><canvas id='plotCanvas' width='740' height='300' style='width:100%;max-width:740px;height:300px;border:1px solid #e5e7eb;border-radius:6px;background:#fff'></canvas>"
          "<div id='plotTooltip' class='plot-tooltip'></div></div>";

  size_t used = 0, total = 0;
  fsUsage(used, total);
  html += "<hr><h3>Gespeicherte Messdateien</h3>"
          "<p class='storage-status'><strong>Speicher</strong><br>"
          "Belegt: <span id='fsUsed'>" + String(used / 1024) + "</span> KB &middot; "
          "Gesamt: <span id='fsTotal'>" + String(total / 1024) + "</span> KB &middot; "
          "<strong>Freier Speicher: <span id='fsFree'>" + String((total > used ? total - used : 0) / 1024) + "</span> KB</strong><br>"
          "<span id='fsEstimate'>Reichweite wird berechnet...</span></p>"
          "<div id='fileTableWrap'>Lade Dateien...</div>";

  html += "<script>"
    "function parseNum(s){if(!s)return NaN;return parseFloat(s.replace(',','.'));}"
    "function parseCsvTime(date,time){"
      "if(!date)return null;"
      "if(/^\\d{4}-\\d{2}-\\d{2}$/.test(date)&&/^\\d{2}:\\d{2}:\\d{2}$/.test(time||'')){"
        "const dp=date.split('-').map(Number),tp=time.split(':').map(Number);"
        "const d=new Date(dp[0],dp[1]-1,dp[2],tp[0],tp[1],tp[2]);"
        "return isNaN(d.getTime())?null:d;"
      "}"
      "return null;"
    "}"
    "function plotTimeLabel(d,spanDays){"
      "const p=n=>String(n).padStart(2,'0');"
      "if(spanDays>1)return p(d.getDate())+'.'+p(d.getMonth()+1)+'. '+p(d.getHours())+':'+p(d.getMinutes());"
      "return p(d.getHours())+':'+p(d.getMinutes())+(spanDays<0.04?':'+p(d.getSeconds()):'');"
    "}"
    "function drawPlot(points){"
      "const c=document.getElementById('plotCanvas');"
      "if(!c||!c.getContext)return;"
      "c._sourcePoints=points;c._plot=null;"
      "const rect=c.getBoundingClientRect();"
      "const cssW=Math.max(320,rect.width||740),cssH=300;"
      "const dpr=window.devicePixelRatio||1;"
      "c.width=Math.round(cssW*dpr);c.height=Math.round(cssH*dpr);"
      "const ctx=c.getContext('2d');"
      "ctx.setTransform(dpr,0,0,dpr,0,0);"
      "const w=cssW,h=cssH;"
      "ctx.clearRect(0,0,w,h);"
      "const left=58,right=14,top=18,bottom=38;"
      "const pw=w-left-right,ph=h-top-bottom;"
      "ctx.fillStyle='#334155';ctx.font='12px sans-serif';"
      "ctx.textAlign='center';ctx.fillText('Zeit',left+pw/2,h-8);"
      "ctx.save();ctx.translate(14,top+ph/2);ctx.rotate(-Math.PI/2);ctx.fillText('Feuchtigkeit (%)',0,0);ctx.restore();"
      "const valid=points.filter(p=>p.time&&Number.isFinite(p.value));"
      "if(!valid.length){ctx.textAlign='left';ctx.fillText('Noch keine 5-Minuten-Messwerte in aktiver Messung',left+8,top+20);return;}"
      "const values=valid.map(p=>p.value);"
      "let rawMin=Math.min(...values),rawMax=Math.max(...values);"
      "let pad=(rawMax-rawMin)*0.12;if(pad<2)pad=2;"
      "let yMin=Math.max(0,Math.floor((rawMin-pad)/5)*5);"
      "let yMax=Math.min(100,Math.ceil((rawMax+pad)/5)*5);"
      "if(yMax<=yMin){yMin=Math.max(0,yMin-5);yMax=Math.min(100,yMax+5);}"
      "let tMin=Math.min(...valid.map(p=>p.time.getTime()));"
      "let tMax=Math.max(...valid.map(p=>p.time.getTime()));"
      "if(tMax===tMin)tMax=tMin+300000;"
      "const xFor=t=>left+(t-tMin)/(tMax-tMin)*pw;"
      "const yFor=v=>top+ph-(v-yMin)/(yMax-yMin)*ph;"
      "ctx.font='11px sans-serif';ctx.textAlign='right';ctx.textBaseline='middle';"
      "ctx.strokeStyle='#e2e8f0';ctx.fillStyle='#475569';ctx.lineWidth=1;"
      "for(let i=0;i<=5;i++){"
        "const v=yMin+(yMax-yMin)*i/5,y=yFor(v);"
        "ctx.beginPath();ctx.moveTo(left,y);ctx.lineTo(left+pw,y);ctx.stroke();"
        "ctx.fillText(v.toFixed(v%1?1:0),left-7,y);"
      "}"
      "ctx.textAlign='center';ctx.textBaseline='top';"
      "const spanDays=(tMax-tMin)/86400000;"
      "for(let i=0;i<=5;i++){"
        "const t=tMin+(tMax-tMin)*i/5,x=xFor(t);"
        "ctx.beginPath();ctx.moveTo(x,top);ctx.lineTo(x,top+ph);ctx.stroke();"
        "ctx.fillText(plotTimeLabel(new Date(t),spanDays),x,top+ph+8);"
      "}"
      "ctx.strokeStyle='#94a3b8';ctx.beginPath();ctx.moveTo(left,top);ctx.lineTo(left,top+ph);ctx.lineTo(left+pw,top+ph);ctx.stroke();"
      "ctx.strokeStyle='#2563eb';ctx.fillStyle='#2563eb';ctx.lineWidth=2;ctx.beginPath();"
      "valid.forEach((p,i)=>{const x=xFor(p.time.getTime()),y=yFor(p.value);if(i===0)ctx.moveTo(x,y);else ctx.lineTo(x,y);});"
      "ctx.stroke();"
      "valid.forEach(p=>{const x=xFor(p.time.getTime()),y=yFor(p.value);ctx.beginPath();ctx.arc(x,y,2.5,0,Math.PI*2);ctx.fill();});"
      "c._plot={points:valid,xFor,yFor,left,top,pw,ph};"
    "}"
    "async function refreshChart(){"
      "try{"
        "const r=await fetch('/api/active.csv',{cache:'no-store'});"
        "const txt=await r.text();"
        "const lines=txt.trim().split(/\\r?\\n/).filter(Boolean);"
        "const points=[];"
        "for(let i=1;i<lines.length;i++){"
          "const p=lines[i].split(';');"
          "const time=parseCsvTime(p[0],p[1]);"
          "const value=parseNum(p[2]);"
          "if(time&&Number.isFinite(value))points.push({time,value});"
        "}"
        "drawPlot(points);"
      "}catch(e){}"
    "}"
    "async function refreshFiles(){"
      "try{"
        "const r=await fetch('/api/files',{cache:'no-store'});"
        "const d=await r.json();"
        "if(document.getElementById('fsUsed')){"
          "document.getElementById('fsUsed').textContent=Math.round(d.used_bytes/1024);"
          "document.getElementById('fsTotal').textContent=Math.round(d.total_bytes/1024);"
          "document.getElementById('fsFree').textContent=Math.round(d.free_bytes/1024);"
          "const seconds=d.free_bytes/d.bytes_per_measurement*d.measure_interval_s;"
          "document.getElementById('fsEstimate').textContent="
            "'Freier Speicher reicht bei einer Messung alle '+Math.round(d.measure_interval_s/60)+' Minuten "
            "ca. '+formatDuration(seconds)+' (Schätzung).';"
        "}"
        "if(!d.files||!d.files.length){"
          "document.getElementById('fileTableWrap').innerHTML='<p class=\"muted\">Noch keine gespeicherten Messdateien vorhanden.</p>';"
          "return;"
        "}"
        "let rows='<table><tr><th>Datei</th><th>Größe</th><th>Downloadname</th><th>Aktionen</th></tr>';"
        "for(let i=0;i<d.files.length;i++){"
          "const f=d.files[i];"
          "const enc=encodeURIComponent(f.path);"
          "rows+='<tr><td>'+f.name+'</td><td>'+f.size+' B</td>'"
          "+'<td><input class=\"download-name\" id=\"downloadName'+i+'\" placeholder=\"Leer = Datum/Uhrzeit\" maxlength=\"80\"></td>'"
          "+'<td><button class=\"download-button\" data-download data-path=\"'+enc+'\" data-name-id=\"downloadName'+i+'\">CSV Download</button> &middot; '"
          "+'<a href=\"/delete?f='+enc+'\" onclick=\"return confirm(\\'Datei löschen?\\')\">Löschen</a></td></tr>';"
        "}"
        "rows+='</table>';"
        "document.getElementById('fileTableWrap').innerHTML=rows;"
        "document.querySelectorAll('[data-download]').forEach(button=>{"
          "button.addEventListener('click',()=>downloadFile(decodeURIComponent(button.dataset.path),button.dataset.nameId));"
        "});"
      "}catch(e){}"
    "}"
    "function formatDuration(seconds){"
      "seconds=Math.max(0,Math.floor(seconds));"
      "const days=Math.floor(seconds/86400);seconds-=days*86400;"
      "const hours=Math.floor(seconds/3600);seconds-=hours*3600;"
      "const minutes=Math.floor(seconds/60);"
      "const parts=[];"
      "if(days)parts.push(days+(days===1?' Tag':' Tage'));"
      "if(hours||days)parts.push(hours+(hours===1?' Stunde':' Stunden'));"
      "parts.push(minutes+(minutes===1?' Minute':' Minuten'));"
      "return parts.join(' und ');"
    "}"
    "function downloadFile(path,nameInputId){"
      "let name=document.getElementById(nameInputId).value.trim();"
      "if(!name){"
        "const d=new Date();"
        "const p=n=>String(n).padStart(2,'0');"
        "name=d.getFullYear()+'-'+p(d.getMonth()+1)+'-'+p(d.getDate())+'_'+p(d.getHours())+'-'+p(d.getMinutes())+'-'+p(d.getSeconds());"
      "}"
      "if(!/\\.csv$/i.test(name))name+= '.csv';"
      "location.href='/download?f='+encodeURIComponent(path)+'&name='+encodeURIComponent(name);"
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
            "x.value===null?'':x.value.toLocaleString('de-DE',"
            "{minimumFractionDigits:x.dec,maximumFractionDigits:x.dec});"
        "});"
        "document.getElementById('rangeWarning').style.display=d.out_of_range?'block':'none';"
        "document.getElementById('rangeWarningRaw').textContent="
          "(d.raw===null?'–':d.raw.toLocaleString('de-DE',{minimumFractionDigits:1,maximumFractionDigits:1}));"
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
    "const plotCanvas=document.getElementById('plotCanvas');"
    "plotCanvas.addEventListener('mousemove',e=>{"
      "const plot=plotCanvas._plot;"
      "if(!plot)return;"
      "const rect=plotCanvas.getBoundingClientRect();"
      "const mx=(e.clientX-rect.left)/rect.width* (Math.max(320,rect.width||740));"
      "const my=(e.clientY-rect.top)/rect.height*300;"
      "let nearest=null,best=Infinity;"
      "plot.points.forEach(p=>{"
        "const x=plot.xFor(p.time.getTime()),y=plot.yFor(p.value);"
        "const dist=Math.hypot(x-mx,y-my);"
        "if(dist<best){best=dist;nearest=p;}"
      "});"
      "const tooltip=document.getElementById('plotTooltip');"
      "if(!nearest||best>30){tooltip.style.display='none';return;}"
      "tooltip.textContent=nearest.time.toLocaleString('de-DE')+' – '+"
        "nearest.value.toLocaleString('de-DE',{minimumFractionDigits:1,maximumFractionDigits:1})+' %';"
      "tooltip.style.display='block';"
      "tooltip.style.left=Math.max(4,Math.min(rect.width-140,e.clientX-rect.left+8))+'px';"
      "tooltip.style.top=Math.max(4,e.clientY-rect.top-32)+'px';"
    "});"
    "plotCanvas.addEventListener('mouseleave',()=>{document.getElementById('plotTooltip').style.display='none';});"
    "let resizeTimer;"
    "window.addEventListener('resize',()=>{clearTimeout(resizeTimer);resizeTimer=setTimeout(()=>drawPlot(plotCanvas._sourcePoints||[]),120);});"
    "drawPlot([]);upd();refreshChart();refreshFiles();"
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
  const float rawValue = haveValues ? currentValues[1] : NAN;
  json += ",\"raw\":" + ((haveValues && !isnan(rawValue)) ? String(rawValue, 1) : String("null"));
  json += ",\"out_of_range\":" +
          String(haveValues && !isnan(rawValue) && (rawValue < MOIST_RAW_MIN || rawValue > MOIST_RAW_MAX)
                 ? "true" : "false");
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
  uint32_t minutes = 5;
  if (req->hasParam("interval")) {
    minutes = req->getParam("interval")->value().toInt();
  }
  if (minutes != 2 && minutes != 5 && minutes != 10) minutes = 5;
  bool ok = startMeasurement(minutes);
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

  const size_t freeBytes = total > used ? total - used : 0;
  String json = "{\"used_bytes\":" + String(used) + ",\"total_bytes\":" + String(total) +
                ",\"free_bytes\":" + String(freeBytes) +
                ",\"bytes_per_measurement\":48" +
                ",\"measure_interval_s\":" + String(getLogIntervalSeconds()) + ",\"files\":[";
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

  String downloadName;
  if (req->hasParam("name")) downloadName = req->getParam("name")->value();
  downloadName.trim();

  if (downloadName.length() == 0) {
    downloadName = formatLocalTime("%Y-%m-%d_%H-%M-%S");
    if (downloadName.length() == 0) downloadName = "messung";
  }

  String safeName;
  safeName.reserve(downloadName.length());
  for (size_t i = 0; i < downloadName.length(); i++) {
    char c = downloadName[i];
    bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                   (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' || c == ' ';
    safeName += allowed ? c : '_';
  }
  safeName.trim();
  if (safeName.length() == 0) safeName = "messung";
  if (!safeName.endsWith(".csv") && !safeName.endsWith(".CSV")) safeName += ".csv";

  File downloadFileHandle = LittleFS.open(p, "r");
  if (!downloadFileHandle) {
    req->send(500, "text/plain", "Datei konnte nicht geoeffnet werden");
    return;
  }

  const size_t contentLength = downloadFileHandle.size();
  struct DownloadState {
    File file;
  };
  std::shared_ptr<DownloadState> downloadState = std::make_shared<DownloadState>();
  downloadState->file = downloadFileHandle;

  AsyncWebServerResponse* response = req->beginResponse("text/csv", contentLength,
    [downloadState](uint8_t* buffer, size_t bufferLength, size_t) -> size_t {
      if (!downloadState->file || !downloadState->file.available()) {
        if (downloadState->file) downloadState->file.close();
        return 0;
      }
      const size_t available = downloadState->file.available();
      const size_t readLength = available < bufferLength ? available : bufferLength;
      return downloadState->file.read(buffer, readLength);
    });
  if (!response) {
    downloadState->file.close();
    req->send(500, "text/plain", "Download konnte nicht vorbereitet werden");
    return;
  }
  response->addHeader("Content-Disposition", "attachment; filename=\"" + safeName + "\"");
  req->send(response);
}

static void handleDelete(AsyncWebServerRequest* req) {
  String p = req->hasParam("f") ? req->getParam("f")->value() : "";
  if (!isSafeLogPath(p)) {
    req->redirect("/?delete=invalid");
    return;
  }

  if (!LittleFS.exists(p)) {
    req->redirect("/?delete=missing");
    return;
  }

  File file = LittleFS.open(p, "r");
  if (!file) {
    req->redirect("/?delete=error");
    return;
  }
  const bool isDirectory = file.isDirectory();
  file.close();
  if (isDirectory) {
    req->redirect("/?delete=invalid");
    return;
  }

  if (LittleFS.remove(p)) {
    req->redirect("/?delete=ok");
  } else {
    req->redirect("/?delete=error");
  }
}

// ---------- Speicher-resistente Startseite ----------

static const char ROOT_HTML[] PROGMEM = R"root(<!doctype html>
<html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP Logger</title><style>
body{font-family:sans-serif;margin:16px;max-width:780px;color:#1f2933}.cards{display:flex;gap:12px;flex-wrap:wrap}
.card{border:1px solid #ccc;border-radius:8px;padding:12px 16px;min-width:150px}.l{color:#666;font-size:.85em}.v{font-size:1.8em;font-weight:bold}
button{padding:8px 14px;border:0;border-radius:6px;margin-right:8px}.start{background:#1f7a3e;color:white}.stop{background:#b42318;color:white}
.start:disabled{background:#64748b;color:white;opacity:1}
.recording-dot{display:none;width:14px;height:14px;border-radius:50%;background:#d00000;box-shadow:0 0 0 3px #ffd6d6;margin-right:8px;vertical-align:middle;animation:recordingPulse 1.2s ease-in-out infinite}
@keyframes recordingPulse{0%,100%{opacity:1}50%{opacity:.35}}
#recordingTitle{display:flex;align-items:center}
#warning{display:none;background:#fee2e2;color:#991b1b;padding:10px;border:1px solid #f87171;border-radius:6px;font-weight:bold}
table{width:100%;border-collapse:collapse}th,td{padding:6px;border-bottom:1px solid #ddd;text-align:left}.muted{color:#666}
.download-name{width:170px;padding:5px}.download-button{padding:5px 8px;cursor:pointer}
</style></head><body>
<h2>ESP8266 Bodenfeuchte-Logger</h2>
<div class="cards">
<div class="card"><div class="l">Feuchte (Live)</div><div class="v"><span id="v0">-</span> %</div></div>
<div class="card"><div class="l">A0 Rohwert (Live)</div><div class="v"><span id="v1">-</span></div></div>
</div>
<p id="warning">Warnung: Der gemessene A0-Rohwert liegt außerhalb des Messbereichs des Sensors (300 bis 700). Aktueller Rohwert: <span id="raw">-</span></p>
<p>Zeit: <span id="time">-</span><br>Netz: <span id="net">-</span></p>
<h3 id="recordingTitle"><span id="recordingDot" class="recording-dot"></span>Messreihe</h3>
<label for="interval">Messintervall: </label><select id="interval"><option value="2">alle 2 Minuten</option><option value="5" selected>alle 5 Minuten</option><option value="10">alle 10 Minuten</option></select>
<p>
<button id="start" class="start">Messung starten</button><button id="stop" class="stop">Messung stoppen</button>
</p>
<p id="status" class="muted">Status wird geladen...</p>
<h3>Freier Speicher</h3><p id="storage" class="muted">Speicher wird geladen...</p>
<h3>Gespeicherte Dateien</h3><div id="files">Lade Dateien...</div>
<script>
function duration(seconds){
 seconds=Math.max(0,Math.floor(seconds));const days=Math.floor(seconds/86400);seconds-=days*86400;
 const hours=Math.floor(seconds/3600);seconds-=hours*3600;const minutes=Math.floor(seconds/60);
 const parts=[];if(days)parts.push(days+(days===1?' Tag':' Tage'));if(hours||days)parts.push(hours+(hours===1?' Stunde':' Stunden'));parts.push(minutes+(minutes===1?' Minute':' Minuten'));return parts.join(' ');
}
async function update(){
 try{
  const d=await (await fetch('/api/values',{cache:'no-store'})).json();
  document.getElementById('time').textContent=d.time||'nicht synchronisiert';
  document.getElementById('net').textContent=d.net||'-';
  document.getElementById('v0').textContent=d.out_of_range||d.values[0].value===null?'':Number(d.values[0].value).toLocaleString('de-DE',{minimumFractionDigits:1,maximumFractionDigits:1});
  document.getElementById('v1').textContent=d.raw===null?'':Number(d.raw).toLocaleString('de-DE',{minimumFractionDigits:1,maximumFractionDigits:1});
  document.getElementById('warning').style.display=d.out_of_range?'block':'none';
  document.getElementById('raw').textContent=d.raw===null?'':Number(d.raw).toLocaleString('de-DE',{minimumFractionDigits:1,maximumFractionDigits:1});
  document.getElementById('start').disabled=!!d.recording;
  document.getElementById('start').textContent=d.recording?'Messung läuft':'Messung starten';
  document.getElementById('recordingDot').style.display=d.recording?'inline-block':'none';
  document.getElementById('stop').disabled=!d.recording;
  document.getElementById('status').textContent=d.recording?'Messung läuft | Werte: '+d.samples+' | nächster Wert in '+d.next_in_s+' s':'Messung gestoppt';
 }catch(e){document.getElementById('status').textContent='Keine Verbindung zur API';}
}
async function command(path){
 try{await fetch(path,{method:'POST'});}catch(e){}
 update();files();
}
document.getElementById('start').onclick=()=>command('/api/start?interval='+encodeURIComponent(document.getElementById('interval').value));
document.getElementById('stop').onclick=()=>command('/api/stop');
async function files(){
 try{
  const d=await (await fetch('/api/files',{cache:'no-store'})).json();
  const seconds=d.free_bytes/d.bytes_per_measurement*d.measure_interval_s;
  document.getElementById('storage').textContent=(d.free_bytes/1024).toLocaleString('de-DE',{maximumFractionDigits:0})+' kB frei | ca. '+duration(seconds)+' Messzeit';
  if(!d.files.length){document.getElementById('files').innerHTML='<p class="muted">Keine Dateien.</p>';return;}
  const downloadNames={};
  document.querySelectorAll('.download-name').forEach(input=>{downloadNames[input.id]=input.value;});
  let h='<table><tr><th>Datei</th><th>Downloadname</th><th>Aktionen</th></tr>';
  d.files.forEach((f,i)=>{let p=encodeURIComponent(f.path);let nameId='downloadName'+i;h+='<tr><td>'+f.name+'</td><td><input id="'+nameId+'" class="download-name" maxlength="80" placeholder="Leer = Datum/Uhrzeit"></td><td><button class="download-button" data-download data-path="'+p+'" data-name-id="'+nameId+'">Download</button> | <a href="/delete?f='+p+'" onclick="return confirm(\'Datei löschen?\')">Löschen</a></td></tr>';});
  document.getElementById('files').innerHTML=h+'</table>';
  Object.keys(downloadNames).forEach(id=>{const input=document.getElementById(id);if(input)input.value=downloadNames[id];});
  document.querySelectorAll('[data-download]').forEach(button=>{
   button.addEventListener('click',()=>{
    const name=document.getElementById(button.dataset.nameId).value.trim();
    let url='/download?f='+button.dataset.path;
    if(name) url+='&name='+encodeURIComponent(name);
    const link=document.createElement('a');
    link.href=url;
    link.style.display='none';
    document.body.appendChild(link);
    link.click();
    link.remove();
   });
  });
 }catch(e){}
}
update();files();setInterval(update,1000);setInterval(files,5000);
</script></body></html>)root";

static void handleRoot(AsyncWebServerRequest* req) {
  req->send_P(200, "text/html; charset=utf-8", ROOT_HTML);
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
