'use strict';
const $=id=>document.getElementById(id);
let socket=null, retryTimer=null, lastWS=0, lastState=null, stateBusy=false, netBusy=false, uploading=false;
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
  const level=(kind==='fx' ? lastState?.ui_volume??20 : lastState?.alarm_volume??80)/100;
  if(level<=0)return;
  const osc=audio.createOscillator(), gain=audio.createGain(), t=audio.currentTime+delay;
  const attack=Math.min(.018,duration/3);
  osc.type='sine';osc.frequency.value=freq;gain.gain.setValueAtTime(0,t);gain.gain.linearRampToValueAtTime(.12*level,t+attack);gain.gain.exponentialRampToValueAtTime(Math.max(.00001,.001*level),t+duration);
  osc.connect(gain);gain.connect(audio.destination);const item={osc,kind};activeTones.add(item);
  osc.onended=()=>{activeTones.delete(item);osc.disconnect();gain.disconnect();};osc.start(t);osc.stop(t+duration+.02);
}
function ringPattern(){tone('alarm',880,0,.16);tone('alarm',1100,.24,.18);}
function focusChime(){[523.25,659.25,783.99,1046.5].forEach((f,i)=>tone('focus',f,i*.16,.28));}
function syncSound(playFocus=false){
  if(!online||!soundEnabled||!alarmShown||lastState?.alarm_volume===0){if(ringTimer!==null)clearInterval(ringTimer);ringTimer=null;stopTones('alarm');}
  else if(ringTimer===null){ringPattern();ringTimer=setInterval(ringPattern,1900);}
  if(!online||!soundEnabled||!focusShown||lastState?.alarm_volume===0)stopTones('focus');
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
  const active=(s.alarms||[]).filter(a=>s.ring_mask&(1<<(a.slot-1))).map(a=>'A'+a.slot);
  $('alertTime').textContent=clock(s.seconds).slice(0,5)+(active.length?' · '+active.join(', '):'');
  $('completedMinutes').textContent=`100% · ${Math.round(s.total/60)} phút`;
  if(newDone)celebrate();
  if(newRing||newDone)$('alertAnnouncement').textContent=[newRing?'Đến giờ báo thức.':'',newDone?'Hoàn thành phiên học.':''].filter(Boolean).join(' ');
  else if(!ring&&!done)$('alertAnnouncement').textContent='';
  syncSound(newDone||(alarmCleared&&done));
}
function render(s){
  const first=!lastState;lastState=s;
  $('time').textContent=s.clock_valid===false?'--:--:--':clock(s.seconds); $('rtcStatus').textContent=s.rtc_ok?'RTC DS3231 · đồng bộ':s.clock_valid?'Giữ giờ bằng ESP32 · kiểm tra RTC':'Chưa có giờ hợp lệ · hãy đồng bộ';$('tab').textContent='OLED: '+(['CLOCK','ALARM','FOCUS','ENV','WIFI','SETTINGS'][s.tab]||'--');
  const next=(s.alarms||[]).find(a=>a.slot===s.next_alarm);
  $('alarmState').textContent=next?('A'+next.slot+' · '+pad(next.hour)+':'+pad(next.minute)):'Không có lịch tới';
  $('alarmSummary').textContent=(s.alarm_count||0)+' báo thức đang bật'+(s.snooze?' · Đang hoãn chuông':'');
  renderAlarmList(s);
  $('focusTime').textContent=`${pad(Math.floor(s.remaining/60))}:${pad(s.remaining%60)}`;
  const p=s.total>0?Math.round(100*(s.total-s.remaining)/s.total):0;$('progress').value=Math.max(0,Math.min(100,p));$('percent').textContent=p+'%';$('dial').style.setProperty('--p',Math.max(0,Math.min(100,p))+'%');
  $('focusStatus').textContent=['Sẵn sàng','Đang học','Tạm dừng','Hoàn thành'][s.focus]+(s.focus_alert?' · HẾT GIỜ':'');$('ack').hidden=!s.focus_alert;
  if(first||!$('focusForm').dataset.dirty)$('minutes').value=s.focus_min;
  $('temp').textContent=s.env_ok?Number(s.temp).toFixed(1)+' °C':'-- °C';$('hum').textContent=s.env_ok?Number(s.hum).toFixed(1)+' %':'-- %';$('envStatus').textContent=s.env_ok?'DHT22 · dữ liệu thực':'Chưa có dữ liệu DHT22';
  $('clockDate').textContent=s.date ? pad(s.date%100)+'/'+pad(Math.floor(s.date/100)%100)+'/'+Math.floor(s.date/10000) : '--/--/----';
  $('clockGlance').hidden=s.focus!==1;
  $('miniFocus').textContent=$('focusTime').textContent; $('miniStatus').textContent=$('focusStatus').textContent;
  $('miniProgress').value=$('progress').value;
  if(!$('settingsForm').dataset.dirty){
    $('uiVolume').value=s.ui_volume??20; $('alarmVolume').value=s.alarm_volume??100; $('reverse').checked=!!s.encoder_reversed; $('alarmHz').value=s.alarm_hz??3000;
    showVolume();
  }
  $('otaVersion').textContent='V'+(s.firmware||'--')+' · '+(s.firmware_slot||'--');
  $('otaState').textContent=!s.ota_available?'OTA chưa khả dụng':s.ota_busy?'Đang ghi firmware…':s.ota_open?'Đã mở khóa · '+s.ota_seconds+' giây · tối đa '+Math.floor(s.ota_max/1024)+' KiB':'Đang khóa · mở trên OLED · tối đa '+Math.floor(s.ota_max/1024)+' KiB';
  updateUploadButton();
  renderAlerts(s);
}
let online=false;
function connection(ok,mode){
  if(online!==ok){online=ok;for(const el of document.querySelectorAll('[data-control]'))el.disabled=!ok;}
  updateUploadButton();
  if(lastState)renderAlarmList(lastState);
  $('link').textContent=mode;$('link').dataset.online=ok?'1':'0';
  syncSound();
}
async function poll(force=false){if(uploading||stateBusy||(!force&&Date.now()-lastWS<2500))return;stateBusy=true;try{const first=!lastState;const s=await api('/api/state');render(s);connection(true,'HTTP · Online');if(first)msg('Đã kết nối với đồng hồ.');}catch(err){connection(false,'Mất kết nối');}finally{stateBusy=false;}}
async function network(){if(uploading||netBusy)return;netBusy=true;try{const n=await api('/api/wifi');$('networkStatus').textContent=n.status+(n.ssid?' · '+n.ssid:'');$('apName').textContent=n.ap_active?'AP: '+n.ap+' / 192.168.4.1':'AP đã tắt';const address=n.ip||(n.ap_active?'192.168.4.1':'');$('ip').textContent=address||'--';if(address){$('ip').href='http://'+address;}else $('ip').removeAttribute('href');$('scan').disabled=!online||n.connecting||n.scanning;const select=$('networks'), chosen=select.value;const signature=JSON.stringify(n.networks);if(select.dataset.signature!==signature){select.replaceChildren(new Option('Chọn mạng hoặc nhập SSID',''));for(const item of n.networks)select.add(new Option(`${item.ssid} (${item.rssi} dBm)${item.secured?' · khóa':''}`,item.ssid));select.value=chosen;select.dataset.signature=signature;}}catch(e){/* state poll reports disconnect */}finally{netBusy=false;}}
function wsStart(){if(uploading||socket)return;let ws;try{ws=new WebSocket(`${location.protocol==='https:'?'wss':'ws'}://${location.host}/ws`);}catch(_){retryTimer=setTimeout(wsStart,15000);return;}socket=ws;ws.onmessage=ev=>{try{const first=!lastState;render(JSON.parse(ev.data));lastWS=Date.now();connection(true,'WebSocket · Online');if(first)msg('Đã kết nối với đồng hồ.');}catch(_){}};ws.onerror=()=>ws.close();ws.onclose=()=>{socket=null;lastWS=0;clearTimeout(retryTimer);retryTimer=setTimeout(wsStart,15000);};}
async function cmd(action,extra={}){try{await api('/api/command',{action,...extra});msg('Đã gửi lệnh; chờ trạng thái từ đồng hồ.');if(action!=='sound_test'&&!alarmShown&&!focusShown)tone('fx',1000,0,.045);setTimeout(()=>poll(true),200);return true;}catch(err){msg(err.message);return false;}}
for(const b of document.querySelectorAll('[data-action]'))b.onclick=()=>cmd(b.dataset.action);
$('sync').onclick=()=>{const d=new Date();cmd('clock_set',{seconds:d.getHours()*3600+d.getMinutes()*60+d.getSeconds(),date:d.getFullYear()*10000+(d.getMonth()+1)*100+d.getDate()});};
$('focusForm').oninput=()=>{$('focusForm').dataset.dirty='1';};
$('focusForm').onsubmit=async e=>{e.preventDefault();if(await cmd('focus_set',{minutes:Number($('minutes').value)}))$('focusForm').dataset.dirty='';};
$('scan').onclick=async()=>{try{await api('/api/wifi/scan',{});msg('Đang quét Wi-Fi 2.4 GHz...');network();}catch(err){msg(err.message);}};
$('networks').onchange=()=>{if($('networks').value)$('ssid').value=$('networks').value;};
$('wifiForm').onsubmit=async e=>{e.preventDefault();try{await api('/api/wifi/connect',{ssid:$('ssid').value,password:$('password').value});$('password').value='';msg('Đang kết nối router. Xem địa chỉ IP trên tab WIFI của OLED.');network();}catch(err){msg(err.message);}};

