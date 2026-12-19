'use strict';
const $=id=>document.getElementById(id);
let socket=null, retryTimer=null, lastWS=0, lastState=null, stateBusy=false, netBusy=false;
const msg=t=>{$('msg').textContent=t;};
async function api(path,data){
  const opt={headers:{},cache:'no-store'};
  if(data!==undefined){opt.method='POST';opt.headers['Content-Type']='application/json';opt.body=JSON.stringify(data);}
  const r=await fetch(path,opt); const j=await r.json(); if(!r.ok)throw Error(j.error||r.status); return j;
}
const pad=n=>String(n).padStart(2,'0');
function clock(n){return `${pad(Math.floor(n/3600))}:${pad(Math.floor(n/60)%60)}:${pad(n%60)}`;}
// Web sound is opt-in; browsers require a user gesture to unlock audio.
let audio=null, soundEnabled=false, ringTimer=null, activeTones=new Set();
let alarmShown=false, focusShown=false;
function stopTones(kind=null){
  for(const item of [...activeTones])if(!kind||item.kind===kind){try{item.osc.stop();}catch(_){}activeTones.delete(item);}
}
function tone(kind,freq,delay,duration){
  if(!soundEnabled||!audio||audio.state!=='running')return;
  const osc=audio.createOscillator(), gain=audio.createGain(), t=audio.currentTime+delay;
  osc.type='sine';osc.frequency.value=freq;gain.gain.setValueAtTime(0,t);gain.gain.linearRampToValueAtTime(.075,t+.018);gain.gain.exponentialRampToValueAtTime(.001,t+duration);
  osc.connect(gain);gain.connect(audio.destination);const item={osc,kind};activeTones.add(item);
  osc.onended=()=>{activeTones.delete(item);osc.disconnect();gain.disconnect();};osc.start(t);osc.stop(t+duration+.02);
}
function ringPattern(){tone('alarm',880,0,.16);tone('alarm',1100,.24,.18);}
function focusChime(){[523.25,659.25,783.99,1046.5].forEach((f,i)=>tone('focus',f,i*.16,.28));}
function syncSound(playFocus=false){
  if(!online||!soundEnabled||!alarmShown){if(ringTimer!==null)clearInterval(ringTimer);ringTimer=null;stopTones('alarm');}
  else if(ringTimer===null){ringPattern();ringTimer=setInterval(ringPattern,1900);}
  if(!online||!soundEnabled||!focusShown)stopTones('focus');
  else if(playFocus&&!alarmShown)focusChime();
}
$('soundToggle').onclick=async()=>{
  if(soundEnabled){soundEnabled=false;stopTones();syncSound();}
  else{try{const AC=window.AudioContext||window.webkitAudioContext;if(!AC)throw Error('unsupported');audio=audio||new AC();await audio.resume();if(audio.state!=='running')throw Error('blocked');soundEnabled=true;syncSound(true);}
  catch(_){msg('Trình duyệt chưa cho phép âm thanh Web.');soundEnabled=false;}}
  $('soundToggle').setAttribute('aria-pressed',String(soundEnabled));$('soundToggle').textContent=soundEnabled?'Tắt âm thanh Web':'Bật âm thanh Web';
};
function celebrate(){
  const box=$('focusAlert').querySelector('.confetti');box.replaceChildren();
  const colors=['#26734d','#e4ad4d','#82b6a0','#b3cf70'];
  for(let i=0;i<22;i++){const el=document.createElement('i');el.style.setProperty('--x',((i*37)%98)+'%');el.style.setProperty('--d',((i%7)*.08)+'s');el.style.setProperty('--drift',((i%5-2)*25)+'px');el.style.setProperty('--c',colors[i%4]);box.append(el);}
}
function renderAlerts(s){
  const ring=!!s.ring, done=!!s.focus_alert;
  const newRing=ring&&!alarmShown, newDone=done&&!focusShown, alarmCleared=!ring&&alarmShown;
  alarmShown=ring;focusShown=done;
  $('alerts').hidden=!ring&&!done;$('alarmAlert').hidden=!ring;$('focusAlert').hidden=!done;
  $('alertTime').textContent=clock(s.seconds).slice(0,5);
  $('completedMinutes').textContent=`100% · ${Math.round(s.total/60)} phút`;
  if(newDone)celebrate();
  if(newRing||newDone)$('alertAnnouncement').textContent=[newRing?'Đến giờ báo thức.':'',newDone?'Hoàn thành phiên học.':''].filter(Boolean).join(' ');
  else if(!ring&&!done)$('alertAnnouncement').textContent='';
  syncSound(newDone||(alarmCleared&&done));
}
function render(s){
  const first=!lastState;lastState=s;
  $('time').textContent=s.clock_valid===false?'--:--:--':clock(s.seconds); $('rtcStatus').textContent=s.rtc_ok?'RTC DS3231 · đồng bộ':s.clock_valid?'Giữ giờ bằng ESP32 · kiểm tra RTC':'Chưa có giờ hợp lệ · hãy đồng bộ';$('tab').textContent='OLED: '+(['CLOCK','FOCUS','ENV','WIFI'][s.tab]||'--');
  $('alarmState').textContent=`${pad(s.alarm_h)}:${pad(s.alarm_m)} ${s.enabled?'ON':'OFF'}${s.ring?' · RING':s.snooze?' · SNOOZE':''}`;
  if(first||!$('alarmForm').dataset.dirty){$('alarmTime').value=`${pad(s.alarm_h)}:${pad(s.alarm_m)}`;$('alarmEnable').checked=s.enabled;}
  $('focusTime').textContent=`${pad(Math.floor(s.remaining/60))}:${pad(s.remaining%60)}`;
  const p=s.total>0?Math.round(100*(s.total-s.remaining)/s.total):0;$('progress').value=Math.max(0,Math.min(100,p));$('percent').textContent=p+'%';$('dial').style.setProperty('--p',Math.max(0,Math.min(100,p))+'%');
  $('focusStatus').textContent=['Sẵn sàng','Đang học','Tạm dừng','Hoàn thành'][s.focus]+(s.focus_alert?' · HẾT GIỜ':'');$('ack').hidden=!s.focus_alert;
  if(first||!$('focusForm').dataset.dirty)$('minutes').value=s.focus_min;
  $('temp').textContent=s.env_ok?Number(s.temp).toFixed(1)+' °C':'-- °C';$('hum').textContent=s.env_ok?Number(s.hum).toFixed(1)+' %':'-- %';$('envStatus').textContent=s.env_ok?'DHT22 · dữ liệu thực':'Chưa có dữ liệu DHT22';
  renderAlerts(s);
}
let online=false;
function connection(ok,mode){
  if(online!==ok){online=ok;for(const el of document.querySelectorAll('[data-control]'))el.disabled=!ok;}
  $('link').textContent=mode;$('link').dataset.online=ok?'1':'0';
  syncSound();
}
async function poll(force=false){if(stateBusy||(!force&&Date.now()-lastWS<2500))return;stateBusy=true;try{const first=!lastState;const s=await api('/api/state');render(s);connection(true,'HTTP · Online');if(first)msg('Đã kết nối với đồng hồ.');}catch(err){connection(false,'Mất kết nối');}finally{stateBusy=false;}}
async function network(){if(netBusy)return;netBusy=true;try{const n=await api('/api/wifi');$('networkStatus').textContent=n.status+(n.ssid?' · '+n.ssid:'');$('apName').textContent=n.ap_active?'AP: '+n.ap+' / 192.168.4.1':'AP đã tắt';const address=n.ip||(n.ap_active?'192.168.4.1':'');$('ip').textContent=address||'--';if(address){$('ip').href='http://'+address;}else $('ip').removeAttribute('href');$('scan').disabled=!online||n.connecting||n.scanning;const select=$('networks'), chosen=select.value;const signature=JSON.stringify(n.networks);if(select.dataset.signature!==signature){select.replaceChildren(new Option('Chọn mạng hoặc nhập SSID',''));for(const item of n.networks)select.add(new Option(`${item.ssid} (${item.rssi} dBm)${item.secured?' · khóa':''}`,item.ssid));select.value=chosen;select.dataset.signature=signature;}}catch(e){/* state poll reports disconnect */}finally{netBusy=false;}}
function wsStart(){if(socket)return;let ws;try{ws=new WebSocket(`${location.protocol==='https:'?'wss':'ws'}://${location.host}/ws`);}catch(_){retryTimer=setTimeout(wsStart,15000);return;}socket=ws;ws.onmessage=ev=>{try{const first=!lastState;render(JSON.parse(ev.data));lastWS=Date.now();connection(true,'WebSocket · Online');if(first)msg('Đã kết nối với đồng hồ.');}catch(_){}};ws.onerror=()=>ws.close();ws.onclose=()=>{socket=null;lastWS=0;clearTimeout(retryTimer);retryTimer=setTimeout(wsStart,15000);};}
async function cmd(action,extra={}){try{await api('/api/command',{action,...extra});msg('Đã gửi lệnh; chờ trạng thái từ đồng hồ.');setTimeout(()=>poll(true),200);return true;}catch(err){msg(err.message);return false;}}
for(const b of document.querySelectorAll('[data-action]'))b.onclick=()=>cmd(b.dataset.action);
$('sync').onclick=()=>{const d=new Date();cmd('clock_set',{seconds:d.getHours()*3600+d.getMinutes()*60+d.getSeconds(),date:d.getFullYear()*10000+(d.getMonth()+1)*100+d.getDate()});};
$('alarmForm').oninput=()=>{$('alarmForm').dataset.dirty='1';};$('focusForm').oninput=()=>{$('focusForm').dataset.dirty='1';};
$('alarmForm').onsubmit=async e=>{e.preventDefault();const [hour,minute]=$('alarmTime').value.split(':').map(Number);if(await cmd('alarm_set',{hour,minute,enabled:$('alarmEnable').checked?1:0}))$('alarmForm').dataset.dirty='';};
$('focusForm').onsubmit=async e=>{e.preventDefault();if(await cmd('focus_set',{minutes:Number($('minutes').value)}))$('focusForm').dataset.dirty='';};
$('scan').onclick=async()=>{try{await api('/api/wifi/scan',{});msg('Đang quét Wi-Fi 2.4 GHz...');network();}catch(err){msg(err.message);}};
$('networks').onchange=()=>{if($('networks').value)$('ssid').value=$('networks').value;};
$('wifiForm').onsubmit=async e=>{e.preventDefault();try{await api('/api/wifi/connect',{ssid:$('ssid').value,password:$('password').value});$('password').value='';msg('Đang kết nối router. Xem địa chỉ IP trên tab WIFI của OLED.');network();}catch(err){msg(err.message);}};

setInterval(()=>poll(),1000);setInterval(network,2000);poll(true);network();wsStart();
