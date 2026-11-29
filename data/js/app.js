"use strict";
(() => {
  const $ = id => document.getElementById(id);
  const chartSamples = [];
  const MAX_POINTS = 60;
  // Static labels are stored in Ukrainian in the HTML. English translations
  // are paired by their data-i18n keys. No network requests are needed.
  const staticEnglish=["Overview","Charts","Settings","System","Connecting…","Local ESP32 web interface","Disconnected","Boiler temperature","Target","No temperature sensor data","Pressure","bar","Current reading","Time","Shot timer","Heating","Live data","Real-time temperature and pressure","Up to 60 recent readings · hover or tap the chart for details. Time starts when the browser begins recording.","Live readings · last 60 samples","Freeze","Clear","Freeze saves a snapshot of the chart in browser memory while live data continues.","Shot archive","Up to 60 shots of at least 15 seconds stored by ESP32 in LittleFS","Refresh","Return to LIVE","Download CSV","Loading recordings…","Replacing the entire LittleFS partition may erase the archive. Update individual web files via USB.","Pressure profile","Three brewing stages — duration and target pressure","Pre-infusion","Gently saturate the coffee puck","Ramp & hold","Reach main brewing pressure","Pressure decline","Finish extraction","Temperature","Brew and steam temperature targets","Boiler PID","Heating control coefficients","Pump PID","Pressure control coefficients","Save settings","Applied outside a shot, saved on ESP32 and sent to Nextion.","Waiting for ESP32 settings…","Reload values","Save settings","File system","Loading LittleFS status…","Total","Used","Free","Shot archive","Write errors*","* Archive write errors since the last ESP32 restart.","Restarting ESP32 will close the current WebSocket connection.","Restart ESP32","Gagguino • Standalone LittleFS interface • Data via WebSocket","Current heating power","Shot list"];
  const dynamicText={"uk":{"connected":"Підключено","disconnected":"Немає з'єднання","online":"ESP32 у мережі","connecting":"Очікуємо з'єднання","live":"Поточні показники · останні 60 вимірювань","frozen":"Зафіксований графік · дані продовжують надходити","archived":"Архівний пролив #","unfreeze":"Повернутися до LIVE","freeze":"Зафіксувати","bar":"бар","sec":"с","time":"Час","temp":"Температура","pressure":"Тиск","waitReadings":"Очікування показників…","archiveFormat":"Непідтримуваний формат архіву","archiveCorrupt":"Пошкоджений архів","dateUnknown":"Дата невідома","loadingArchive":"Завантажуємо історію з ESP32…","invalidServer":"Неправильна відповідь сервера","archiveCountPrefix":"В архіві ","archiveCountSuffix":" із 60 приготувань.","shot":"Пролив #","samples":"вимірювань","view":"Переглянути","archiveLoadError":"Не вдалося завантажити архів: ","loadingShot":"Завантажуємо пролив #","shotSamplesSuffix":" вимірювань. Наведіть курсор на графік.","viewError":"Помилка перегляду: ","duration":"Тривалість","endPressure":"Кінцевий тиск","brew":"Приготування","steam":"Пара","settingInvalid":"Некоректне значення ","settingsLoaded":"Параметри завантажено з ESP32.","settingsLoadError":"Не вдалося завантажити налаштування: ","busy":"Дочекайтеся завершення попередньої операції.","checkValue":"Перевірте значення: ","confirmSave":"Зберегти всі параметри приготування та PID на ESP32?","queued":"Команду прийнято. Перевіряємо збереження…","notConfirmed":"ESP32 ще не підтвердила нові параметри","saved":"Усі 14 параметрів збережено та підтверджено ESP32.","saveFailed":"Не вдалося підтвердити збереження: ","invalidStorage":"Некоректні дані від ESP32","usedPercent":"% зайнято","fsAvailable":"LittleFS доступна","fsFailed":"Не вдалося отримати стан LittleFS: ","noConnection":"Немає з'єднання з ESP32.","confirmReboot":"Перезапустити ESP32?","rebootSent":"Команду перезапуску надіслано.","mib":"МіБ","kib":"КіБ","languageChanged":"Мову змінено. Незбережені значення не змінено."},"en":{"connected":"Connected","disconnected":"Disconnected","online":"ESP32 online","connecting":"Waiting for connection","live":"Live readings · last 60 samples","frozen":"Frozen chart · live data continues","archived":"Archived shot #","unfreeze":"Return to LIVE","freeze":"Freeze","bar":"bar","sec":"s","time":"Time","temp":"Temperature","pressure":"Pressure","waitReadings":"Waiting for readings…","archiveFormat":"Unsupported archive format","archiveCorrupt":"Corrupted archive","dateUnknown":"Date unknown","loadingArchive":"Loading history from ESP32…","invalidServer":"Invalid server response","archiveCountPrefix":"Archive contains ","archiveCountSuffix":" of 60 shots.","shot":"Shot #","samples":"samples","view":"View","archiveLoadError":"Could not load archive: ","loadingShot":"Loading shot #","shotSamplesSuffix":" samples. Hover over the chart.","viewError":"Could not view shot: ","duration":"Duration","endPressure":"Final pressure","brew":"Brew","steam":"Steam","settingInvalid":"Invalid value: ","settingsLoaded":"Settings loaded from ESP32.","settingsLoadError":"Could not load settings: ","busy":"Wait for the previous operation to finish.","checkValue":"Check value: ","confirmSave":"Save all brewing and PID settings to ESP32?","queued":"Request accepted. Verifying the saved values…","notConfirmed":"ESP32 has not yet confirmed the new settings","saved":"All 14 settings saved and confirmed by ESP32.","saveFailed":"Could not confirm the save: ","invalidStorage":"Invalid data from ESP32","usedPercent":"% used","fsAvailable":"LittleFS available","fsFailed":"Could not read LittleFS status: ","noConnection":"Not connected to ESP32.","confirmReboot":"Restart ESP32?","rebootSent":"Restart command sent.","mib":"MiB","kib":"KiB","languageChanged":"Language changed. Unsaved values are preserved."}};
  const staticUkrainian={};
  const staticNodes=[...document.querySelectorAll("[data-i18n]")];
  for(const node of staticNodes){
    staticUkrainian[node.dataset.i18n]=node.textContent;
  }
  let language="uk";
  try{
    if(localStorage.getItem("gagguino-language")==="en")language="en";
  }catch(_){}
  const t=key=>dynamicText[language][key];
  function applyLanguage(next){
    language=next==="en"?"en":"uk";
    document.documentElement.lang=language;
    for(const node of staticNodes){
      if(!node.isConnected)continue;
      const id=node.dataset.i18n;
      const index=Number(id.slice(1));
      node.textContent=language==="en"?staticEnglish[index]:staticUkrainian[id];
    }
    for(const button of document.querySelectorAll("[data-lang]")){
      const selected=button.dataset.lang===language;
      button.classList.toggle("active",selected);
      button.setAttribute("aria-pressed",String(selected));
    }
    try{localStorage.setItem("gagguino-language",language);}catch(_){}
    // Update dynamic content without changing device state or pending edits.
    setStatus(connected);
    updateFreezeButton();
    if(selectedArchive===null){
      $("archiveStatus").textContent=t("archiveCountPrefix")+archiveShots.length+t("archiveCountSuffix");
    }else{
      $("archiveStatus").textContent=t("shot")+selectedArchiveId+": "+
        selectedArchive.length+t("shotSamplesSuffix");
    }
    for(const group of settingGroups){
      for(const [key] of group.items){
        const input=$("setting-"+key);
        if(!input)continue;
        input.parentElement.parentElement.querySelector("label").textContent=fieldLabel(key);
        input.parentElement.querySelector("span").textContent=fieldUnit(key);
      }
    }
    shotDateFormatter=new Intl.DateTimeFormat(language==="uk"?"uk-UA":"en-GB",{
      timeZone:"Europe/Kyiv",year:"numeric",month:"2-digit",day:"2-digit",
      hour:"2-digit",minute:"2-digit",second:"2-digit",hourCycle:"h23"
    });
    drawCharts();
    if(archiveShots.length)renderShotList();
    if(location.hash==="#system")refreshStorage();
    // Language changes must never overwrite unsaved setting edits.
    if(location.hash==="#settings"&&!queuedEdit){
      settingsStatus(t("languageChanged"));
    }
    const aria=language==="uk"?{
      nav:"Розділи",liveChart:"Графік температури й тиску",
      detailChart:"Докладний графік температури й тиску",
      storage:"Стан LittleFS",storageMeter:"Заповнення LittleFS"
    }:{
      nav:"Sections",liveChart:"Temperature and pressure chart",
      detailChart:"Detailed temperature and pressure chart",
      storage:"LittleFS status",storageMeter:"LittleFS usage"
    };
    document.querySelector(".sidebar nav").setAttribute("aria-label",aria.nav);
    $("liveChart").setAttribute("aria-label",aria.liveChart);
    $("detailChart").setAttribute("aria-label",aria.detailChart);
    document.querySelector(".storage-panel").setAttribute("aria-label",aria.storage);
    $("storageMeter").setAttribute("aria-label",aria.storageMeter);
    $("pageTitle").textContent=pageLabels()[currentPage()];
  }
  function currentPage(){
    const hash=(location.hash||"#dashboard").slice(1);
    return ["dashboard","graphs","settings","system"].includes(hash)?hash:"dashboard";
  }
  const pageLabels=()=>language==="uk"?
    {dashboard:"Огляд",graphs:"Графіки",settings:"Налаштування",system:"Система"}:
    {dashboard:"Overview",graphs:"Charts",settings:"Settings",system:"System"};
  function fieldLabel(key){
    if(key.endsWith("Dur"))return t("duration");
    if(key==="declinePress")return t("endPressure");
    if(key.endsWith("Press"))return t("pressure");
    if(key==="targetTemp")return t("brew");
    if(key==="steamTemp")return t("steam");
    return key.slice(-2)==="Kp"?"Kp":key.slice(-2)==="Ki"?"Ki":"Kd";
  }
  function fieldUnit(key){
    return key.endsWith("Dur")?t("sec"):key.endsWith("Press")?t("bar"):key.endsWith("Temp")?"°C":"";
  }
  document.querySelectorAll("[data-lang]").forEach(button=>{
    button.addEventListener("click",()=>applyLanguage(button.dataset.lang));
  });

  let ws, reconnectHandle, connected=false;
  let lastInfo = {temp:null,press:null,power:null,time:0};
  let queuedEdit = false;
  let frozenSamples = null;
  let selectedArchive = null;
  let archiveShots = [];
  let selectedArchiveId = null;
  let archiveBusy = false;
  const hoverPosition = {liveChart:null,detailChart:null};
  const plotBounds = {};
  let realTargetTemp = null;
  function validLiveTemperature(value) {
    // Firmware publishes -50 C when LMT01 data is unavailable.
    return Number.isFinite(value) && value > -40 && value < 150;
  }
  function showReading(value) {
    const tempOk=validLiveTemperature(value.temp);
    $("temperature").textContent=tempOk?fmt(value.temp):"—";
    $("tempSensorStatus").hidden=tempOk;
    $("temperature").closest(".metric").classList.toggle("sensor-unavailable",!tempOk);
    $("pressure").textContent=fmt(value.press);
    $("currentTime").textContent=clock(value.time);
    $("heatPower").textContent=value.power===null?"—":String(Math.round(value.power));
    $("heatBar").style.width=Math.max(0,Math.min(100,value.power||0))+"%";
  }
  function setStatus(value) {
    connected=value;
    $("connectionBadge").textContent=value?t("connected"):connectionPending?t("connecting"):t("disconnected");
    $("connectionBadge").classList.toggle("ok",value);
    $("connectionLabel").textContent=value?t("online"):connectionPending?t("connecting"):t("disconnected");
    $("connectionDot").classList.toggle("ok",value);
  }
  function number(v) { const n=Number(v);return Number.isFinite(n)?n:null; }
  function fmt(v,d=1){return v===null?"—":v.toFixed(d);}
  function clock(value){let sec=Math.max(0,Math.floor(Number(value)||0));return String(Math.floor(sec/60)).padStart(2,"0")+":"+String(sec%60).padStart(2,"0");}
  function publish() {
    showReading(lastInfo);
  }
  function syncSettings(message) {
    if(message.targetTemp!==undefined) {
      const temp=number(message.targetTemp);
      if(temp!==null) {
        realTargetTemp=temp;
        $("targetTemperature").textContent=String(temp);
      }
    }
  }
  function onMessage(event) {
    let msg;try{msg=JSON.parse(event.data);}catch{return;}
    if(msg.name==="initInfo"){
      lastInfo.temp=number(msg.currentTemp);lastInfo.press=number(msg.currentPress);
      syncSettings(msg);publish();
    } else if(msg.name==="updateInfo"){
      lastInfo.temp=number(msg.currentTemp);lastInfo.press=number(msg.currentPress);
      lastInfo.power=number(msg.currentPower);lastInfo.time=number(msg.currentTime)||0;
      chartSamples.push({t:Date.now()/1000,temp:validLiveTemperature(lastInfo.temp)?lastInfo.temp:null,press:lastInfo.press});
      if(chartSamples.length>MAX_POINTS)chartSamples.shift();
      publish();drawCharts();
    } else if(["targetTemp","pidKp","pidKi","pidKd"].includes(msg.name)){
      syncSettings({[msg.name]:msg.value});
    }
  }
  // Keep the live feed recoverable after ESP32 reboots, Wi-Fi changes,
  // stalled handshakes and browser tab suspension.
  let connectionTimeout=null;
  let reconnectDelay=1500;
  let connectionPending=false;
  // Firmware publishes updateInfo once per second. TCP/WebSocket can remain
  // apparently OPEN for minutes after sudden ESP32 power loss, so detect
  // silence at the application layer rather than waiting for onclose.
  const DATA_TIMEOUT_MS=6000;
  let lastUpdateAt=0;
  function clearLiveReadings(){
    lastInfo={temp:null,press:null,power:null,time:0};
    publish();
  }
  function disconnectStaleSocket(socket,reason){
    if(ws!==socket)return;
    console.warn("Gagguino: live feed lost:",reason);
    ws=null; // allow reconnect even when TCP still reports OPEN
    clearTimeout(connectionTimeout);
    connectionPending=false;
    lastUpdateAt=0;
    setStatus(false);
    clearLiveReadings();
    try{socket.close();}catch(_){}
    scheduleReconnect();
  }
  function scheduleReconnect(){
    clearTimeout(reconnectHandle);
    reconnectHandle=setTimeout(connect,reconnectDelay);
    reconnectDelay=Math.min(10000,Math.round(reconnectDelay*1.5));
  }
  function connect() {
    clearTimeout(reconnectHandle);
    if(ws && (ws.readyState===WebSocket.OPEN || ws.readyState===WebSocket.CONNECTING))return;
    const url=(location.protocol==="https:"?"wss":"ws")+"://"+location.host+"/ws";
    connectionPending=true;
    lastUpdateAt=0;
    setStatus(false);
    let socket;
    try{socket=new WebSocket(url);}catch(error){
      console.warn("Gagguino: could not start WebSocket",error);
      connectionPending=false;setStatus(false);scheduleReconnect();return;
    }
    ws=socket;
    clearTimeout(connectionTimeout);
    connectionTimeout=setTimeout(()=>{
      if(ws===socket && socket.readyState===WebSocket.CONNECTING){
        disconnectStaleSocket(socket,"WebSocket handshake timed out");
      }
    },8000);
    socket.onopen=()=>{
      if(ws!==socket)return;
      clearTimeout(connectionTimeout);
      // A successful handshake is not proof the live sensor feed is running.
      // Keep "connecting" until the first actual updateInfo arrives.
      lastUpdateAt=Date.now();
      reconnectDelay=1500;
      socket.send("initInfo");
    };
    socket.onmessage=event=>{
      if(ws!==socket)return;
      let msg;
      try{msg=JSON.parse(event.data);}catch{return;}
      if(msg.name==="updateInfo"){
        lastUpdateAt=Date.now();
        connectionPending=false;
        if(!connected)setStatus(true);
      }
      onMessage(event);
    };
    socket.onerror=()=>{console.warn("Gagguino: WebSocket error at",url);};
    socket.onclose=event=>{
      if(ws!==socket)return;
      clearTimeout(connectionTimeout);
      ws=null;
      lastUpdateAt=0;
      connectionPending=false;setStatus(false);
      clearLiveReadings();
      console.warn("Gagguino: WebSocket closed",event.code,event.reason||"");
      scheduleReconnect();
    };
  }
  window.addEventListener("online",()=>{
    if(!ws || ws.readyState>=WebSocket.CLOSING)connect();
  });
  document.addEventListener("visibilitychange",()=>{
    if(document.hidden)return;
    if(ws && ws.readyState===WebSocket.OPEN &&
       lastUpdateAt && Date.now()-lastUpdateAt>DATA_TIMEOUT_MS){
      disconnectStaleSocket(ws,"stale after tab resume");
    } else if(!ws || ws.readyState>=WebSocket.CLOSING)connect();
  });
  // Watchdog runs while connected or during the wait for first telemetry.
  // A reconnect is scheduled even if the OS has not noticed TCP failure.
  setInterval(()=>{
    if(!ws)return;
    if(ws.readyState===WebSocket.OPEN && lastUpdateAt &&
       Date.now()-lastUpdateAt>DATA_TIMEOUT_MS){
      disconnectStaleSocket(ws,"no updateInfo for 6 seconds");
    }
  },1000);
  function visibleSamples(id) {
    if(id==="detailChart" && selectedArchive!==null)return selectedArchive;
    return id==="detailChart" && frozenSamples!==null?frozenSamples:chartSamples;
  }
  function updateFreezeButton() {
    const frozen=frozenSamples!==null;
    $("freezeChart").textContent=frozen?t("unfreeze"):t("freeze");
    $("freezeChart").disabled=selectedArchive!==null;
    $("freezeChart").classList.toggle("freeze-active",frozen);
    $("chartModeLabel").textContent=selectedArchive!==null
      ?t("archived")+selectedArchiveId
      :frozen?t("frozen")
        :t("live");
  }
  // LIVE uses stable axes, archived shots use a padded, data-driven scale.
  // All values come from the existing packed shot data, never interpolated.
  function chartScale(samples, archived) {
    if(!archived)return {tempMin:0,tempMax:150,pressMin:0,pressMax:12};
    const temps=samples.map(s=>s.temp).filter(v=>Number.isFinite(v)&&v>-40&&v<150);
    const pressures=samples.map(s=>s.press).filter(v=>Number.isFinite(v)&&v>=0);
    let tempMin=0,tempMax=150,pressMax=12;
    if(temps.length) {
      const low=Math.min(...temps),high=Math.max(...temps);
      const pad=Math.max(1.5,(high-low)*0.17);
      tempMin=Math.floor((low-pad)*2)/2;
      tempMax=Math.ceil((high+pad)*2)/2;
      if(tempMax<=tempMin)tempMax=tempMin+3;
    }
    if(pressures.length) {
      const high=Math.max(...pressures);
      pressMax=Math.max(3,Math.ceil((high+Math.max(.5,high*.09))*2)/2);
    }
    return {tempMin,tempMax,pressMin:0,pressMax};
  }
  function draw(canvas) {
    const ctx=canvas.getContext("2d");if(!ctx)return;
    const w=canvas.clientWidth,h=canvas.clientHeight;
    if(w<110||h<110)return;
    const dpr=Math.min(window.devicePixelRatio||1,3);
    canvas.width=Math.round(w*dpr);canvas.height=Math.round(h*dpr);
    ctx.setTransform(dpr,0,0,dpr,0,0);ctx.clearRect(0,0,w,h);
    const left=50,right=w-49,top=39,bottom=h-35;
    const samples=visibleSamples(canvas.id);
    const first=samples.length?samples[0].t:0;
    const end=samples.length?samples[samples.length-1].t:first+60;
    const span=Math.max(1,end-first);
    const archived=canvas.id==="detailChart" && selectedArchive!==null;
    const scale=chartScale(samples,archived);
    plotBounds[canvas.id]={left,right,top,bottom,first,span};
    const xAt=s=>left+(right-left)*(s.t-first)/span;
    const yAt=(v,min,max)=>bottom-(Math.max(min,Math.min(max,v))-min)/(max-min)*(bottom-top);
    const tempY=v=>yAt(v,scale.tempMin,scale.tempMax);
    const pressureY=v=>yAt(v,scale.pressMin,scale.pressMax);
    const ink="#a5b4c5",orange="#f0b17c",blue="#78c7fb";

    ctx.font="11px system-ui";ctx.textBaseline="alphabetic";
    ctx.textAlign="right";ctx.fillStyle=orange;ctx.fillText("°C",left-8,16);
    ctx.textAlign="left";ctx.fillStyle=blue;ctx.fillText(t("bar"),right+8,16);
    for(let i=0;i<=4;i++){
      const y=top+(bottom-top)*i/4;
      ctx.strokeStyle="#344254";ctx.lineWidth=1;ctx.beginPath();
      ctx.moveTo(left,y);ctx.lineTo(right,y);ctx.stroke();
      const tv=scale.tempMax-(scale.tempMax-scale.tempMin)*i/4;
      const pv=scale.pressMax-(scale.pressMax-scale.pressMin)*i/4;
      ctx.fillStyle=ink;ctx.textAlign="right";
      ctx.fillText(tv.toFixed(archived?1:(i%2?1:0)),left-8,y+4);
      ctx.textAlign="left";
      ctx.fillText(pv.toFixed(archived?1:0),right+8,y+4);
    }
    ctx.textAlign="center";ctx.fillStyle=ink;
    for(let i=0;i<=4;i++){
      const x=left+(right-left)*i/4;
      ctx.fillText((span*i/4).toFixed(span<10?1:0)+t("sec"),x,h-11);
    }
    const tooltip=$(canvas.id==="liveChart"?"liveTooltip":"detailTooltip");
    if(samples.length<2){
      ctx.fillStyle=ink;
      ctx.fillText(t("waitReadings"),(left+right)/2,(top+bottom)/2);
      tooltip.hidden=true;return;
    }

    // Drawing is clipped to the plot so a reading outside the axis range
    // cannot overlap the labels, legend or title.
    ctx.save();
    ctx.beginPath();ctx.rect(left,top,right-left,bottom-top);ctx.clip();

    // One fill per uninterrupted pressure segment; missing values stay gaps.
    let segment=[];
    function fillPressureSegment(){
      if(segment.length<2){segment=[];return;}
      const gradient=ctx.createLinearGradient(0,top,0,bottom);
      gradient.addColorStop(0,"rgba(120,199,251,.23)");
      gradient.addColorStop(1,"rgba(120,199,251,.015)");
      ctx.beginPath();ctx.moveTo(xAt(segment[0]),bottom);
      for(const pt of segment)ctx.lineTo(xAt(pt),pressureY(pt.press));
      ctx.lineTo(xAt(segment[segment.length-1]),bottom);ctx.closePath();
      ctx.fillStyle=gradient;ctx.fill();segment=[];
    }
    for(const point of samples){
      if(Number.isFinite(point.press)&&point.press>=0)segment.push(point);
      else fillPressureSegment();
    }
    fillPressureSegment();

    for(const [key,color,yFn] of [["temp",orange,tempY],["press",blue,pressureY]]){
      ctx.strokeStyle=color;ctx.lineWidth=2.6;
      ctx.lineJoin="round";ctx.lineCap="round";ctx.beginPath();
      let started=false;
      for(const point of samples){
        const v=point[key];
        if(!Number.isFinite(v)){started=false;continue;}
        const x=xAt(point),y=yFn(v);
        if(!started){ctx.moveTo(x,y);started=true;}else ctx.lineTo(x,y);
      }
      ctx.stroke();
    }
    const pos=hoverPosition[canvas.id];
    if(pos===null||pos<left||pos>right){tooltip.hidden=true;ctx.restore();return;}
    const target=first+(pos-left)/(right-left)*span;
    let sample=samples[0];
    for(const candidate of samples){
      if(Math.abs(candidate.t-target)<Math.abs(sample.t-target))sample=candidate;
    }
    const x=xAt(sample);
    ctx.save();ctx.strokeStyle="#b4c5d5";ctx.setLineDash([4,5]);ctx.lineWidth=1;
    ctx.beginPath();ctx.moveTo(x,top);ctx.lineTo(x,bottom);ctx.stroke();ctx.restore();
    for(const [key,color,yFn] of [["temp",orange,tempY],["press",blue,pressureY]]){
      if(!Number.isFinite(sample[key]))continue;
      const y=yFn(sample[key]);
      ctx.beginPath();ctx.arc(x,y,5,0,Math.PI*2);
      ctx.fillStyle="#172230";ctx.fill();ctx.strokeStyle=color;ctx.lineWidth=2.5;ctx.stroke();
    }
    ctx.restore();
    tooltip.replaceChildren();
    for(const [label,value,color] of [
      [t("time"),(sample.t-first).toFixed(1)+" "+t("sec"),"#f1f4f7"],
      [t("temp"),Number.isFinite(sample.temp)?sample.temp.toFixed(1)+" °C":"—",orange],
      [t("pressure"),Number.isFinite(sample.press)?sample.press.toFixed(2)+" "+t("bar"):"—",blue]
    ]){
      const row=document.createElement("div");row.className="chart-tip-row";
      const name=document.createElement("span");name.textContent=label;
      const reading=document.createElement("strong");reading.textContent=value;reading.style.color=color;
      row.append(name,reading);tooltip.append(row);
    }
    tooltip.hidden=false;
    // Keep the popup away from the axis, even near the far-right samples.
    const tw=tooltip.offsetWidth,th=tooltip.offsetHeight;
    const preferred=x+13+tw<=w-4?x+13:x-tw-13;
    tooltip.style.left=Math.max(2,Math.min(w-tw-2,preferred))+"px";
    tooltip.style.top=Math.max(2,Math.min(h-th-2,top+15))+"px";
  }
  function drawCharts(){
    for(const id of ["liveChart","detailChart"]){
      const canvas=$(id);if(canvas&&canvas.clientWidth>0)draw(canvas);
    }
  }
  function initChartPointers(){
    for(const id of ["liveChart","detailChart"]){
      const canvas=$(id);
      canvas.addEventListener("pointermove",event=>{
        hoverPosition[id]=event.clientX-canvas.getBoundingClientRect().left;
        draw(canvas);
      });
      canvas.addEventListener("pointerleave",()=>{
        hoverPosition[id]=null;$(id==="liveChart"?"liveTooltip":"detailTooltip").hidden=true;draw(canvas);
      });
      canvas.addEventListener("pointerdown",event=>{
        hoverPosition[id]=event.clientX-canvas.getBoundingClientRect().left;draw(canvas);
      });
    }
  }
  function updateArchiveButtons() {
    $("returnLive").hidden=selectedArchive===null;
    $("downloadShot").hidden=selectedArchive===null;
    updateFreezeButton();
  }
  function parseArchive(buffer) {
    const data=new DataView(buffer);
    if(data.byteLength<16 || data.getUint32(0,true)!==0x31485347 ||
       data.getUint16(4,true)!==1)throw Error(t("archiveFormat"));
    const count=data.getUint16(6,true);
    if(count>600 || data.byteLength!==16+count*8)throw Error(t("archiveCorrupt"));
    const readings=[];
    for(let i=0;i<count;i++){
      const offset=16+i*8;
      readings.push({t:data.getUint16(offset,true)*0.2,
        temp:data.getInt16(offset+2,true)/10,
        press:data.getUint16(offset+4,true)/100,
        heat:data.getUint8(offset+6),pump:data.getUint8(offset+7)});
    }
    return readings;
  }
  // UTC timestamps are rendered in Kyiv time, including DST transitions.
  let shotDateFormatter=new Intl.DateTimeFormat("uk-UA",{
    timeZone:"Europe/Kyiv",year:"numeric",month:"2-digit",day:"2-digit",
    hour:"2-digit",minute:"2-digit",second:"2-digit",hourCycle:"h23"
  });
  function shotStartedAt(shot) {
    const seconds=Number(shot.startedUnix);
    return Number.isSafeInteger(seconds) && seconds>=1577836800
      ? shotDateFormatter.format(new Date(seconds*1000))
      : t("dateUnknown");
  }
  function renderShotList(){
    const container=$("shotList");
    const previousScroll=container.scrollTop;
    container.replaceChildren();
    for(const shot of archiveShots){
      if(!Number.isSafeInteger(shot.id)||shot.id<=0)continue;
      const row=document.createElement("div");row.className="shot-row";
      if(shot.id===selectedArchiveId)row.classList.add("selected");
      const description=document.createElement("div");
      const label=document.createElement("strong");
      label.textContent=t("shot")+shot.id;
      const details=document.createElement("small");
      details.textContent=shotStartedAt(shot)+" · "+(shot.durationMs/1000).toFixed(1)+" "+t("sec")+" · "+shot.samples+" "+t("samples");
      description.append(label,details);
      const button=document.createElement("button");
      button.type="button";button.className="btn secondary";button.textContent=t("view");
      button.addEventListener("click",()=>viewArchive(shot.id));
      row.append(description,button);container.appendChild(row);
    }
    container.scrollTop=previousScroll;
  }
  async function refreshArchive() {
    $("archiveStatus").textContent=t("loadingArchive");
    try {
      const result=await fetch("/api/shots",{cache:"no-store"});
      if(!result.ok)throw Error("HTTP "+result.status);
      const list=await result.json();
      if(!Array.isArray(list))throw Error(t("invalidServer"));
      archiveShots=list.sort((a,b)=>b.id-a.id);
      $("archiveStatus").textContent=t("archiveCountPrefix")+archiveShots.length+t("archiveCountSuffix");
      renderShotList();
    } catch(err){
      $("archiveStatus").textContent=t("archiveLoadError")+err.message;
    }
  }
  async function viewArchive(id) {
    if(archiveBusy)return;
    archiveBusy=true;
    $("archiveStatus").textContent=t("loadingShot")+id+"…";
    try {
      const response=await fetch("/api/shot?id="+encodeURIComponent(id),{cache:"no-store"});
      if(!response.ok)throw Error("HTTP "+response.status);
      const readings=parseArchive(await response.arrayBuffer());
      selectedArchive=readings;selectedArchiveId=id;
      hoverPosition.detailChart=null;
      updateArchiveButtons();drawCharts();
      $("archiveStatus").textContent=t("shot")+id+": "+readings.length+t("shotSamplesSuffix");
      await refreshArchive();
    }catch(err){$("archiveStatus").textContent=t("viewError")+err.message;}
    finally{archiveBusy=false;}
  }
  function downloadArchiveCsv() {
    if(selectedArchive===null)return;
    const lines=["time_s,temperature_c,pressure_bar,heater_percent,pump_percent"];
    for(const s of selectedArchive){
      lines.push([s.t.toFixed(1),s.temp.toFixed(1),s.press.toFixed(2),s.heat,s.pump].join(","));
    }
    const url=URL.createObjectURL(new Blob([lines.join("\n")+"\n"],{type:"text/csv;charset=utf-8"}));
    const anchor=document.createElement("a");
    anchor.href=url;anchor.download="gagguino-shot-"+selectedArchiveId+".csv";
    document.body.appendChild(anchor);anchor.click();anchor.remove();
    setTimeout(()=>URL.revokeObjectURL(url),1000);
  }
  function navigate(){
    const page=(location.hash||"#dashboard").slice(1);
    const active=pageLabels()[page]?page:"dashboard";
    for(const key of Object.keys(pageLabels())) $("page-"+key).hidden=key!==active;
    document.querySelectorAll(".nav-link").forEach(a=>{a.classList.toggle("active",a.dataset.page===active);});
    $("pageTitle").textContent=pageLabels()[active];drawCharts();
    if(active==="graphs")refreshArchive();
    if(active==="settings")reloadAllSettings();
    if(active==="system")refreshStorage();
  }
  function message(text,error=false){
    const el=$("systemActionStatus");
    el.textContent=text;el.style.color=error?"#ef8189":"#a0adbf";
  }
  const settingGroups = [
    {holder:"preinfSettingsFields",items:[
      ["preinfDur","Duration","s",0,600,1],
      ["preinfPress","Pressure","bar",0,12,0.1]]},
    {holder:"holdSettingsFields",items:[
      ["holdDur","Duration","s",0,600,1],
      ["holdPress","Pressure","bar",0,12,0.1]]},
    {holder:"declineSettingsFields",items:[
      ["declineDur","Duration","s",0,60,1],
      ["declinePress","Final pressure","bar",0,12,0.1]]},
    {holder:"temperatureSettingsFields",items:[
      ["targetTemp","Brew","°C",20,105,1],
      ["steamTemp","Steam","°C",100,144,1]]},
    {holder:"boilerSettingsFields",items:[
      ["pidKp","Kp","",0,100,0.1],["pidKi","Ki","",0,100,0.1],
      ["pidKd","Kd","",0,100,0.1]]},
    {holder:"pumpSettingsFields",items:[
      ["pumpKp","Kp","",0,100,0.1],["pumpKi","Ki","",0,100,0.1],
      ["pumpKd","Kd","",0,100,0.1]]}
  ];
  const settingSpecs=settingGroups.flatMap(g=>g.items);
  let settingsRevision=null;
  function buildSettingsFields() {
    for(const group of settingGroups) {
      const holder=$(group.holder);
      for(const [key,label,unit,min,max,step] of group.items) {
        const field=document.createElement("div");
        field.className="web-setting-row";
        const caption=document.createElement("label");
        caption.htmlFor="setting-"+key;
        caption.textContent=fieldLabel(key);
        const controls=document.createElement("div");
        controls.className="web-setting-controls";
        const input=document.createElement("input");
        input.id="setting-"+key; input.name=key; input.type="number";
        input.min=String(min);input.max=String(max);input.step=String(step);
        input.required=true;input.disabled=true;
        const suffix=document.createElement("span");
        suffix.textContent=fieldUnit(key);
        controls.append(input,suffix);field.append(caption,controls);
        holder.append(field);
      }
    }
  }
  function settingsStatus(text,error=false) {
    const el=$("allSettingsStatus");el.textContent=text;
    el.style.color=error?"#ef8189":"#a0adbf";
  }
  async function readAllSettings(overwrite=true) {
    const response=await fetch("/api/settings",{cache:"no-store"});
    if(!response.ok)throw Error("HTTP "+response.status);
    const data=await response.json();
    for(const [key,,,min,max,step] of settingSpecs){
      const value=Number(data[key]);
      if(!Number.isFinite(value))throw Error(t("settingInvalid")+key);
      const input=$("setting-"+key);
      if(overwrite)input.value=String(value);
      input.disabled=false;
    }
    settingsRevision=data.revision;
    syncSettings(data);
    return data;
  }
  async function reloadAllSettings() {
    if(queuedEdit)return;
    try {
      await readAllSettings(true);
      settingsStatus(t("settingsLoaded"));
    }catch(error){settingsStatus(t("settingsLoadError")+error.message,true);}
  }
  $("reloadAllSettings").addEventListener("click",reloadAllSettings);
  $("allSettingsForm").addEventListener("submit",async event=>{
    event.preventDefault();
    if(queuedEdit){settingsStatus(t("busy"),true);return;}
    const payload=new URLSearchParams();
    for(const [key,,,min,max,step] of settingSpecs){
      const input=$("setting-"+key);
      const n=Number(input.value);
      if(input.value.trim()===""||!Number.isFinite(n)||n<min||n>max||
         Math.abs(Math.round(n/step)*step-n)>0.000001){
        settingsStatus(t("checkValue")+key,true);input.focus();return;
      }
      payload.set(key,input.value);
    }
    if(!confirm(t("confirmSave")))return;
    queuedEdit=true;$("saveAllSettings").disabled=true;
    try {
      const response=await fetch("/api/settings",{
        method:"POST",headers:{"Content-Type":"application/x-www-form-urlencoded"},
        body:payload.toString(),cache:"no-store"
      });
      if(!response.ok)throw Error("HTTP "+response.status+" "+await response.text());
      settingsStatus(t("queued"));
      let confirmed=false;
      for(let attempt=0;attempt<12;attempt++){
        await new Promise(resolve=>setTimeout(resolve,250));
        const actual=await readAllSettings(false);
        if([...payload].every(([key,v])=>Math.abs(Number(actual[key])-Number(v))<0.00001)){
          confirmed=true;break;
        }
      }
      if(!confirmed)throw Error(t("notConfirmed"));
      await readAllSettings(true);
      settingsStatus(t("saved"));
    }catch(error){settingsStatus(t("saveFailed")+error.message,true);}
    finally{queuedEdit=false;$("saveAllSettings").disabled=false;}
  });
  function formatStorageBytes(value) {
    if(!Number.isFinite(value)||value<0)return "—";
    return value>=1048576?(value/1048576).toFixed(2)+" "+t("mib"):
      (value/1024).toFixed(1)+" "+t("kib");
  }
  async function refreshStorage() {
    const status=$("storageStatus");
    const button=$("refreshStorage");
    button.disabled=true;
    try {
      const response=await fetch("/api/system/storage",{cache:"no-store"});
      if(!response.ok)throw new Error("HTTP "+response.status);
      const data=await response.json();
      const values=["totalBytes","usedBytes","freeBytes","shots","maxShots","writeErrors"];
      if(values.some(key=>!Number.isSafeInteger(data[key])||data[key]<0)||
         data.totalBytes<=0||data.usedBytes>data.totalBytes||
         data.freeBytes!==data.totalBytes-data.usedBytes)
        throw new Error(t("invalidStorage"));
      $("storageTotal").textContent=formatStorageBytes(data.totalBytes);
      $("storageUsed").textContent=formatStorageBytes(data.usedBytes);
      $("storageFree").textContent=formatStorageBytes(data.freeBytes);
      $("storageShots").textContent=data.shots+" / "+data.maxShots;
      $("storageErrors").textContent=String(data.writeErrors);
      const percent=100*data.usedBytes/data.totalBytes;
      $("storageFill").style.width=percent.toFixed(1)+"%";
      $("storageMeter").setAttribute("aria-valuenow",String(Math.round(percent)));
      $("storagePercent").textContent=percent.toFixed(1)+t("usedPercent");
      $("storageDetails").hidden=false;
      status.textContent=t("fsAvailable");
    }catch(error) {
      $("storageDetails").hidden=true;
      status.textContent=t("fsFailed")+error.message;
    }finally{button.disabled=false;}
  }
  // RAM-only thermal diagnostic trace, separate from the LittleFS shot archive.
  async function refreshThermalTrace() {
    const status=$("thermalTraceStatus");
    const button=$("downloadThermalTrace");
    try {
      const response=await fetch("/api/thermal-trace/status",{cache:"no-store"});
      if(!response.ok)throw Error("HTTP "+response.status);
      const state=await response.json();
      if(!Number.isInteger(state.samples)||state.samples<0||
         !["idle","flow","post","ready"].includes(state.state))throw Error("Invalid status");
      const labels=language==="uk"
        ?{idle:"Очікування наступного проливу",flow:"Запис проливу",post:"Запис 60 секунд після проливу",ready:"Запис готовий"}
        :{idle:"Waiting for next shot",flow:"Recording shot",post:"Recording 60 seconds after shot",ready:"Trace ready"};
      status.textContent=labels[state.state]+" · "+state.samples+" "+(language==="uk"?"вимірювань":"samples");
      button.disabled=state.state!=="ready";
    }catch(error){
      status.textContent=(language==="uk"?"Немає доступу до журналу: ":"Trace unavailable: ")+error.message;
      button.disabled=true;
    }
  }
  $("refreshThermalTrace").addEventListener("click",refreshThermalTrace);
  $("downloadThermalTrace").addEventListener("click",async()=>{
    const button=$("downloadThermalTrace");
    button.disabled=true;
    try {
      const response=await fetch("/api/thermal-trace.csv",{cache:"no-store"});
      if(!response.ok)throw Error("HTTP "+response.status);
      const blob=await response.blob();
      if(blob.size>150000)throw Error("Trace exceeds limit");
      const url=URL.createObjectURL(blob);
      const a=document.createElement("a");
      a.href=url;a.download="gagguino-thermal-trace.csv";
      document.body.appendChild(a);a.click();a.remove();
      setTimeout(()=>URL.revokeObjectURL(url),5000);
    }catch(error){
      $("thermalTraceStatus").textContent=(language==="uk"?"Не вдалося завантажити: ":"Download failed: ")+error.message;
    }finally{await refreshThermalTrace();}
  });
  $("refreshStorage").addEventListener("click",refreshStorage);
  $("rebootButton").addEventListener("click",()=>{
    if(!connected){message(t("noConnection"),true);return;}
    if(confirm(t("confirmReboot"))){ws.send("reboot");message(t("rebootSent"));}
  });
  $("freezeChart").addEventListener("click",()=>{
    if(selectedArchive!==null)return;
    frozenSamples=frozenSamples===null?chartSamples.map(p=>({...p})):null;
    updateFreezeButton();hoverPosition.detailChart=null;drawCharts();
  });
  $("clearChart").addEventListener("click",()=>{
    chartSamples.length=0;
    frozenSamples=null;hoverPosition.detailChart=null;updateFreezeButton();drawCharts();
  });
  $("refreshShots").addEventListener("click",refreshArchive);
  $("returnLive").addEventListener("click",()=>{
    selectedArchive=null;selectedArchiveId=null;
    hoverPosition.detailChart=null;updateArchiveButtons();drawCharts();
    refreshArchive();
  });
  $("downloadShot").addEventListener("click",downloadArchiveCsv);
  window.addEventListener("hashchange",navigate);
  window.addEventListener("resize",drawCharts);
  buildSettingsFields();initChartPointers();updateArchiveButtons();navigate();publish();connect();applyLanguage(language);
  refreshThermalTrace();
  document.querySelectorAll("[data-lang]").forEach(b=>b.addEventListener("click",()=>setTimeout(()=>{
    const uk=language==="uk";
    $("thermalTraceHeading").textContent=uk?"Теплова діагностика":"Thermal diagnostics";
    $("refreshThermalTrace").textContent=uk?"Оновити":"Refresh";
    $("thermalTraceHint").textContent=uk?"20 с до проливу, до 120 с проливу та 60 с після. Зберігається тільки в RAM до наступного проливу або перезапуску ESP32.":"20s before, up to 120s during, 60s after a shot. Stored in RAM until the next shot or ESP32 restart.";
    $("downloadThermalTrace").textContent=uk?"Завантажити CSV":"Download CSV";
    refreshThermalTrace();
  },0)));
  let mqttLoaded=false,mqttDirty=false,mqttBusy=false,mqttData=null;
  const mqttWords={
    uk:{enabled:"Увімкнути MQTT",host:"Адреса брокера",port:"Порт",user:"Користувач",password:"Пароль",passwordHint:"Порожній — не змінювати",none:"Відсутні",loadFailed:"Не вдалося завантажити налаштування",interval:"Інтервал публікації, с",reload:"Оновити",save:"Зберегти",states:["Вимкнено","Немає Wi-Fi","Очікування даних","Підключення","Підключено","Помилка","Модуль недоступний"],age:"Остання публікація, с",error:"Помилки підключення",saved:"Збережено",failed:"Не вдалося підтвердити збереження",pending:"Збереження…"},
    en:{enabled:"Enable MQTT",host:"Broker address",port:"Port",user:"Username",password:"Password",passwordHint:"Blank keeps current password",none:"None",loadFailed:"Could not load settings",interval:"Publication interval, s",reload:"Reload",save:"Save",states:["Disabled","No Wi-Fi","Waiting for data","Connecting","Connected","Error","Module unavailable"],age:"Last publication, s",error:"Connection errors",saved:"Saved",failed:"Could not confirm save",pending:"Saving…"}
  };
  function mqttLabels(){
    const w=mqttWords[language];
    document.querySelectorAll("[data-mqtt]").forEach(n=>n.textContent=w[n.dataset.mqtt]);
    if(mqttData){
      const d=mqttData;
      const badge=$("mqttStatus");
      badge.textContent=w.states[d.status]||"—";
      badge.classList.toggle("ok",d.status===4);
      badge.classList.toggle("warn",d.status===5||d.status===6);
      $("mqttAge").textContent=d.lastPublishAge===null?"—":String(d.lastPublishAge);
      $("mqttError").textContent=d.error?String(d.error):w.none;
    }
  }
  async function mqttRead(){
    const r=await fetch("/api/system/mqtt",{cache:"no-store"});
    if(!r.ok)throw Error(r.status);
    return r.json();
  }
  async function mqttRefresh(force=false){
    if(mqttBusy)return;
    try{
      const d=await mqttRead();
      mqttData=d;
      if(force||!mqttLoaded||!mqttDirty){
        $("mqttEnabled").checked=d.enabled;
        $("mqttHost").value=d.host;$("mqttPort").value=d.port;
        $("mqttUser").value=d.user;$("mqttInterval").value=d.interval;
        $("mqttPassword").value="";
        mqttLoaded=true;mqttDirty=false;
      }
      $("mqttEnabled").disabled=false;
      $("mqttSave").disabled=!mqttLoaded||d.pending;
      mqttLabels();
    }catch(e){mqttData=null;const badge=$("mqttStatus");badge.textContent=mqttWords[language].loadFailed+" ("+e.message+")";badge.classList.remove("ok");badge.classList.add("warn");$("mqttAge").textContent="—";$("mqttError").textContent="—";$("mqttEnabled").disabled=true;$("mqttSave").disabled=true;}
  }
  $("mqttForm").addEventListener("input",()=>mqttDirty=true);
  $("mqttReload").addEventListener("click",()=>mqttRefresh(true));
  $("mqttForm").addEventListener("submit",async e=>{
    e.preventDefault();if(mqttBusy||!mqttLoaded||!mqttData)return;
    mqttBusy=true;$("mqttSave").disabled=true;$("mqttReload").disabled=true;
    const w=mqttWords[language], old=mqttData.revision;
    $("mqttResult").textContent=w.pending;
    try{
      const data=new URLSearchParams({enabled:$("mqttEnabled").checked?"1":"0",host:$("mqttHost").value.trim(),port:$("mqttPort").value,user:$("mqttUser").value,password:$("mqttPassword").value,interval:$("mqttInterval").value});
      const r=await fetch("/api/system/mqtt",{method:"POST",body:data});
      if(r.status!==202)throw Error(r.status);
      let confirmed=false;
      for(let i=0;i<25;i++){
        await new Promise(resolve=>setTimeout(resolve,500));
        const d=await mqttRead();
        if(!d.pending&&d.revision!==old){confirmed=true;break;}
      }
      if(!confirmed)throw Error("NVS");
      mqttDirty=false;$("mqttPassword").value="";$("mqttResult").textContent=w.saved;
    }catch(e){$("mqttResult").textContent=w.failed+" ("+e.message+")";}
    finally{mqttBusy=false;$("mqttReload").disabled=false;await mqttRefresh();}
  });
  window.addEventListener("hashchange",()=>{if(currentPage()==="system")mqttRefresh();});
  document.querySelectorAll("[data-lang]").forEach(b=>b.addEventListener("click",mqttLabels));
  setInterval(()=>{if(currentPage()==="system")mqttRefresh();},5000);
  mqttLabels();if(currentPage()==="system")mqttRefresh();
  // Wi-Fi settings. Never store credentials in browser storage.
  if($("wifiCard")){
    const words={
      uk:{network:"Поточна мережа",ip:"IP-адреса",hostname:"Локальне ім’я",signal:"Сигнал",ota:"Пароль OTA",ssid:"Назва мережі (SSID)",password:"Пароль мережі",passwordHint:"Для відкритої мережі залиште порожнім.",hint:"Зміна мережі може перервати з'єднання. Для відновлення підключіться до Gagguino-Setup-XXXX з паролем OTA та відкрийте http://192.168.4.1/wifi-setup.",scan:"Сканувати мережі",save:"Підключити та зберегти",online:"Підключено",offline:"Немає Wi-Fi",setup:"Налаштування",unavailable:"Модуль недоступний",scanning:"Сканування…",found:"Знайдено мереж: ",testing:"Запит прийнято. Очікування перевірки підключення…",saved:"Збережено. IP: ",failed:"Не вдалося підключитися або зберегти. Попередні налаштування збережено.",lost:"З'єднання перервано або результат не підтверджено. Перевірте нову мережу або портал 192.168.4.1/wifi-setup.",auth:"Неправильний пароль OTA",busy:"Інша операція триває",invalid:"Некоректні налаштування",error:"Помилка мережі або тайм-аут",confirm:"Змінити мережу Wi-Fi? Поточне з'єднання може бути втрачено."},
      en:{network:"Current network",ip:"IP address",hostname:"Local hostname",signal:"Signal",ota:"OTA password",ssid:"Network name (SSID)",password:"Network password",passwordHint:"Leave blank for an open network.",hint:"Changing networks may interrupt the connection. To recover, join Gagguino-Setup-XXXX using the OTA password and open http://192.168.4.1/wifi-setup.",scan:"Scan networks",save:"Connect and save",online:"Connected",offline:"No Wi-Fi",setup:"Setup",unavailable:"Module unavailable",scanning:"Scanning…",found:"Networks found: ",testing:"Request accepted. Testing connection…",saved:"Saved. IP: ",failed:"Connection or storage failed. Previous settings retained.",lost:"Connection interrupted or result unconfirmed. Check the new network or the 192.168.4.1/wifi-setup portal.",auth:"Incorrect OTA password",busy:"Another operation is active",invalid:"Invalid settings",error:"Network error or timeout",confirm:"Change Wi-Fi network? The current connection may be lost."}
    };
    const w=()=>words[language],pause=ms=>new Promise(r=>setTimeout(r,ms));
    let data=null,active=false,loading=false,statusKey="",statusExtra="";
    function message(key,extra=""){statusKey=key;statusExtra=extra;$("wifiResult").textContent=w()[key]+extra;}
    function labels(){
      document.querySelectorAll("[data-wifi]").forEach(n=>n.textContent=w()[n.dataset.wifi]);
      const badge=$("wifiState");
      badge.textContent=!data?w().unavailable:data.ap?w().setup:data.connected?w().online:w().offline;
      badge.classList.toggle("ok",!!(data&&data.connected));badge.classList.toggle("warn",!data||!data.connected);
      $("wifiCurrent").textContent=data&&data.ssid||"—";$("wifiIp").textContent=data&&data.ip||"—";
      $("wifiSignal").textContent=data&&data.connected?data.rssi+" dBm":"—";
      if($("wifiHostname"))$("wifiHostname").textContent=data&&data.mdns&&data.hostname?data.hostname:"—";
      $("wifiScan").disabled=$("wifiSave").disabled=active||!data||data.busy;
      if(statusKey)message(statusKey,statusExtra);
    }
    async function request(path,options={}){
      const r=await fetch("/api/wifi/"+path,{cache:"no-store",signal:AbortSignal.timeout(5000),...options});
      if(!r.ok)throw Error(r.status===401?"auth":r.status===409?"busy":r.status===400?"invalid":"error");
      return r.json().catch(()=>null);
    }
    async function refresh(){if(active||loading)return;loading=true;try{data=await request("status");}catch(_){data=null;}finally{loading=false;labels();}}
    function auth(){const field=$("wifiOta");if(!field.value){field.reportValidity();return null;}return {Authorization:"Basic "+btoa(String.fromCharCode(...new TextEncoder().encode("ota:"+field.value)))};}
    function error(e){message(w()[e.message]?e.message:"error");}
    $("wifiScan").onclick=async()=>{if(active)return;const headers=auth();if(!headers)return;active=true;labels();try{
      await request("scan",{method:"POST",headers});message("scanning");
      for(let i=0;i<25;i++){await pause(1000);const d=await request("scan",{headers});if(d.state===2){const list=$("wifiNetworks");list.replaceChildren();for(const n of d.networks){if(!n.ssid)continue;const option=document.createElement("option");option.value=n.ssid;option.label=n.rssi+" dBm";list.append(option);}message("found",String(d.networks.length));return;}if(d.state===3)throw Error("error");}throw Error("error");
    }catch(e){error(e);}finally{active=false;await refresh();}};
    $("wifiForm").onsubmit=async e=>{e.preventDefault();if(active)return;const headers=auth();if(!headers||!confirm(w().confirm))return;active=true;labels();let accepted=false;try{
      await request("setup",{method:"POST",headers,body:new URLSearchParams({ssid:$("wifiSsid").value,password:$("wifiPassword").value})});accepted=true;$("wifiPassword").value="";message("testing");
      for(const deadline=Date.now()+50000;Date.now()<deadline;){await pause(1000);try{const d=await request("status");if(d.result===2){message("saved",d.ip);return;}if(d.result===3||d.result===4){message("failed");return;}}catch(_){}}
      message("lost");
    }catch(e){if(accepted||e.message==="error"||!w()[e.message])message("lost");else error(e);}finally{$("wifiOta").value="";$("wifiPassword").value="";active=false;await refresh();}};
    window.addEventListener("hashchange",()=>{if(currentPage()==="system")refresh();});
    document.querySelectorAll("[data-lang]").forEach(b=>b.addEventListener("click",labels));
    setInterval(()=>{if(currentPage()==="system")refresh();},5000);
    labels();if(currentPage()==="system")refresh();
  }
  // Stream a single binary HTTP body, with browser-side progress.
  function otaHttpError(status,detail=""){
    if(status===401)return Error(language==="uk"?"Неправильний пароль OTA":"Incorrect OTA password");
    return Error("HTTP "+status+(detail?" "+detail:""));
  }
  function uploadBinary(path,auth,file,onProgress){
    return new Promise((resolve,reject)=>{
      const xhr=new XMLHttpRequest();
      xhr.open("POST",path);
      xhr.setRequestHeader("Authorization",auth);
      xhr.setRequestHeader("Content-Type","application/octet-stream");
      xhr.timeout=300000;
      xhr.upload.onprogress=e=>{if(e.lengthComputable)onProgress(e.loaded,e.total);};
      xhr.onload=()=>{if(xhr.status>=200&&xhr.status<300)resolve(xhr.responseText);else reject(otaHttpError(xhr.status,xhr.responseText));};
      xhr.onerror=()=>reject(Error("Binary stream network error"));
      xhr.ontimeout=()=>reject(Error("Binary stream timeout"));
      xhr.onabort=()=>reject(Error("Binary stream aborted"));
      xhr.send(file);
    });
  }
  // Native file selection stays intact; visible labels follow the UI language.
  function refreshFilePickers(){
    const words=language==="en"?{choose:"Choose file",empty:"No file selected"}:{choose:"Вибрати файл",empty:"Файл не вибрано"};
    document.querySelectorAll(".localized-file").forEach(wrapper=>{
      const input=wrapper.querySelector('input[type="file"]'),name=wrapper.querySelector("[data-file-name]");
      wrapper.querySelector("[data-file-choose]").textContent=words.choose;
      name.textContent=input.files.length?input.files[0].name:words.empty;
      name.title=input.files.length?input.files[0].name:"";
    });
  }
  document.querySelectorAll(".localized-file input").forEach(input=>input.addEventListener("change",refreshFilePickers));
  document.querySelectorAll("[data-lang]").forEach(button=>button.addEventListener("click",refreshFilePickers));
  refreshFilePickers();
  // Firmware update; the password stays in memory only.
  const otaWords={
    uk:{diagnostics:"Діагностика",errorCodes:["","Тайм-аут","Помилка запису","Неповне передавання","Помилка перевірки","Скасовано","Не вдалося почати","Невідповідність зміщення або розміру","Файлова система зайнята","Помилка файлової системи"],manualTitle:"Режим обслуговування",manualHint:"Нагрівач і помпа вимкнені в ручному режимі, моніторинг продовжує працювати.",manualOn:"Увімкнути режим",manualOff:"Вийти з режиму",manualActive:"Активний",manualInactive:"Вимкнено",manualEnterConfirm:"Вимкнути нагрівач і помпу?",manualExitConfirm:"Вимкніть пролив і пару. Відновити керування нагрівачем і помпою?",manualRejected:"Запит відхилено",manualBrew:"Увімкнено пролив",manualSteam:"Увімкнено пару",manualOvertemp:"Спрацював захист від перегріву",exitMaintenance:"Вийти та перезапустити",exitConfirm:"Вимкніть пролив і пару. Перезапустити ESP32 та повернутися до роботи? Нагрівання може відновитися.",exitDone:"ESP32 перезапущено. Режим обслуговування вимкнено.",exitFailed:"Перезапуск не підтверджено",exitRejected:"Перезапуск відхилено. Перевірте перемикачі проливу та пари.",maintenance:"Увімкнути Arduino OTA",maintenanceHint:"Для Arduino OTA. Нагрівач і помпа вимкнені до перезапуску.",maintenanceConfirm:"Вимкніть пролив і пару. Увімкнути режим обслуговування для Arduino OTA? Для повернення до роботи потрібен перезапуск.",maintenanceActive:"Режим обслуговування активний. Можна завантажувати прошивку через Arduino IDE.",maintenanceFailed:"Не вдалося підтвердити режим обслуговування",rollback:"Відкотити прошивку",rollbackHint:"Попередній розділ може містити несумісну прошивку. Веб-файли та налаштування не відкочуються.",rollbackConfirm:"Вимкніть пролив і пару. Завантажити попередню прошивку? Веб-файли та налаштування залишаться поточними.",rollbackFailed:"Відкат не підтверджено",title:"Оновлення прошивки",running:"Активний розділ",next:"Розділ оновлення",space:"Доступний розмір",password:"Пароль OTA",file:"Файл прошивки (.bin)",md5:"MD5 файлу",hint:"Лише файл застосунку. Не використовуйте merged.bin або образ LittleFS. Оновлення вимикає нагрівач і помпу.",refresh:"Оновити стан",upload:"Оновити прошивку",confirm:"Перейти в режим обслуговування та оновити прошивку? Вимкніть пролив і пару.",sending:"Передавання",failed:"Помилка оновлення. Режим обслуговування може залишатися активним",reboot:"Запис підтверджено. Очікування перезапуску…",verified:"ESP32 завантажилася з нового розділу.",unknown:"Не вдалося підтвердити перезапуск. Перевірте Serial Monitor.",invalid:"Некоректний файл або розмір",states:{manual_monitoring:"Ручне обслуговування",normal:"Готово",rejected:"Відхилено",requested:"Очікування",web_maintenance:"Веб-обслуговування",maintenance:"Arduino OTA",asset_maintenance:"Обслуговування веб-файлів",rollback_maintenance:"Відкат прошивки",disabled:"Вимкнено",bench:"Стенд"}},
    en:{diagnostics:"Diagnostics",errorCodes:["","Timeout","Write failed","Incomplete transfer","Validation failed","Aborted","Cannot begin","Offset or length mismatch","Filesystem busy","File I/O failed"],manualTitle:"Maintenance mode",manualHint:"Heater and pump are disabled in manual mode; monitoring remains active.",manualOn:"Enter maintenance",manualOff:"Exit maintenance",manualActive:"Active",manualInactive:"Off",manualEnterConfirm:"Disable heater and pump?",manualExitConfirm:"Release brew and steam switches. Resume heater and pump control?",manualRejected:"Request refused",manualBrew:"Brew switch active",manualSteam:"Steam switch active",manualOvertemp:"Boiler overtemperature protection active",exitMaintenance:"Exit and restart",exitConfirm:"Release brew and steam switches. Restart ESP32 and resume normal operation? Heating may resume.",exitDone:"ESP32 restarted. Maintenance mode is off.",exitFailed:"Restart not confirmed",exitRejected:"Restart refused. Check brew and steam switches.",maintenance:"Enable Arduino OTA",maintenanceHint:"For Arduino OTA. Heater and pump remain disabled until restart.",maintenanceConfirm:"Release brew and steam switches. Enter maintenance for Arduino OTA? A restart is required to resume operation.",maintenanceActive:"Maintenance mode active. Firmware can be uploaded from Arduino IDE.",maintenanceFailed:"Maintenance mode not confirmed",rollback:"Rollback firmware",rollbackHint:"The other partition may contain incompatible firmware. Web assets and settings are not rolled back.",rollbackConfirm:"Release brew and steam switches. Boot the previous firmware? Web assets and settings remain unchanged.",rollbackFailed:"Rollback not confirmed",title:"Firmware update",running:"Active partition",next:"Update partition",space:"Available space",password:"OTA password",file:"Firmware file (.bin)",md5:"File MD5",hint:"Application binary only. Do not use merged.bin or a LittleFS image. Updating disables the heater and pump.",refresh:"Refresh status",upload:"Update firmware",confirm:"Enter maintenance and update firmware? Release brew and steam switches.",sending:"Uploading",failed:"Update failed. Maintenance may still be active",reboot:"Write confirmed. Waiting for restart…",verified:"ESP32 booted from the new partition.",unknown:"Restart not confirmed. Check Serial Monitor.",invalid:"Invalid file or size",states:{manual_monitoring:"Manual maintenance",normal:"Ready",rejected:"Rejected",requested:"Pending",web_maintenance:"Web maintenance",maintenance:"Arduino OTA",asset_maintenance:"Web asset maintenance",rollback_maintenance:"Firmware rollback",disabled:"Disabled",bench:"Bench"}}
  };
  if($("otaForm")){
    let otaData=null,otaBusy=false;
    const ow=()=>otaWords[language];
    const sleep=ms=>new Promise(resolve=>setTimeout(resolve,ms));
    const recoveryMode=d=>["web_maintenance","asset_maintenance","rollback_maintenance"].includes(d?.state)&&d.webRecoveryApiVersion===1;
    const recoveryReady=d=>recoveryMode(d)&&!d.webOtaActive&&!d.assetActive&&!d.webRestartPending&&d.webRecoveryExit!==1;
    function diagnosticText(d,asset=false){
      const code=Number(asset?d?.assetError:d?.webOtaError)||0;
      if(!code)return "";
      const received=asset?d.assetReceived:d.webOtaReceived,expected=asset?d.assetExpected:d.webOtaExpected;
      return ow().diagnostics+": "+(ow().errorCodes[code]||code)+" ("+received+"/"+expected+" B"+(!asset&&d.webOtaUpdateError?", Update "+d.webOtaUpdateError:"")+")";
    }
    function otaLabels(){
      document.querySelectorAll("[data-ota]").forEach(n=>n.textContent=ow()[n.dataset.ota]);
      $("otaState").textContent=otaData?(ow().states[otaData.state]||otaData.state):"—";
      $("otaUpload").disabled=otaBusy||!otaData||!otaData.ready||!["normal","rejected","web_maintenance"].includes(otaData.state);
      $("otaRefresh").disabled=otaBusy;
      if($("otaRecoveryExit")){
        $("otaRecoveryExit").hidden=!recoveryMode(otaData);
        $("otaRecoveryExit").disabled=otaBusy||!recoveryReady(otaData);
      }
      if($("otaDiagnostics"))$("otaDiagnostics").textContent=diagnosticText(otaData);
      if($("assetDiagnostics"))$("assetDiagnostics").textContent=diagnosticText(otaData,true);
      if($("manualForm")){
        const active=otaData?.state==="manual_monitoring";
        $("manualState").textContent=otaData?.manualApiVersion===1?(active?ow().manualActive:ow().manualInactive):"—";
        $("manualState").classList.toggle("active",active);
        $("manualToggle").textContent=active?ow().manualOff:ow().manualOn;
        $("manualToggle").disabled=otaBusy||otaData?.manualApiVersion!==1||!["normal","rejected","manual_monitoring"].includes(otaData.state);
        $("manualPassword").disabled=otaBusy;
        $("manualIndicator").hidden=!active;
      }
      if($("otaMaintenance"))$("otaMaintenance").disabled=otaBusy||!otaData||otaData.apiVersion!==3||!otaData.ready||!["normal","rejected"].includes(otaData.state);
      if($("otaExitMaintenance")){
        const manual=otaData?.state==="maintenance"&&otaData.maintenanceExitApiVersion===1;
        $("otaExitMaintenance").hidden=!manual;
        $("otaExitMaintenance").disabled=otaBusy||!manual||![0,2].includes(otaData?.maintenanceExitState);
        if($("otaMaintenance"))$("otaMaintenance").hidden=!!manual;
      }
      if($("otaRollback"))$("otaRollback").disabled=otaBusy||!otaData||otaData.rollbackApiVersion!==1||!otaData.ready||!["normal","rejected"].includes(otaData.state);
      for(const id of ["otaPassword","otaFile"])$(id).disabled=otaBusy;
    }
    async function otaRead(){
      const r=await fetch("/api/system/ota",{cache:"no-store",signal:AbortSignal.timeout(5000)});
      if(!r.ok)throw otaHttpError(r.status);
      return r.json();
    }
    async function otaRefresh(){
      if(otaBusy)return;
      try{otaData=await otaRead();$("otaRunning").textContent=otaData.running;$("otaNext").textContent=otaData.next;$("otaSpace").textContent=formatStorageBytes(otaData.nextBytes);}
      catch(e){otaData=null;for(const id of ["otaRunning","otaNext","otaSpace"])$(id).textContent="—";}
      otaLabels();
    }
    $("otaRefresh").addEventListener("click",otaRefresh);
    if($("otaRecoveryExit"))$("otaRecoveryExit").addEventListener("click",async()=>{
      if(otaBusy||!recoveryReady(otaData))return;
      if(!$("otaPassword").reportValidity()||!confirm(ow().exitConfirm))return;
      const auth="Basic "+btoa(String.fromCharCode(...new TextEncoder().encode("ota:"+$("otaPassword").value)));
      $("otaPassword").value="";
      otaBusy=true;otaLabels();
      try{
        const r=await fetch("/api/system/ota/web-exit",{method:"POST",headers:{Authorization:auth},signal:AbortSignal.timeout(10000)});
        if(r.status!==202)throw otaHttpError(r.status,await r.text());
        let verified=false;
        for(let i=0;i<30;i++){
          await sleep(1500);
          let d;try{d=await otaRead();}catch(_){continue;}
          if(d.state==="normal"){verified=true;break;}
          if(d.webRecoveryExit===2)throw Error(ow().exitRejected);
        }
        $("otaResult").textContent=verified?ow().exitDone:ow().exitFailed;
      }catch(e){$("otaResult").textContent=ow().exitFailed+" ("+e.message+")";}
      finally{otaBusy=false;await otaRefresh();}
    });
    if($("manualForm"))$("manualForm").addEventListener("submit",async e=>{
      e.preventDefault();
      if(otaBusy||otaData?.manualApiVersion!==1)return;
      const active=otaData.state==="manual_monitoring";
      if(!confirm(active?ow().manualExitConfirm:ow().manualEnterConfirm))return;
      const auth="Basic "+btoa(String.fromCharCode(...new TextEncoder().encode("ota:"+$("manualPassword").value)));
      $("manualPassword").value="";
      otaBusy=true;otaLabels();
      try{
        const r=await fetch("/api/system/ota/manual-"+(active?"exit":"enter"),{method:"POST",headers:{Authorization:auth},signal:AbortSignal.timeout(10000)});
        if(r.status!==202)throw otaHttpError(r.status);
        let ok=false,reason=0;
        for(let i=0;i<20;i++){
          await sleep(250);
          const d=await otaRead();
          if(d.state===(active?"normal":"manual_monitoring") && !(active&&d.manualExitRejected)){ok=true;break;}
          if(d.state==="rejected"||(active&&d.state==="manual_monitoring"&&d.manualExitRejected)){reason=Number(d.manualRejectReason)||0;break;}
        }
        const reasons=[[1,ow().manualBrew],[2,ow().manualSteam],[4,ow().manualOvertemp]].filter(([bit])=>reason&bit).map(([,label])=>label);
        $("manualResult").textContent=ok?(active?ow().manualInactive:ow().manualActive):ow().manualRejected+(reasons.length?": "+reasons.join("; "):"");
      }catch(e){$("manualResult").textContent=ow().manualRejected+" ("+e.message+")";}
      finally{otaBusy=false;await otaRefresh();}
    });
    if($("otaMaintenance"))$("otaMaintenance").addEventListener("click",async()=>{
      if(otaBusy||!otaData||!["normal","rejected"].includes(otaData.state))return;
      if(!$("otaPassword").reportValidity()||!confirm(ow().maintenanceConfirm))return;
      const auth="Basic "+btoa(String.fromCharCode(...new TextEncoder().encode("ota:"+$("otaPassword").value)));
      $("otaPassword").value="";
      otaBusy=true;otaLabels();
      try{
        const r=await fetch("/api/system/ota/maintenance",{method:"POST",headers:{Authorization:auth},signal:AbortSignal.timeout(10000)});
        if(r.status!==202)throw otaHttpError(r.status);
        let active=false;
        for(let i=0;i<20;i++){
          await sleep(250);
          const d=await otaRead();
          if(d.state==="maintenance"){active=true;break;}
          if(d.state==="rejected")throw Error(ow().states.rejected);
        }
        $("otaResult").textContent=active?ow().maintenanceActive:ow().maintenanceFailed;
      }catch(e){$("otaResult").textContent=ow().maintenanceFailed+" ("+e.message+")";}
      finally{otaBusy=false;await otaRefresh();}
    });
    if($("otaExitMaintenance"))$("otaExitMaintenance").addEventListener("click",async()=>{
      if(otaBusy||otaData?.state!=="maintenance"||otaData.maintenanceExitApiVersion!==1)return;
      if(!$("otaPassword").reportValidity()||!confirm(ow().exitConfirm))return;
      const auth="Basic "+btoa(String.fromCharCode(...new TextEncoder().encode("ota:"+$("otaPassword").value)));
      $("otaPassword").value="";
      otaBusy=true;otaLabels();
      try{
        const r=await fetch("/api/system/ota/exit-maintenance",{method:"POST",headers:{Authorization:auth},signal:AbortSignal.timeout(10000)});
        if(r.status!==202)throw otaHttpError(r.status);
        let verified=false;
        for(let i=0;i<30;i++){
          await sleep(1500);
          let d;try{d=await otaRead();}catch(_){continue;}
          if(d.state==="normal"){verified=true;break;}
          if(d.maintenanceExitState===2)throw Error(ow().exitRejected);
        }
        $("otaResult").textContent=verified?ow().exitDone:ow().exitFailed;
      }catch(e){$("otaResult").textContent=ow().exitFailed+" ("+e.message+")";}
      finally{otaBusy=false;await otaRefresh();}
    });
    if($("otaRollback"))$("otaRollback").addEventListener("click",async()=>{
      if(otaBusy||!otaData||otaData.rollbackApiVersion!==1)return;
      if(!$("otaPassword").reportValidity()||!confirm(ow().rollbackConfirm))return;
      const auth="Basic "+btoa(String.fromCharCode(...new TextEncoder().encode("ota:"+$("otaPassword").value)));
      $("otaPassword").value="";
      const old=otaData.running;
      otaBusy=true;otaLabels();$("otaProgress").value=0;
      try{
        const r=await fetch("/api/system/ota/rollback",{method:"POST",headers:{Authorization:auth},signal:AbortSignal.timeout(10000)});
        if(r.status!==202)throw otaHttpError(r.status);
        $("otaResult").textContent=ow().reboot;
        let verified=false;
        for(let i=0;i<30;i++){
          await sleep(1500);
          let d;try{d=await otaRead();}catch(_){continue;}
          if(d.running!==old){verified=true;break;}
          if(d.rollbackError)throw Error("ESP-IDF "+d.rollbackError);
          if(d.state==="rejected")throw Error(ow().states.rejected);
        }
        $("otaResult").textContent=verified?ow().verified:ow().rollbackFailed;
      }catch(e){$("otaResult").textContent=ow().rollbackFailed+" ("+e.message+")";}
      finally{otaBusy=false;await otaRefresh();}
    });
    $("otaForm").addEventListener("submit",async e=>{
      e.preventDefault();
      if(otaBusy||!otaData)return;
      const file=$("otaFile").files[0];
      if(!file||!file.name.toLowerCase().endsWith(".bin")||file.size<1024||file.size>otaData.nextBytes){ $("otaResult").textContent=ow().invalid;return; }
      if(!confirm(ow().confirm))return;
      const bytes=new TextEncoder().encode("ota:"+$("otaPassword").value);
      const auth="Basic "+btoa(String.fromCharCode(...bytes));
      $("otaPassword").value="";
      const post=async(path,body)=>{
        const r=await fetch("/api/system/ota/"+path,{method:"POST",headers:{Authorization:auth},body,cache:"no-store",signal:AbortSignal.timeout(20000)});
        if(!r.ok)throw otaHttpError(r.status,await r.text());
        return r.text();
      };
      otaBusy=true;otaLabels();$("otaProgress").value=0;
      let began=false,finishing=false,stage="maintenance";
      try{
        const initial=await otaRead(),old=initial.running;
        if(initial.apiVersion!==3)throw Error("OTA API version mismatch; update firmware first");
        if(initial.state!=="web_maintenance"){
          await post("web-maintenance");
          let ready=false;
          for(let i=0;i<20;i++){await sleep(250);const d=await otaRead();if(d.state==="web_maintenance"){ready=true;break;}if(d.state==="rejected")throw Error(ow().states.rejected);if(d.state==="maintenance")throw Error("Wrong maintenance mode; restart ESP32");}
          if(!ready)throw Error("Maintenance timeout");
        }
        stage="MD5";const md5=assetMD5(new Uint8Array(await file.arrayBuffer()));
        stage="begin";
        await post("begin?size="+file.size+"&md5="+md5);began=true;
        stage="stream";const count=Number(await uploadBinary("/api/system/ota/stream",auth,file,(loaded,total)=>{
          const percent=Math.min(99,Math.floor(100*loaded/total));$("otaProgress").value=percent;$("otaResult").textContent=ow().sending+" "+percent+"%";
        }));
        if(count!==file.size)throw Error("Invalid stream acknowledgement");
        stage="finish";finishing=true;await post("finish");began=false;$("otaProgress").value=100;
        $("otaResult").textContent=ow().reboot;
        let verified=false;
        for(let i=0;i<30;i++){await sleep(1500);try{const d=await otaRead();if(d.running!==old&&d.state==="normal"){verified=true;break;}}catch(_){}}
        $("otaResult").textContent=verified?ow().verified:ow().unknown;
      }catch(e){
        if(began&&!finishing)try{await post("abort");}catch(_){}
        $("otaResult").textContent=ow().failed+" ("+stage+": "+e.message+")";
      }finally{otaBusy=false;await otaRefresh();}
    });
    document.querySelectorAll("[data-lang]").forEach(b=>b.addEventListener("click",otaLabels));
    window.addEventListener("hashchange",()=>{if(currentPage()==="system")otaRefresh();});
    otaLabels();otaRefresh();setInterval(()=>{if(!otaBusy&&$("manualForm")&&currentPage()==="system"&&!document.hidden)otaRefresh();},5000);
  }
  // MD5 of a bounded file; integrity check only, not authentication.
  function assetMD5(bytes){
    const n=bytes.length, padded=new Uint8Array(Math.ceil((n+9)/64)*64);
    padded.set(bytes);padded[n]=128;
    const dv=new DataView(padded.buffer);dv.setUint32(padded.length-8,n*8,true);
    const shifts=[7,12,17,22,5,9,14,20,4,11,16,23,6,10,15,21];
    const k=Array.from({length:64},(_,i)=>Math.floor(Math.abs(Math.sin(i+1))*4294967296)>>>0);
    let A=0x67452301,B=0xefcdab89,C=0x98badcfe,D=0x10325476;
    for(let off=0;off<padded.length;off+=64){
      let a=A,b=B,c=C,d=D;
      for(let i=0;i<64;i++){
        let f,g;if(i<16){f=(b&c)|(~b&d);g=i;}else if(i<32){f=(d&b)|(~d&c);g=(5*i+1)%16;}else if(i<48){f=b^c^d;g=(3*i+5)%16;}else{f=c^(b|~d);g=(7*i)%16;}
        const x=(a+f+k[i]+dv.getUint32(off+4*g,true))|0,sh=shifts[(i>>4)*4+i%4];
        const next=(b+((x<<sh)|(x>>>(32-sh))))|0;a=d;d=c;c=b;b=next;
      }
      A=(A+a)|0;B=(B+b)|0;C=(C+c)|0;D=(D+d)|0;
    }
    return [A,B,C,D].map(v=>[0,8,16,24].map(sh=>((v>>>sh)&255).toString(16).padStart(2,"0")).join("")).join("");
  }
  if($("assetForm")){
    const words={uk:{title:"Оновлення веб-інтерфейсу",password:"Пароль OTA",hint:"Архів проливів не змінюється. Оновлюйте лише довірені файли.",upload:"Оновити файли",confirm:"Вимкніть пролив і пару. Оновити вибрані файли та перезапустити ESP32?",empty:"Виберіть хоча б один файл.",done:"Файли збережено. Перезапуск ESP32…",failed:"Помилка; вже збережені файли не скасовано",invalid:"Некоректне ім’я або розмір файлу"},en:{title:"Web interface update",password:"OTA password",hint:"Shot archive is not modified. Upload trusted files only.",upload:"Update files",confirm:"Release brew and steam switches. Update selected files and restart ESP32?",empty:"Select at least one file.",done:"Files saved. Restarting ESP32…",failed:"Update failed; previously committed files are not reverted",invalid:"Invalid file name or size"}};
    const aw=()=>words[language], pause=ms=>new Promise(r=>setTimeout(r,ms));
    const labels=()=>document.querySelectorAll("[data-asset]").forEach(n=>n.textContent=aw()[n.dataset.asset]);
    labels();document.querySelectorAll("[data-lang]").forEach(b=>b.addEventListener("click",labels));
    $("assetForm").addEventListener("submit",async e=>{
      e.preventDefault();
      const files=[["js","app.js",$("assetJs").files[0]],["css","style.css",$("assetCss").files[0]],["html","index.html",$("assetHtml").files[0]]].filter(x=>x[2]);
      if(!files.length){$("assetResult").textContent=aw().empty;return;}
      if(files.some(([key,name,file])=>file.name!==name||file.size===0||file.size>131072)){$("assetResult").textContent=aw().invalid;return;}
      if(!confirm(aw().confirm))return;
      const auth="Basic "+btoa(String.fromCharCode(...new TextEncoder().encode("ota:"+$("assetPassword").value)));
      $("assetPassword").value="";
      const controls=Array.from($("assetForm").querySelectorAll("input,button"));controls.forEach(n=>n.disabled=true);
      const post=async(path,body)=>{const r=await fetch("/api/system/assets/"+path,{method:"POST",headers:{Authorization:auth},body,signal:AbortSignal.timeout(20000)});if(!r.ok)throw otaHttpError(r.status,await r.text());return r.text();};
      const read=async()=>{const r=await fetch("/api/system/ota",{cache:"no-store",signal:AbortSignal.timeout(5000)});if(!r.ok)throw Error(r.status);return r.json();};
      let begun=false,committed=0,stage="maintenance",currentAsset="";
      const total=files.reduce((sum,x)=>sum+x[2].size,0);
      $("assetProgress").value=0;
      try{
        let d=await read();if(d.assetApiVersion!==2)throw Error("Asset API version mismatch");
        if(d.state!=="asset_maintenance"){await post("maintenance");let ready=false;for(let i=0;i<20;i++){await pause(250);d=await read();if(d.state==="asset_maintenance"){ready=true;break;}if(d.state==="rejected")break;}if(!ready)throw Error("Maintenance unavailable");}
        for(const [key,name,file] of files){
          currentAsset=name;stage="MD5";const bytes=new Uint8Array(await file.arrayBuffer());
          stage="begin";await post("begin?key="+key+"&size="+bytes.length+"&md5="+assetMD5(bytes));begun=true;
          stage="stream";const count=Number(await uploadBinary("/api/system/assets/stream",auth,file,(loaded)=>{
            $("assetProgress").value=Math.min(99,Math.floor(100*(committed+loaded)/total));$("assetResult").textContent=name+" "+$("assetProgress").value+"%";
          }));
          if(count!==bytes.length)throw Error("Invalid stream acknowledgement");
          stage="finish";await post("finish");begun=false;committed+=bytes.length;
        }
        stage="reboot";$("assetProgress").value=100;await post("reboot");$("assetResult").textContent=aw().done;
        for(let i=0;i<30;i++){await pause(1500);try{const d=await read();if(d.state==="normal"||d.state==="rejected"){location.reload();break;}}catch(_){}}
      }catch(e){if(begun)try{await post("abort");}catch(_){}$("assetResult").textContent=aw().failed+" ("+currentAsset+" "+stage+": "+e.message+")";}
      finally{controls.forEach(n=>n.disabled=false);}
    });
  }
})();