function showVolume(){
  for(const [input,out] of [['uiVolume','uiValue'],['alarmVolume','alarmValue']]){
    $(out).textContent=$(input).value+'%';$(input).style.setProperty('--value',$(input).value+'%');
  }
  $('hzValue').textContent=$('alarmHz').value+' Hz'; $('alarmHz').style.setProperty('--value',((Number($('alarmHz').value)-1500)/45)+'%');
}
$('settingsForm').oninput=()=>{$('settingsForm').dataset.dirty='1';showVolume();};
$('settingsForm').onsubmit=async e=>{
  e.preventDefault();
  const values={ui_volume:Number($('uiVolume').value),alarm_volume:Number($('alarmVolume').value),reversed:$('reverse').checked?1:0};
  if(await cmd('settings_set',values)&&await cmd('alarm_hz_set',{hz:Number($('alarmHz').value)}))$('settingsForm').dataset.dirty='';
};
async function testSound(alarm){
  if($('settingsForm').dataset.dirty){
    msg('Hãy lưu cài đặt trước khi thử âm thanh.');return;
  }
  await cmd('sound_test',{alarm:alarm?1:0});
}
$('testFx').onclick=()=>testSound(false);$('testAlarm').onclick=()=>testSound(true);
function updateUploadButton(){
  if(!$('uploadButton'))return;
  const s=lastState;
  $('uploadButton').disabled=uploading||!online||!s?.ota_available||!s?.ota_open||!!s?.ota_busy||s?.focus===1||!!s?.ring||!!s?.focus_alert;
}
function uploadStatus(text,percent){
  $('uploadText').textContent=text;
  $('uploadProgress').value=percent;
  $('uploadPercent').textContent=percent+'%';
}
$('otaForm').onsubmit=e=>{
  e.preventDefault();
  if(uploading||$('uploadButton').disabled)return;
  const file=$('firmwareFile').files[0], code=$('otaCode').value;
  if(!file||!file.name.toLowerCase().endsWith('.bin')||!/^\d{8}$/.test(code)){
    uploadStatus('Chọn file ứng dụng .bin và nhập 8 chữ số.',0);return;
  }
  if(file.size>lastState.ota_max||file.size<288){uploadStatus('Kích thước file không hợp lệ.',0);return;}
  if(!confirm('Đồng hồ sẽ khởi động lại sau cập nhật. Tiếp tục?'))return;
  uploading=true;updateUploadButton();clearTimeout(retryTimer);
  if(socket)socket.close();
  uploadStatus('Đang gửi firmware…',0);
  const xhr=new XMLHttpRequest();
  xhr.open('POST','/api/ota');
  xhr.setRequestHeader('Content-Type','application/octet-stream');
  xhr.setRequestHeader('X-OTA-Code',code);
  xhr.timeout=260000;
  $('otaCode').value='';
  xhr.upload.onprogress=ev=>{
    if(ev.lengthComputable)uploadStatus('Đang tải lên…',Math.min(99,Math.round(ev.loaded*100/ev.total)));
  };
  xhr.upload.onload=()=>uploadStatus('Đang kiểm tra và chọn phân vùng khởi động…',99);
  const retry=text=>{
    uploading=false;uploadStatus(text,0);poll(true);network();wsStart();
  };
  xhr.onload=()=>{
    let result={};try{result=JSON.parse(xhr.responseText);}catch(_){}
    if(xhr.status===200&&result.ok){
      uploadStatus(result.rebooting?'Đã ghi thành công, chờ khởi động lại…':'Đã ghi, hãy tắt/bật nguồn thủ công.',100);
      if(result.rebooting)setTimeout(()=>location.reload(),8000);
      return;
    }
    retry(result.error||'Cập nhật không thành công. Hãy mở khóa lại trên OLED.');
  };
  xhr.onerror=()=>retry('Mất kết nối. Kiểm tra firmware đang chạy trước khi thử lại.');
  xhr.ontimeout=()=>retry('Quá thời gian. Kiểm tra firmware đang chạy trước khi thử lại.');
  xhr.send(file);
};
const alarmRows=[];
function buildAlarmList(){
  for(let i=1;i<=8;i++){
    const form=document.createElement('form');form.className='alarm-slot';
    form.innerHTML=`<div><span class="slot-name">A${i}</span><span class="slot-status">--</span></div><input type="time" aria-label="Giờ báo thức ${i}" required value="07:00" data-control disabled><label class="toggle"><input type="checkbox" aria-label="Bật báo thức ${i}" data-control disabled> Bật</label><div class="row-actions"><button type="submit" data-control disabled>Thêm</button><button type="button" class="secondary" data-control disabled>Xóa</button></div>`;
    const time=form.querySelector('input[type=time]'), enabled=form.querySelector('input[type=checkbox]'),save=form.querySelector('button[type=submit]'),del=form.querySelector('button[type=button]');
    const row={form,time,enabled,save,del,status:form.querySelector('.slot-status'),dirty:false,pending:null,present:false};
    alarmRows.push(row);$('alarmList').append(form);
    time.oninput=()=>{row.dirty=true;};
    const send=async(action,extra,expected)=>{
      row.pending={expected,expires:Date.now()+4000};row.dirty=false;
      if(!await cmd(action,{slot:i,...extra})){row.pending=null;if(lastState)renderAlarmList(lastState);}
    };
    enabled.onchange=()=>{
      if(!row.present||row.dirty){row.dirty=true;return;}
      send('alarm_slot_toggle',{enabled:enabled.checked?1:0},{present:true,enabled:enabled.checked});
    };
    form.onsubmit=e=>{
      e.preventDefault();
      if(!time.value)return;
      const [hour,minute]=time.value.split(':').map(Number);
      send('alarm_slot_set',{hour,minute,enabled:enabled.checked?1:0},{present:true,hour,minute,enabled:enabled.checked});
    };
    del.onclick=()=>{
      if(row.present&&confirm('Xóa báo thức A'+i+'?'))send('alarm_slot_delete',{}, {present:false});
    };
  }
}
function renderAlarmList(s){
  $('alarmCount').textContent=(s.alarm_count||0)+' đang bật';
  for(let i=0;i<alarmRows.length;i++){
    const row=alarmRows[i],a=(s.alarms||[])[i]||{present:false,enabled:false};
    const hasPending=row.pending&&Date.now()<row.pending.expires&&!Object.entries(row.pending.expected).every(([k,v])=>a[k]===v);
    if(!hasPending)row.pending=null;
    row.present=!!a.present;
    row.form.dataset.enabled=a.enabled?'1':'0';
    row.status.textContent=(s.ring_mask&(1<<i))?'Đang reo':(s.snooze_mask&(1<<i))?'Đang hoãn':a.present?(a.enabled?'Đang bật':'Đang tắt'):'Chưa đặt';
    row.save.textContent=a.present?'Lưu':'Thêm';
    row.del.disabled=!online||uploading||!a.present||!!row.pending;
    row.save.disabled=!online||uploading||!!row.pending;
    row.enabled.disabled=!online||uploading||!!row.pending;
    row.time.disabled=!online||uploading||!!row.pending;
    if(!row.dirty&&!row.pending){row.time.value=a.present?pad(a.hour)+':'+pad(a.minute):'07:00';row.enabled.checked=a.present?!!a.enabled:true;}
  }
}
buildAlarmList();
showVolume();
setInterval(()=>poll(),1000);setInterval(network,2000);poll(true);network();wsStart();
