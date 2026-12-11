// web_page.h - the setup page served at / (HTML, CSS and JS in one string).
#pragma once
#include <pgmspace.h>

static const char INDEX_HTML[] PROGMEM = R"HTML(<!doctype html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>BusClock</title>
<style>
body{font-family:system-ui,-apple-system,sans-serif;background:#111;color:#eee;margin:0 auto;padding:16px;max-width:480px}
h1{font-size:22px;margin:0 0 2px}.sub{color:#999;font-size:13px;margin:0 0 16px}
fieldset{border:1px solid #333;border-radius:12px;margin:0 0 14px;padding:12px 14px}
legend{color:#fbb033;padding:0 6px;font-weight:600}
label{display:block;font-size:13px;color:#bbb;margin:12px 0 4px}
input,select,button{width:100%;box-sizing:border-box;padding:10px;border-radius:8px;border:1px solid #444;background:#1c1c1c;color:#eee;font-size:16px}
input[type=range]{padding:0;border:0;background:none}
button{background:#fbb033;color:#111;border:0;font-weight:600;cursor:pointer}
button.sec{background:#2a2a2a;color:#eee}
.row{display:flex;gap:8px;align-items:end}.row>*{flex:1}
.chk{display:flex;align-items:center;gap:8px;font-size:14px;color:#eee}.chk input{width:auto;margin:0}
.st{font-size:14px;line-height:1.7}.warn{color:#ff6b6b}.ok{color:#5ee27a}
#msg{margin:10px 0;font-size:14px;min-height:20px}
.badge{display:inline-block;min-width:28px;padding:2px 6px;border-radius:4px;font-weight:700;text-align:center;font-size:14px;margin-right:4px}
.bus{border:1px solid #333;border-radius:10px;padding:4px 12px 12px;margin:10px 0}
.bushead{display:flex;align-items:center;gap:8px;margin-top:8px}.bushead b{flex:1}
.bushead button{width:auto;padding:6px 10px;font-size:13px}
.showing{color:#fbb033}
[hidden]{display:none!important}
</style></head><body>
<h1>BusClock</h1><p class="sub"><span id="badges"></span>countdown sign</p>
<fieldset><legend>Status</legend><div class="st" id="status">Loading…</div></fieldset>
<form id="f">
<fieldset><legend>Wi-Fi</legend>
<label for="ssidSel">Network</label>
<div class="row"><select id="ssidSel"><option value="">Scanning…</option></select>
<button type="button" class="sec" id="scan" style="flex:0 0 80px">Scan</button></div>
<input id="ssid" name="ssid" placeholder="Network name" style="margin-top:8px" autocomplete="off">
<label for="pass">Password</label>
<input id="pass" name="pass" type="password" placeholder="Leave blank to keep the saved one">
</fieldset>
<fieldset><legend>Buses</legend>
<div id="buses"></div>
<button type="button" class="sec" id="addBus">+ Add a bus</button>
<p class="sub" id="busNote" style="margin:6px 0 0"></p>
<p class="sub" style="margin:8px 0 0">With more than one bus, the panel switches to the next when the stop name finishes scrolling. A bus set to show on every other screen comes back between each of the others.</p>
<label for="rotate">If a stop name fits without scrolling, switch after <b id="rotateV"></b> seconds</label>
<input type="range" id="rotate" name="rotate" min="3" max="30">
<p class="sub" style="margin:4px 0 0">Each bus's countdown turns amber when it's time to leave and red when you'd have to run, based on its walk time.</p>
<label class="chk"><input type="checkbox" id="hideNoBus" name="hideNoBus"> Skip buses that show NO BUS</label>
<label class="chk"><input type="checkbox" id="sleepNoBus" name="sleepNoBus"> Sleep when none of the buses are running</label>
<p class="sub" style="margin:4px 0 0">NO BUS means the bus tracker lists nothing in the next 9 hours. Skipped buses come back on their own once a bus is listed. If every bus shows NO BUS they all stay on screen, unless the clock sleeps.</p>
<input type="hidden" id="busesJson" name="buses">
</fieldset>
<fieldset><legend>Weather</legend>
<label class="chk"><input type="checkbox" id="weather" name="weather"> Show the temperature and weather next to the time</label>
<div class="row"><div><label for="wxunit">Units</label><select id="wxunit" name="wxunit"><option value="f">°F</option><option value="c">°C</option></select></div>
<div><label for="wxloc">Weather for</label><select id="wxloc" name="wxloc"><option value="stop">Bus 1's stop</option><option value="custom">Another place</option></select></div></div>
<div class="row" id="wxCustom"><div><label for="lat">Latitude</label><input id="lat" name="lat" inputmode="decimal"></div>
<div><label for="lon">Longitude</label><input id="lon" name="lon" inputmode="decimal"></div></div>
<p class="sub" style="margin:4px 0 0" id="wxNote"></p>
</fieldset>
<fieldset><legend>Display</legend>
<label for="bri">Brightness: <b id="briV"></b></label><input type="range" id="bri" name="bri" min="1" max="255">
<label for="nbri">Night brightness: <b id="nbriV"></b></label><input type="range" id="nbri" name="nbri" min="1" max="255">
<label for="scroll">Stop name scroll speed: <b id="scrollV"></b> pixels per second</label><input type="range" id="scroll" name="scroll" min="10" max="100">
<div class="row"><div><label for="nstart">Night starts</label><select id="nstart" name="nstart"></select></div>
<div><label for="nend">Night ends</label><select id="nend" name="nend"></select></div></div>
<label class="chk"><input type="checkbox" id="sleep" name="sleep"> Sleep: turn the panel off when nobody needs it</label>
<div class="row"><div><label for="sstart">Sleep starts</label><select id="sstart" name="sstart"></select></div>
<div><label for="send">Sleep ends</label><select id="send" name="send"></select></div></div>
<p class="sub" style="margin:4px 0 0">While asleep the panel is dark and the clock stops checking for buses (it starts again a few minutes before waking). Press the BOOT button briefly to see the clock for a minute.</p>
<label for="driver">Panel driver chip (try another if the panel shows noise)</label>
<select id="driver" name="driver"><option value="0">Standard shift register (most panels)</option>
<option value="1">FM6126A</option><option value="2">ICN2038S</option></select>
</fieldset>
<button type="submit">Save</button>
</form>
<div id="msg"></div>
<button class="sec" id="forget">Forget Wi-Fi and reopen setup</button>
<script>
const $=id=>document.getElementById(id);
const esc=t=>String(t).replace(/[&<>"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]));
function opt(sel,v,t){const o=document.createElement('option');o.value=v;o.textContent=t;sel.appendChild(o);}
for(const s of ['nstart','nend','sstart','send'])for(let h=0;h<24;h++)opt($(s),h,((h%12)||12)+(h<12?' AM':' PM'));
for(const id of ['rotate','bri','nbri','scroll'])$(id).oninput=()=>$(id+'V').textContent=$(id).value;
// Route and stop lists come straight from PVTA's bus tracker (it allows
// browser requests), so they only load while this phone is online.
const PVTA='https://bustracker.pvta.com/InfoPoint/rest/';
let routes=null;            // null until loaded (or if PVTA can't be reached)
const stopCache=new Map();  // route id -> promise of its stops
let buses=[],maxBuses=4;    // {route,name,color,stop,stopName,walk,everyOther,lat,lon}
const offlineNote='Route and stop lists load from the PVTA bus tracker while this phone is online. Saved buses are kept.';
async function getJson(path){const r=await fetch(PVTA+path);if(!r.ok)throw new Error('HTTP '+r.status);return r.json();}
// Like the panel: the number is cut out (dark) unless the badge is too dark to show it.
function badge(name,bg){
  const b=document.createElement('span'),v=parseInt(bg,16)||0,max=Math.max(v>>16,(v>>8)&255,v&255);
  b.className='badge';b.textContent=name;b.style.background='#'+bg;b.style.color=max<64?'#ddd':'#111';return b;
}
function showBadges(){const h=$('badges');h.innerHTML='';for(const b of buses)h.appendChild(badge(b.name,b.color));}
// RouteDetails -> stops in route order, minus each direction's last stop (buses end there)
function routeStops(d){
  const names=new Map((d.Stops||[]).map(s=>[s.StopId,s.Name||''])),where=new Map((d.Stops||[]).map(s=>[s.StopId,s]));
  const rs=(d.RouteStops||[]).filter(r=>/^[A-Z]{1,4}$/.test(r.Direction||'')).sort((a,b)=>a.SortOrder-b.SortOrder);
  const toward={},last={};
  rs.forEach((r,i)=>{toward[r.Direction]=names.get(r.StopId);last[r.Direction]=i;});
  return rs.filter((r,i)=>i!==last[r.Direction]&&names.get(r.StopId)).map(r=>({key:r.StopId+':'+r.Direction,name:names.get(r.StopId),toward:toward[r.Direction],
    lat:where.get(r.StopId).Latitude,lon:where.get(r.StopId).Longitude}));
}
// Where the weather is for: bus 1's stop (once its stop list has loaded), or the typed place.
function wxShow(){
  const stop=$('wxloc').value==='stop',b=buses[0];
  $('wxCustom').hidden=stop;
  $('wxNote').textContent=!stop?'Find a place\'s latitude and longitude on a map app. The forecast comes from Open-Meteo.':
    b&&b.lat!=null?'Weather for '+(b.stopName||'bus 1\'s stop').split(' toward ')[0]+', from Open-Meteo.':
    b?'Using the last saved location until bus 1\'s stop list loads.':'Add a bus, or choose another place.';
}
function wxPlace(){
  const b=buses[0];
  if($('wxloc').value==='stop'&&b&&b.lat!=null){$('lat').value=b.lat.toFixed(5);$('lon').value=b.lon.toFixed(5);}
}
function stopsFor(route){
  if(!stopCache.has(route))stopCache.set(route,getJson('RouteDetails/Get/'+route).then(routeStops).catch(e=>{stopCache.delete(route);throw e;}));
  return stopCache.get(route);
}
function fillRoutes(sel,b){
  sel.innerHTML='';
  if(routes){for(const r of routes)opt(sel,r.RouteId,r.ShortName+' · '+r.LongName);}
  if(!routes||!routes.some(r=>r.RouteId==b.route))opt(sel,b.route,b.name);
  sel.value=b.route;
}
async function fillStops(sel,b){
  sel.innerHTML='';opt(sel,'','Loading stops…');
  try{
    const stops=await stopsFor(b.route);
    sel.innerHTML='';opt(sel,'','Choose a stop…');
    for(const s of stops)opt(sel,s.key,s.name+' → '+s.toward);
    const s=stops.find(s=>s.key==b.stop);
    sel.value=s?b.stop:'';
    if(!s){b.stop='';b.stopName='';}
    b.lat=s?s.lat:null;b.lon=s?s.lon:null;wxShow();
  }catch(e){
    sel.innerHTML='';
    if(b.stop)opt(sel,b.stop,b.stopName||b.stop);else opt(sel,'','Choose a stop…');
    $('busNote').textContent=offlineNote;
  }
}
function renderBuses(){
  const box=$('buses');box.innerHTML='';
  buses.forEach((b,i)=>{
    const card=document.createElement('div');card.className='bus';
    card.innerHTML='<div class="bushead"><span></span><b>Bus '+(i+1)+'</b><button type="button" class="sec">Remove</button></div>'+
      '<label>Route</label><select class="r"></select><label>Stop and direction</label><select class="s"></select>'+
      '<label>Walk to the stop: <b class="wv"></b> min</label><input type="range" class="w" min="0" max="20">'+
      '<label class="chk"><input type="checkbox" class="eo"> Show on every other screen</label>';
    const head=card.querySelector('.bushead span'),rs=card.querySelector('.r'),ss=card.querySelector('.s'),w=card.querySelector('.w'),wv=card.querySelector('.wv'),eo=card.querySelector('.eo');
    head.replaceWith(badge(b.name,b.color));
    fillRoutes(rs,b);fillStops(ss,b);
    w.value=b.walk;wv.textContent=b.walk;
    w.oninput=()=>{b.walk=+w.value;wv.textContent=b.walk;};
    // one bus at most: it comes back between each of the others
    eo.checked=!!b.everyOther;eo.onchange=()=>{for(const x of buses)x.everyOther=false;b.everyOther=eo.checked;renderBuses();};
    rs.onchange=()=>{
      const r=routes&&routes.find(x=>String(x.RouteId)==rs.value);if(!r)return;
      Object.assign(b,{route:r.RouteId,name:r.ShortName,color:r.Color,stop:'',stopName:'',lat:null,lon:null});
      renderBuses();
    };
    ss.onchange=async()=>{
      const o=ss.selectedOptions[0];b.stop=ss.value;b.stopName=b.stop?o.textContent.replace(' → ',' toward '):'';
      const s=(await stopsFor(b.route).catch(()=>[])).find(s=>s.key==b.stop);
      b.lat=s?s.lat:null;b.lon=s?s.lon:null;wxShow();
    };
    card.querySelector('.bushead button').onclick=()=>{buses.splice(i,1);renderBuses();};
    box.appendChild(card);
  });
  $('addBus').hidden=buses.length>=maxBuses;
  showBadges();wxShow();
}
$('addBus').onclick=()=>{
  // start from the last bus's route: tracking the same route at another stop is common
  const last=buses[buses.length-1]||{route:30030,name:'30',color:'FBB033',walk:4};
  buses.push({route:last.route,name:last.name,color:last.color,stop:'',stopName:'',walk:last.walk});
  renderBuses();
};
async function loadConfig(){
  const c=await (await fetch('/api/config')).json();
  buses=c.buses;maxBuses=c.maxBuses;
  $('rotate').min=c.rotateMin;$('rotate').max=c.rotateMax;
  $('scroll').min=c.scrollMin;$('scroll').max=c.scrollMax;
  $('ssid').value=c.ssid;
  for(const k of ['rotate','bri','nbri','scroll','nstart','nend','sstart','send','driver','wxunit','wxloc','lat','lon'])$(k).value=c[k];
  for(const k of ['sleep','hideNoBus','sleepNoBus','weather'])$(k).checked=c[k];
  for(const id of ['rotate','bri','nbri','scroll'])$(id+'V').textContent=$(id).value;
  renderBuses();
  try{routes=(await getJson('Routes/GetVisibleRoutes')).filter(r=>r.IsVisible!==false).sort((a,b)=>a.SortOrder-b.SortOrder);}
  catch(e){$('busNote').textContent=offlineNote;}
  renderBuses();
}
async function scan(){
  $('ssidSel').innerHTML='<option value="">Scanning…</option>';
  try{
    const n=await (await fetch('/api/scan')).json();
    $('ssidSel').innerHTML='';opt($('ssidSel'),'',n.length?'Choose a network…':'No networks found');
    for(const w of n)opt($('ssidSel'),w.ssid,w.ssid+'  ('+w.rssi+' dBm'+(w.open?', open':'')+')');
  }catch(e){$('ssidSel').innerHTML='<option value="">Scan failed</option>';}
}
$('wxloc').onchange=wxShow;
$('ssidSel').onchange=()=>{if($('ssidSel').value){$('ssid').value=$('ssidSel').value;$('pass').focus();}};
$('scan').onclick=scan;
async function status(){
  try{
    const s=await (await fetch('/api/status')).json();
    let h='Wi-Fi: '+(s.connected?'<span class=ok>connected to '+esc(s.ssid)+'</span> ('+s.ip+')':'<span class=warn>not connected</span>')+'<br>';
    h+='Time: '+(s.time||'not set yet')+'<br>';
    if(s.asleep)h+='Panel: asleep'+(s.asleep=='nobus'?' (no buses running)':'')+'<br>';
    const age=a=>a<120?a+' s ago':Math.round(a/60)+' min ago';
    const w=s.weather;
    if(w)h+='Weather: '+(w.age<0?'<span class=warn>'+(w.error?esc(w.error):'not loaded yet')+'</span>':
      w.temp+'°'+w.unit+', '+esc(w.desc)+' · '+(w.age<=w.maxAge?'<span class=ok>updated '+age(w.age)+'</span>':'<span class=warn>last update '+age(w.age)+', hidden</span>'))+'<br>';
    if(!s.buses.length)h+='Buses: <span class=warn>none chosen</span><br>';
    s.buses.forEach((b,i)=>{
      h+=badge(b.route,b.color).outerHTML+(i==s.showing&&s.buses.length>1&&!s.asleep?'<span class=showing>(on screen) </span>':'')+
        (b.hidden?'<span class=warn>(skipped: no bus) </span>':'')+esc(b.stop)+'<br>';
      h+='&nbsp;&nbsp;Next'+(b.everyOther?' (every other screen)':'')+': '+(b.next.length?b.next.map(m=>m+' min').join(', '):'none listed');
      h+=' · '+(b.liveAge<0?'<span class=warn>no data yet</span>':b.liveAge<=s.maxAge?'<span class=ok>updated '+age(b.liveAge)+'</span>':'<span class=warn>last update '+age(b.liveAge)+'</span>')+'<br>';
    });
    if(s.liveError)h+='<span class=warn>Bus tracker: '+esc(s.liveError)+'</span>';
    $('status').innerHTML=h;
  }catch(e){}
}
$('f').onsubmit=async e=>{
  e.preventDefault();
  const ready=buses.filter(b=>b.stop);
  if(ready.length<buses.length&&!confirm('Buses without a stop will be removed. Save anyway?'))return;
  $('busesJson').value=JSON.stringify(ready);
  wxPlace();
  $('msg').textContent='Saving…';
  try{const r=await fetch('/save',{method:'POST',body:new URLSearchParams(new FormData($('f')))});$('msg').textContent=await r.text();}
  catch(err){$('msg').textContent='Saved. The clock is restarting.';}
  $('pass').value='';buses=ready;renderBuses();setTimeout(status,1500);
};
$('forget').onclick=async()=>{
  if(!confirm('Forget the saved Wi-Fi network and restart in setup mode?'))return;
  try{await fetch('/forget',{method:'POST'});}catch(e){}
  $('msg').textContent='Restarting. Join the "BusClock" Wi-Fi network to set it up again.';
};
loadConfig().then(()=>{status();scan();});
setInterval(status,10000);
</script></body></html>)HTML";
