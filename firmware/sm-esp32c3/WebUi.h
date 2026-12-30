// Self-contained web page of the smart meter (issue #9): no external resources, inline CSS and
// vanilla JS. All dynamic text goes in with textContent, never innerHTML.
// Not compiled: after a change run python3 tools/gzip_web_ui.py, which writes the compressed WebUiGz.h.
#ifndef WEBUI_H
#define WEBUI_H

#include <pgmspace.h>

static const char WEB_UI_HTML[] PROGMEM = R"WEBUI(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>SmartMeter DIY</title>
<style>
:root{--bg:#f4f5f7;--card:#fff;--fg:#1d2330;--mut:#667085;--line:#d5d9e0;--acc:#0b6bcb;--bad:#b42318;--ok:#067647;--warn:#fff4d6;--warnfg:#6b4b00;--c1:#0b6bcb;--c2:#067647}
@media(prefers-color-scheme:dark){:root{--bg:#10141c;--card:#1a202c;--fg:#e6e9ef;--mut:#9aa3b2;--line:#323a4b;--acc:#5aa4ff;--bad:#ff8a80;--ok:#5fd39a;--warn:#3a3000;--warnfg:#ffe08a;--c1:#5aa4ff;--c2:#5fd39a}}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--fg);font:15px/1.4 system-ui,sans-serif}
main{max-width:760px;margin:0 auto;padding:8px}
h1{font-size:1.3em;margin:8px 0}
h2{font-size:1.05em;margin:0 0 8px}
h3{font-size:.95em;margin:14px 0 6px}
section,.banner{background:var(--card);border:1px solid var(--line);border-radius:8px;padding:12px;margin:10px 0}
.banner{background:var(--warn);color:var(--warnfg);border-color:var(--warnfg)}
dl{display:grid;grid-template-columns:max-content 1fr;gap:4px 12px;margin:0;align-items:center}
dt{color:var(--mut)}dd{margin:0;word-break:break-all}
dd button{margin:0 0 0 6px;padding:2px 10px}
label{display:block;margin:8px 0 2px;color:var(--mut);font-size:.9em}
input,select,button{font:inherit;color:inherit;background:var(--bg);border:1px solid var(--line);border-radius:6px;padding:7px 9px}
input[type=text],input[type=password],input[type=number],select{width:100%}
input[type=checkbox]{width:auto;margin-right:6px}
button{background:var(--acc);color:#fff;border-color:var(--acc);cursor:pointer;margin:8px 6px 0 0}
button.sec{background:transparent;color:var(--acc)}
button.bad{background:var(--bad);border-color:var(--bad);color:#fff}
button:disabled{opacity:.5}
canvas{width:100%;height:150px;display:block}
.ch{position:relative}.ch canvas{touch-action:pan-y}
.tip{position:absolute;top:0;background:var(--card);border:1px solid var(--line);border-radius:6px;padding:3px 8px;font-size:.8em;white-space:pre;pointer-events:none}
#wlist button{display:flex;justify-content:space-between;width:100%;margin:4px 0 0;text-align:left;white-space:pre}
.cap{display:flex;flex-wrap:wrap;gap:4px 12px;font-size:.85em;color:var(--mut);margin-top:2px}
.cap i{display:inline-block;width:10px;height:10px;border-radius:2px;margin-right:4px}
.msg{min-height:1.2em;margin-top:6px;font-size:.9em}
.note{margin-top:6px;font-size:.9em}
.msg.err{color:var(--bad)}.msg.ok{color:var(--ok)}
.hide{display:none}
.pop{position:fixed;inset:0;background:rgba(0,0,0,.55);display:flex;align-items:center;justify-content:center;padding:16px;z-index:10}
.pop.hide{display:none}
.pop>div{background:Canvas;color:CanvasText;border-radius:8px;padding:8px 20px 20px;max-width:26em}
.row{display:flex;gap:6px;align-items:center}
.tabs{display:flex;gap:2px;border-bottom:1px solid var(--line);overflow-x:auto;margin:6px 0}
.tabs button{margin:0;background:transparent;color:var(--fg);border:0;border-bottom:3px solid transparent;border-radius:0;padding:8px 14px}
.tabs button.on{border-bottom-color:var(--acc);color:var(--acc);font-weight:600}
.tab[hidden]{display:none}
table{width:100%;border-collapse:collapse;font-size:.88em}
td,th{text-align:left;padding:4px 6px;border-bottom:1px solid var(--line);vertical-align:top}
th{color:var(--mut);font-weight:500}
td.num{text-align:right;font-variant-numeric:tabular-nums}
td.lv{white-space:nowrap}
.lv-warning{color:var(--warnfg);font-weight:600}.lv-error{color:var(--bad);font-weight:600}.lv-debug{color:var(--mut)}
</style>
</head>
<body>
<main>
<h1>SmartMeter DIY</h1>
<div id="warn" class="banner hide"><b>No password set.</b> Anyone on the local network can change the settings and start an update. Set a password under Settings. The traffic is plain HTTP (not encrypted): do not reuse a password you use elsewhere.</div>
<div id="offline" class="banner hide">No connection to the meter.</div>

<div id="netpop" class="pop hide" role="alertdialog" aria-labelledby="neth"><div>
<h3 id="neth">Confirm the new network settings</h3>
<p id="nettext"></p>
<p><a id="netlink"></a></p>
<p id="netleft"></p>
<button id="netkeep" type="button" class="hide">Keep these settings</button>
<button id="netclose" type="button" class="sec hide">Close</button>
<div class="msg" id="netmsg"></div>
</div></div>
<nav class="tabs" id="tabs" role="tablist">
<button type="button" data-tab="dashboard" class="on">Dashboard</button>
<button type="button" data-tab="status">Status</button>
<button type="button" data-tab="data">Data</button>
<button type="button" data-tab="logging">Logging</button>
<button type="button" data-tab="settings">Settings</button>
</nav>

<div class="tab" id="tab-dashboard">
<section>
<h2>Dashboard</h2>
<div id="charts"></div>
</section>
</div>

<div class="tab" id="tab-status" hidden>
<section>
<h2>Status</h2>
<h3>Device</h3>
<dl>
<dt>Emon ID</dt><dd><span id="sig">-</span> <button class="sec" id="copy" type="button">Copy</button></dd>
<dt>Firmware</dt><dd><span id="fw">-</span> <a id="fwn" href="#" target="_blank" rel="noopener noreferrer" hidden>Release notes</a></dd>
<dt>Uptime</dt><dd id="up">-</dd>
<dt>Free memory</dt><dd id="mem">-</dd>
</dl>
<button class="sec" id="restart" type="button">Restart</button>
<div class="msg" id="restartmsg"></div>
<h3>Network</h3>
<dl>
<dt>WiFi</dt><dd id="wifi">-</dd>
<dt>Transmit power</dt><dd id="txp">-</dd>
<dt>Gateway</dt><dd id="gw">-</dd>
<dt>DNS servers</dt><dd id="dnsl">-</dd>
<dt id="wchgt" class="hide">WiFi change</dt><dd id="wchg" class="hide">-</dd>
</dl>
<h3>MQTT</h3>
<dl>
<dt>Encryption</dt><dd id="mtlss">-</dd>
<dt>QoS</dt><dd id="mqosnow">-</dd>
<dt>Next publish</dt><dd id="mnext">-</dd>
<dt>Waiting to be sent</dt><dd id="mqueue">-</dd>
</dl>
<table id="mtab"><thead><tr><th>Server</th><th>State</th><th>Last status</th></tr></thead><tbody></tbody></table>
<button type="button" id="mre">Reconnect</button>
<div class="msg" id="mremsg"></div>
<h3>Meter data</h3>
<dl>
<dt>P1</dt><dd id="p1">-</dd>
<dt>Meter</dt><dd id="meter">-</dd>
<dt>Telegrams</dt><dd id="tcount">-</dd>
<dt id="tcrct" class="hide">CRC errors</dt><dd id="tcrc" class="hide">-</dd>
<dt>DSMR version</dt><dd id="dsmr">-</dd>
</dl>
<button id="scan" type="button" disabled>Check for meter</button>
<div class="msg" id="scanmsg"></div>
<h3>TCP Listen Server</h3>
<dl>
<dt>Port</dt><dd id="tcp">-</dd>
</dl>
<table id="ctab"><thead><tr><th>Connected client (IP address)</th></tr></thead><tbody></tbody></table>
<h3>Time</h3>
<dl>
<dt>Time</dt><dd id="clock">-</dd>
<dt>Time sync</dt><dd id="tsync">-</dd>
</dl>
<button id="tsyncnow" type="button">Sync time now</button>
<div class="msg" id="tsyncmsg"></div>
<h3>Updates</h3>
<dl>
<dt>Updates</dt><dd id="ota">-</dd>
<dt>Channel</dt><dd id="och">-</dd>
<dt>Available</dt><dd id="oav">-</dd>
</dl>
<button id="chk" type="button">Check for update now</button>
<button id="upd" type="button" disabled>Install update</button>
<div class="msg" id="chkmsg"></div>
</section>
</div>

<div class="tab" id="tab-data" hidden>
<section>
<h2>Meter data</h2>
<table id="dtab"><tbody></tbody></table>
<p class="cap">Latest values of the last telegram. Raw JSON: <a href="/data">/data</a></p>
</section>
</div>

<div class="tab" id="tab-logging" hidden>
<section>
<h2>Event log</h2>
<div class="row">
<select id="llevel" style="width:auto"><option value="debug">debug</option><option value="info" selected>info</option><option value="warning">warning</option><option value="error">error</option></select>
<button type="button" class="sec" id="lrefresh" style="margin:0">Refresh</button>
<button type="button" class="sec" id="ldown" style="margin:0">Download</button>
</div>
<table id="ltab"><tbody></tbody></table>
<p class="cap" id="lcap"></p>
<p class="cap">Raw JSON: <a href="/logging">/logging</a></p>
</section>
</div>

<div class="tab" id="tab-settings" hidden>
<section>
<h2>Settings</h2>
<div id="loginbox" class="hide">
<p>Log in to view and change the settings.</p>
<form id="fLogin">
<label for="lpw">Password</label><input id="lpw" type="password" autocomplete="current-password">
<button type="submit" id="lbtn">Log in</button>
<div class="msg" id="lmsg"></div>
</form>
</div>
<div id="settings" class="hide">
<button class="sec" id="logout" type="button">Log out</button>

<h3>WiFi</h3>
<form id="fWifi">
<label for="wssid">SSID</label><input id="wssid" type="text" maxlength="32" autocomplete="off">
<button class="sec" id="wscan" type="button">Scan</button>
<div id="wlist"></div>
<label for="wpw">Password</label><input id="wpw" type="password" maxlength="63" autocomplete="off" placeholder="WiFi password">
<button type="submit">Save WiFi</button>
<div class="msg"></div>
</form>
<form id="fTx">
<label><input id="txa" type="checkbox">Adapt TX power to signal</label>
<label for="txl">TX power</label><select id="txl"><option value="2">2 dBm</option><option value="5">5 dBm</option><option value="8.5">8.5 dBm</option><option value="11">11 dBm</option><option value="13">13 dBm</option><option value="15">15 dBm</option><option value="16.5">16.5 dBm</option><option value="18">18 dBm</option><option value="20">20 dBm</option></select>
<div class="msg err" id="txwarn"></div>
<div class="msg err hide" id="txlim"></div>
<div class="cap">The kit sends with less power when the WiFi signal is strong, which lowers the load on the P1 port. Off: the chosen power; after a failed connection 11 dBm for 10 minutes.</div>
<button type="submit">Save TX power</button>
<div class="msg"></div>
</form>

<h3>Network</h3>
<form id="fNet">
<label for="nname">Device name</label><input id="nname" type="text" maxlength="31" autocomplete="off" autocapitalize="none" spellcheck="false">
<div class="cap" id="nurl"></div>
<label for="nmode">IP address</label><select id="nmode"><option value="dhcp">DHCP (from the router)</option><option value="fixed">fixed</option></select>
<div id="nfix" class="hide">
<label for="nip">IP address</label><input id="nip" type="text" maxlength="15" autocomplete="off">
<label for="nmask">Subnet mask</label><input id="nmask" type="text" maxlength="15" autocomplete="off">
<label for="ngw">Gateway</label><input id="ngw" type="text" maxlength="15" autocomplete="off">
</div>
<label for="dns1">Primary DNS server</label><input id="dns1" type="text" maxlength="15" placeholder="from DHCP" autocomplete="off">
<label for="dns2">Secondary DNS server</label><input id="dns2" type="text" maxlength="15" placeholder="from DHCP" autocomplete="off">
<div class="cap">With DHCP, empty DNS fields use the servers of the router (a change applies after a reconnect or reboot). Public DNS servers do not know local names.</div>
<button type="submit">Save network</button>
<div class="msg"></div>
</form>

<h3>MQTT</h3>
<form id="fMqtt">
<label for="mhost">Host</label><input id="mhost" type="text" maxlength="63" autocomplete="off">
<label for="mport">Port</label><input id="mport" type="number" min="1" max="65535">
<label><input id="mtls" type="checkbox">Encrypt (TLS)</label>
<div class="cap">The kit then needs the network time first and publishes nothing until it is known.</div>
<div id="mtlsw" class="hide">
<label><input id="mfb" type="checkbox">Fall back to plain MQTT if TLS fails</label>
<label for="mplain">Plain port</label><input id="mplain" type="number" min="1" max="65535">
</div>
<label for="muser">User</label><input id="muser" type="text" maxlength="63" autocomplete="off">
<label for="mpw">Password</label><input id="mpw" type="password" maxlength="63" autocomplete="new-password">
<div class="cap" id="mpwnote"></div>
<label for="mqos">Delivery</label><select id="mqos"><option value="1">At least once (QoS 1)</option><option value="0">Once (QoS 0)</option></select>
<div class="cap">At least once keeps about 10 minutes of telegrams while the server is not reachable.</div>
<h4>Secondary server (optional)</h4>
<div class="cap">Used when the primary server is not reachable. The kit goes back to the primary when it works again.</div>
<label for="m2host">Host</label><input id="m2host" type="text" maxlength="127" autocomplete="off">
<label for="m2port">Port</label><input id="m2port" type="number" min="1" max="65535">
<label><input id="m2tls" type="checkbox">Encrypt (TLS)</label>
<div id="m2tlsw" class="hide">
<label><input id="m2fb" type="checkbox">Fall back to plain MQTT if TLS fails</label>
<label for="m2plain">Plain port</label><input id="m2plain" type="number" min="1" max="65535">
</div>
<label for="m2user">User</label><input id="m2user" type="text" maxlength="31" autocomplete="off">
<label for="m2pw">Password</label><input id="m2pw" type="password" maxlength="31" autocomplete="new-password">
<div class="cap" id="m2pwnote"></div>
<button type="submit">Save MQTT</button>
<button type="button" id="m2rem">Remove secondary</button>
<div class="msg"></div>
</form>

<h3>P1 port</h3>
<form id="fP1">
<label for="pbaud">Baud rate</label>
<select id="pbaud"><option value="0">Not set (search automatically)</option><option value="115200">115200 (DSMR 4/5)</option><option value="9600">9600 (DSMR 2/3, 7E1)</option></select>
<button type="submit">Save P1</button>
<div class="msg"></div>
</form>

<h3>Remote log</h3>
<form id="fLog">
<label for="llevelset">Send events to the server from level</label>
<select id="llevelset"><option value="warning">Warning and error (default)</option><option value="error">Error only</option><option value="info">Info (for support)</option><option value="debug">Debug (for support)</option></select>
<div class="cap">The event log is sent over MQTT so it can be read remotely by the EMON ID. It never contains passwords, the WiFi name or IP addresses. Info and debug are meant to be on temporarily.</div>
<button type="submit">Save log level</button>
<div class="msg"></div>
</form>

<h3>TCP data port</h3>
<form id="fTcp">
<label for="tport">Port (1024-65535, not 80)</label><input id="tport" type="number" min="1024" max="65535">
<button type="submit">Save port</button>
<div class="msg"></div>
</form>

<h3>Automatic updates</h3>
<form id="fUpd">
<label><input id="uen" type="checkbox">Automatic updates</label>
<label for="uch">Release channel</label>
<select id="uch"><option value="stable">stable</option><option value="beta">beta</option></select>
<div id="betaw" class="note" hidden>A beta is a test version, not yet approved as a release. With an unstable build the kit may stop working and must then be flashed again over USB.</div>
<button type="submit">Save updates</button>
<div class="msg"></div>
</form>

<h3>Password</h3>
<form id="fPw">
<div id="curbox"><label for="pcur">Current password</label><input id="pcur" type="password" autocomplete="current-password"></div>
<label for="pnew">New password (8-64 characters)</label><input id="pnew" type="password" maxlength="64" autocomplete="new-password">
<label for="pnew2">Repeat new password</label><input id="pnew2" type="password" maxlength="64" autocomplete="new-password">
<button type="submit" id="pset">Set password</button>
<button type="button" class="bad hide" id="prem">Remove password</button>
<div class="msg"></div>
</form>
</div>
</section>
</div>
</main>
<script>
(function(){
'use strict';
var $=function(i){return document.getElementById(i)};
var csrf='',sess={password_set:false,logged_in:false},clockBase=null,clockAt=0,tzShift=0,nextAt=null,tgAt=null,tgBaudSet=false;
// Adapting: the disabled list shows the power in use, otherwise the chosen one
var txMan='11',txNow='';
function txShow(){var a=$('txa').checked;$('txl').disabled=a;$('txl').value=a&&txNow?txNow:txMan;
 $('txwarn').textContent=a?'On a weak signal the kit can go up to 20 dBm. From 16.5 dBm, connect an external USB power supply for reliable operation.':+txMan>=16.5?'Connect an external USB power supply: the P1 port cannot reliably power the kit at this level.':''}
$('txa').addEventListener('change',txShow);
$('txl').addEventListener('change',function(){txMan=this.value;txShow()});
$('uch').addEventListener('change',function(){$('betaw').hidden=this.value!='beta'});
// Editing a field after a save: the old "Saved." no longer applies (it stays 60 s otherwise)
['input','change'].forEach(function(ev){document.addEventListener(ev,function(e){var f=e.target.closest&&e.target.closest('form');if(!f)return;var m=f.querySelector('.msg.ok');if(m)setMsg(m,'',true)})});
function txt(id,t){$(id).textContent=t}
// A change of address is undone unless it is confirmed on the new address (#160)
var lastStatus=null,netEnd=0,netSince=0,netKept=0,netShut=false;
function netMode(){
  var fixed=$('nmode').value=='fixed';$('nfix').classList.toggle('hide',!fixed);
  var w=lastStatus&&lastStatus.wifi;if(!fixed||!w)return;
  var now={nip:w.ip,nmask:w.mask,ngw:w.gateway,dns1:(w.dns||[])[0],dns2:(w.dns||[])[1]};
  for(var id in now)if(!$(id).value&&now[id]&&now[id]!='0.0.0.0')$(id).value=now[id];
}
function netShow(left,ip,applied){
  netEnd=Date.now()+left*1000;
  var url='http://'+(ip||((lastStatus&&lastStatus.name)||'p1-meter')+'.local')+'/';
  $('neth').textContent='Confirm the new network settings';
  $('nettext').textContent=applied?'Click "Keep these settings" within 2 minutes of the change, otherwise the previous settings come back.':
   'Open the kit on the new address within 2 minutes and click "Keep these settings" there, otherwise the previous settings come back.'+(ip?'':' If the link does not open, look up the address of the kit in your router.');
  $('netlink').href=url;$('netlink').textContent=applied?'':'Open '+url;
  $('netkeep').classList.toggle('hide',!applied);
  if($('netpop').classList.contains('hide')){$('netclose').classList.add('hide');setMsg($('netmsg'),'',true)}
  $('netpop').classList.remove('hide');netTick();
}
function netTick(){
  if(!netEnd)return;
  var s=Math.max(0,Math.ceil((netEnd-Date.now())/1000));
  $('netleft').textContent=s?'Time left: '+Math.floor(s/60)+':'+('0'+s%60).slice(-2):'Time is up: the kit goes back to the previous settings.';
  if(!s){netEnd=0;$('netkeep').classList.add('hide');$('netclose').classList.remove('hide')}
}
function netState(s){
  lastStatus=s;var t=s.net_trial;
  if(!t)netShut=false;
  if(t){if(Date.now()-netKept>6000&&!netShut)netShow(t.left_s,t.ip,t.applied)}
  else if(netEnd&&Date.now()-netSince>3000){netEnd=0;$('netpop').classList.add('hide')}
}
setInterval(netTick,1000);
$('nmode').addEventListener('change',netMode);
function netUrl(){var n=$('nname').value.trim().toLowerCase();$('nurl').textContent=n?'Address: http://'+n+'.local':''}
$('nname').addEventListener('input',netUrl);
$('netclose').onclick=function(){netShut=true;$('netpop').classList.add('hide')};
$('netkeep').onclick=function(){
  var m=$('netmsg');
  function done(){netKept=Date.now();netEnd=0;setMsg(m,'',true);$('netpop').classList.add('hide')}
  function lost(){if(!netEnd)return;setMsg(m,'No answer from the kit. Click again, or close and reload the page.',false);$('netclose').classList.remove('hide')}
  var slow=setTimeout(lost,8000);
  setMsg(m,'Confirming...',true);
  api('POST','/api/settings/network/confirm',{}).then(function(r){
    clearTimeout(slow);
    // 409: nothing left to confirm, an earlier click arrived after all
    if(r.status===409||result(m,r,'Kept.'))done();else $('netclose').classList.remove('hide');
  }).catch(function(){clearTimeout(slow);lost()});
};
function tlsLine(m){
  if(!m.tls)return;
  var w=m.tls_warning?' ('+m.tls_warning+')':'',p=', port '+m.port,t;
  if(m.tls==='tls_verified')t='TLS active, verified'+p;
  else if(m.tls==='tls_unverified')t='TLS active, certificate not verified'+w+p;
  else if(m.tls==='plain_fallback')t='Not encrypted (fallback'+(m.tls_warning?': '+m.tls_warning:'')+')'+p+', TLS retried later';
  else if(m.tls==='waiting_time')t='Waiting for time synchronisation (TLS)';
  else t='Not encrypted (TLS off)'+p;
  txt('mtlss',t);$('mtlss').className=m.tls==='tls_verified'?'':'lv-warning';
}
function tlsToggle(on,port,wrap){
  var p=parseInt(port.value,10);
  if(on){if(p===1883||p===11883)port.value=8883}else if(p===8883)port.value=1883;
  wrap.classList.toggle('hide',!on);
}
function num(v,u){return v===null||v===undefined?'-':v+(u||'')}
// Uptime ticks every second between two status polls
var upBase=null,upAt=0;
function showUp(){if(upBase!==null)txt('up',dur(upBase+Math.floor((Date.now()-upAt)/1000)))}
setInterval(showUp,1000);
function dur(s){
 if(s===null||s===undefined)return '-';
 var d=Math.floor(s/86400),h=Math.floor(s%86400/3600),m=Math.floor(s%3600/60);
 return (d?d+'d ':'')+(d||h?h+'h ':'')+m+'m '+(s%60)+'s';
}
function pad(n){return (n<10?'0':'')+n}

// Older browsers do not have AbortSignal.timeout: no limit there
function timeLimit(ms){return window.AbortSignal&&AbortSignal.timeout?AbortSignal.timeout(ms):undefined}
function api(method,url,body,retried){
 var o={method:method,headers:{},cache:'no-store'};
 // Requests that hang (the kit changed address or reconnected) must not pile up in the browser
 if(method==='GET')o.signal=timeLimit(10000);
 if(method==='POST'){
  o.headers['X-CSRF']=csrf;
  o.headers['Content-Type']='application/json';
  o.body=JSON.stringify(body||{});
 }
 return fetch(url,o).then(function(r){
  return r.text().then(function(t){
   var j=null;
   try{j=JSON.parse(t)}catch(e){}
   if(r.status===403&&method==='POST'&&!retried){
    return getSession().then(function(){return api(method,url,body,true)});
   }
   if(!j)j={ok:false,error:'HTTP '+r.status+(r.status===404?' (not available in this firmware)':'')};
   j.status=r.status;
   if(r.status===401&&sess.password_set){sess.logged_in=false;showSettings()}
   return j;
  });
 });
}
function getSession(){
 return fetch('/api/session',{cache:'no-store'}).then(function(r){return r.json()}).then(function(j){
  sess=j;csrf=j.csrf||'';showSettings();
 });
}

function status(){
 fetch('/api/status',{cache:'no-store',signal:timeLimit(8000)}).then(function(r){return r.json()}).then(function(s){
  $('offline').classList.add('hide');
  txt('sig',s.signature);
  netState(s);
  var w=s.wifi;
  txNow=w.tx_power_dbm!=null?String(w.tx_power_dbm):'';if($('txa').checked)txShow();
  var max=w.tx_max_dbm;$('txlim').classList.toggle('hide',max==null);
  txt('txlim',max==null?'':'The power is limited to '+max+' dBm after a power problem. Save these settings to allow more.');
  txt('wifi',(w.connected?w.ssid:'not connected')+' ('+w.rssi+' dBm), '+w.ip);
  txt('txp',w.tx_power_dbm+' dBm');
  txt('gw',w.connected&&w.gateway?w.gateway:'-');
  txt('dnsl',w.connected&&w.dns&&w.dns.length?w.dns.join(', '):'-');
  var c=s.wifi_change;
  $('wchg').classList.toggle('hide',!c);$('wchgt').classList.toggle('hide',!c);
  if(c)txt('wchg',(c.result==='ok'?'succeeded':'failed, back on the old network ('+c.reason+')')+', '+dur(s.uptime_s-c.at_s)+' ago');
  var m=s.mqtt;
  tlsLine(m);
  txt('mqosnow',m.qos?'1 (at least once)':'0 (at most once)');
  txt('mqueue',(m.queued||0)+' telegrams'+(m.dropped?', '+m.dropped+' dropped since start':''));
  tgAt=s.p1.last_telegram_s===null?null:Date.now()-s.p1.last_telegram_s*1000;tgBaudSet=s.p1.baud_set;
  var mt=$('mtab').tBodies[0];mt.textContent='';
  (m.servers||[]).forEach(function(x){
   var tr=document.createElement('tr');
   [x.role+(x.host?' '+x.host+':'+x.port:''),x.state+(x.host&&x.tls&&x.tls!=='tls_verified'?', '+x.tls.replace('_',' '):''),x.last_status?x.last_status+', '+dur(x.last_status_s)+' ago':(x.lastError||'')].forEach(function(v){var td=document.createElement('td');td.textContent=v;tr.appendChild(td)});
   mt.appendChild(tr);
  });
  txt('meter',s.p1.meter_brand?s.p1.meter_brand+(s.p1.meter_model?' '+s.p1.meter_model:''):'unknown (no telegram yet)');
  txt('tcount',s.p1.telegrams+' since start');
  var hc=s.p1.crc_errors!==undefined;$('tcrc').classList.toggle('hide',!hc);$('tcrct').classList.toggle('hide',!hc);
  if(hc)txt('tcrc',s.p1.crc_errors+'/'+s.p1.telegrams+' telegrams since start');
  txt('dsmr',(s.p1.dsmr?'DSMR '+(s.p1.dsmr.length===2?s.p1.dsmr.charAt(0)+'.'+s.p1.dsmr.charAt(1):s.p1.dsmr):(s.p1.telegrams>0?'not reported by the meter (DSMR 3.0 or older)':'unknown (no telegram yet)'))+(s.p1.baud_set||s.p1.last_telegram_s!==null?', '+s.p1.baud+' baud':''));
  p1Line();
  nextAt=m.next_publish_s===null||m.next_publish_s===undefined?null:Date.now()+m.next_publish_s*1000;showNext();
  txt('tcp',String(s.tcp.port));
  var ct=$('ctab').tBodies[0];ct.textContent='';
  (s.tcp.list||[]).forEach(function(ip,i){var tr=document.createElement('tr'),td=document.createElement('td'),n=(s.tcp.names||[])[i];td.textContent=n?ip+' ('+n+')':ip;tr.appendChild(td);ct.appendChild(tr)});
  if(!(s.tcp.list||[]).length){var tr=document.createElement('tr'),td=document.createElement('td');td.textContent='No client connected';tr.appendChild(td);ct.appendChild(tr)}
  var sc=s.p1.scan;
  $('scan').disabled=sc.active;$('scan').classList.toggle('hide',!!s.p1.connected);
  if(sc.active)setMsg($('scanmsg'),(sc.auto?'Searching automatically (no baud rate set)... listening':'Searching... listening')+' at '+sc.baud+' baud ('+(sc.baud==9600?'DSMR 2 and 3':'DSMR 4 and 5')+'), step '+sc.step+' of '+sc.steps,true);
  else if(sc.result==='found'&&scanWatch){scanWatch=false;setMsg($('scanmsg'),'Meter found at '+s.p1.baud+' baud and saved.',true)}
  else if(sc.result==='none'&&scanWatch){scanWatch=false;setMsg($('scanmsg'),'No meter found at 9600 or 115200 baud. Check the cable and that the P1 port of the meter is enabled.',false)}
  else if(s.p1.connected&&!scanWatch&&$('scanmsg').textContent.indexOf('Searching')===0)$('scanmsg').textContent='';
  if(fwSeen!==null&&s.firmware!==fwSeen){location.reload();return}
  fwSeen=s.firmware;
  txt('fw',s.firmware);
  var nu=notesUrl(s.firmware,s.ota.channel);$('fwn').hidden=!nu;if(nu)$('fwn').href=nu;
  upBase=s.uptime_s;upAt=Date.now();showUp();
  txt('mem',s.heap_free===undefined?'-':Math.round(s.heap_free/1024)+' kB, largest block '+Math.round(s.heap_block/1024)+' kB');
  var t=s.time;
  txt('tsync',(t.synced?'synchronised':'not synchronised')+(t.zone?', zone '+t.zone:'')+', last sync '+(t.last_sync?t.last_sync.replace('T',' '):'never')+(t.last_offset_ms===null?'':' (offset '+t.last_offset_ms+' ms)'));
  txt('ota',(s.ota.enabled?'automatic updates on':'automatic updates off')+(/^downloading/.test(s.ota.state)?'':', '+s.ota.state)); // The download progress is shown under the buttons
  txt('och',s.ota.channel+(s.ota.channel==='beta'?' (betas and releases)':' (releases only)'));
  txt('oav',s.ota.latest?(s.ota.available?s.ota.latest+' is available ('+(s.ota.back_from_beta?'back from beta '+s.firmware:'running '+s.firmware)+')':upToDate(s.ota)):'not checked yet, use "Check for update now"');
  $('upd').disabled=!s.ota.available||s.ota.busy;
  $('upd').textContent=s.ota.available?(s.ota.back_from_beta?'Go back to ':'Install ')+s.ota.latest:'Install update';
  $('upd').dataset.back=s.ota.back_from_beta?'1':'';
  var was=sess.password_set;
  $('warn').classList.toggle('hide',s.password_set);
  if(was!==s.password_set)getSession();
 }).catch(function(){$('offline').classList.remove('hide')});
}

function p1Line(){
 if(tgAt===null){txt('p1','no telegram yet'+(tgBaudSet?'':', no meter found yet, searching'));return}
 if(clockBase===null){txt('p1','last telegram '+dur(Math.floor((Date.now()-tgAt)/1000))+' ago');return}
 var t=new Date((clockBase+Math.floor((tgAt-clockAt)/1000))*1000+tzShift*60000);
 txt('p1',t.getUTCFullYear()+'-'+pad(t.getUTCMonth()+1)+'-'+pad(t.getUTCDate())+' '+pad(t.getUTCHours())+':'+pad(t.getUTCMinutes())+':'+pad(t.getUTCSeconds()));
}
function showNext(){
 if(nextAt===null){txt('mnext','-');return}
 txt('mnext',Math.max(0,Math.ceil((nextAt-Date.now())/1000))+' s');
}
function showClock(){
 if(clockBase===null){txt('clock','not synchronised');return}
 var t=new Date((clockBase+Math.floor((Date.now()-clockAt)/1000))*1000+tzShift*60000);
 txt('clock',t.getUTCFullYear()+'-'+pad(t.getUTCMonth()+1)+'-'+pad(t.getUTCDate())+' '+pad(t.getUTCHours())+':'+pad(t.getUTCMinutes())+':'+pad(t.getUTCSeconds()));
}

var CH=[
 {title:'Power (kW)',t:'p_times',s:[['p_net']],v:[['p_now','kW']]},
 {title:'Energy per hour (kWh)',t:'h_times',bars:1,s:[['h_delivery','--c1'],['h_ret_neg','--c2']],v:[['h_delivery','kWh'],['h_ret_neg','kWh']]}
];
var CAP=[['+ delivery (from the grid)','--c1'],['- return delivery (to the grid)','--c2']];
function sg(v,p){return (v>0?'+':'')+(p===undefined?v:v.toFixed(p))}
function buildCharts(){
 var box=$('charts');
 CH.forEach(function(c){
  var h=document.createElement('h3');h.textContent=c.title;box.appendChild(h);
  var w=document.createElement('div');w.className='ch';box.appendChild(w);
  c.cv=document.createElement('canvas');w.appendChild(c.cv);
  c.tip=document.createElement('div');c.tip.className='tip hide';w.appendChild(c.tip);
  c.sel=null;watch(c);
  var cap=document.createElement('div');cap.className='cap';c.vb=[];
  CAP.forEach(function(k,i){
   var sp=document.createElement('span'),e=document.createElement('i');
   e.style.background='var('+k[1]+')';sp.appendChild(e);
   sp.appendChild(document.createTextNode(k[0]));
   if(c.bars){var b=document.createElement('b');sp.appendChild(document.createTextNode(' '));sp.appendChild(b);c.vb.push(b)}
   cap.appendChild(sp);
  });
  if(!c.bars){var sp=document.createElement('span'),b=document.createElement('b');sp.appendChild(document.createTextNode('now '));sp.appendChild(b);cap.appendChild(sp);c.vb.push(b)}
  box.appendChild(cap);
 });
 document.addEventListener('pointerdown',function(e){CH.forEach(function(c){if(e.target!==c.cv)unpick(c)})});
}
var PADL=46,PADR=6;
function unpick(c){if(c.sel===null)return;c.sel=null;draw(c,lastData)}
function select(c,e){
 var d=lastData;if(!d)return;
 var r=c.cv.getBoundingClientRect(),f=Math.min(1,Math.max(0,(e.clientX-r.left-PADL)/(r.width-PADL-PADR)));
 CH.forEach(function(o){if(o!==c)unpick(o)});
 c.sel=Math.min(d.end-1,d.end-86400+f*86400);draw(c,d);
}
// A mouse hovers; a finger or pen taps and slides, and the tooltip stays until a tap elsewhere or a page scroll
function watch(c){
 var on=function(k,f){c.cv.addEventListener(k,f)},move=function(e){select(c,e)};
 on('pointerdown',move);on('pointermove',move);
 on('pointerleave',function(e){if(e.pointerType==='mouse')unpick(c)});
 on('pointercancel',function(){unpick(c)});
}
// tip:begin
// The slot (power point or hour) that holds time t; null outside the 24 hours on screen. Missing values are null.
function pick(c,d,t){
 var src=c.bars?d.hours:d.power;if(!src)return null;
 var step=c.bars?3600:src.step,i=Math.floor((t-src.start)/step),a=src.start+i*step;
 if(a+step<=d.end-86400||a>=d.end)return null;
 return {t0:a,t1:a+step,v:c.s.map(function(s){var v=(d[s[0]]||[])[i];return v===undefined?null:v})};
}
function tipText(c,d,s){
 var none=s.v.every(function(v){return v===null});
 if(!c.bars){
  var v=s.v[0];
  return hhmm((s.t0+s.t1)/2)+'\n'+(none?'no data':sg(v,2)+' kW'+(v>0?' delivery':v<0?' return delivery':''));
 }
 var head=hhmm(s.t0)+'-'+(s.t1>d.end?'now':hhmm(s.t1));
 if(none)return head+'\nno data';
 return head+['delivery','return delivery'].map(function(k,i){var v=s.v[i];return '\n'+(v===null?'-':sg(v,3)+' kWh')+' '+k}).join('');
}
// tip:end
function hhmm(u){var t=new Date((u+tzShift*60)*1000);return ('0'+t.getUTCHours()).slice(-2)+':'+('0'+t.getUTCMinutes()).slice(-2)}
function prep(d){
 var a=d.power_consumption||[],b=d.power_production||[],l=a.length-1;
 d.p_now=l<0||a[l]===null||b[l]===null||b[l]===undefined?[]:[Math.round((a[l]-b[l])*1e3)/1e3];
 var p=d.power,q=d.hours;
 d.p_net=p?p.net:[];
 d.p_times=d.p_net.map(function(v,i){return p.start+p.step*(i+0.5)});
 d.h_delivery=q?q.delivery:[];
 d.h_ret_neg=q?q.return_delivery.map(function(v){return v===null?null:-v}):[];
 d.h_times=d.h_delivery.map(function(v,i){return q.start+3600*i});
 // Both charts show the same 24 hours: up to the kit time, else up to the newest data
 d.end=d.time_synced&&d.unix?d.unix:Math.max(p?p.start+p.step*d.p_net.length:0,q?q.start+3600*d.h_delivery.length:0);
}
function draw(c,d){
 var cv=c.cv,dpr=window.devicePixelRatio||1,w=cv.clientWidth,h=cv.clientHeight;
 c.tip.classList.add('hide');
 cv.width=w*dpr;cv.height=h*dpr;
 var g=cv.getContext('2d'),cs=getComputedStyle(document.body);
 g.scale(dpr,dpr);g.clearRect(0,0,w,h);
 var lo=0,hi=0,n=0,any=0;
 c.s.forEach(function(s){
  var a=d[s[0]]||[];n=Math.max(n,a.length);
  a.forEach(function(v){if(v===null)return;any=1;if(v<lo)lo=v;if(v>hi)hi=v});
 });
 c.v.forEach(function(k,i){
  var a=d[k[0]]||[],l=a.length?a[a.length-1]:null;
  c.vb[i].textContent=l===null?'':sg(l)+' '+k[1];
 });
 var m=getComputedStyle(document.documentElement),C=function(k){return m.getPropertyValue(k)};
 g.font='11px system-ui,sans-serif';g.textBaseline='middle';
 if(!any){g.fillStyle=C('--mut');g.fillText(c.bars?'No complete hour yet':'No data yet',8,h/2);return}
 if(hi===lo)hi=1;
 var padL=PADL,padR=PADR,padT=8,padB=22,pw=w-padL-padR,ph=h-padT-padB;
 var ys=function(v){return padT+ph*(1-(v-lo)/(hi-lo))},y0=ys(0),dp=hi-lo<10?2:0;
 g.strokeStyle=C('--line');g.fillStyle=C('--mut');g.lineWidth=1;g.textAlign='left';
 [hi,lo].forEach(function(v){
  if(!v)return;
  var y=ys(v);g.beginPath();g.moveTo(padL,y);g.lineTo(w-padR,y);g.stroke();
  g.fillText(sg(v,dp),2,y);
 });
 g.strokeStyle=C('--fg');g.lineWidth=2;
 g.beginPath();g.moveTo(padL,y0);g.lineTo(w-padR,y0);g.stroke();
 g.fillText('0',2,y0);g.lineWidth=1;
 var t0=d.end-86400,T=d[c.t],xs=function(t){return padL+pw*Math.min(1,Math.max(0,(t-t0)/86400))};
 // Time axis: whole local hours, the same in both charts
 var every=[1,2,3,4,6,12].filter(function(k){return pw*k/24>=44})[0]||12,lastX=-99;
 g.textAlign='center';g.strokeStyle=C('--line');g.fillStyle=C('--mut');
 for(var u=Math.ceil((t0+tzShift*60)/3600)*3600-tzShift*60;u<=d.end;u+=3600){
  if(((u+tzShift*60)/3600)%every)continue;
  var x=xs(u);if(x-lastX<40||x<padL+14||x>w-padR-14)continue;
  g.fillText(hhmm(u),x,h-8);lastX=x;
  g.beginPath();g.moveTo(x,padT+ph);g.lineTo(x,padT+ph+3);g.stroke();
 }
 g.textAlign='left';
 // Selected slot: a band behind the bars, or a line through the power point
 var sel=c.sel===null?null:pick(c,d,c.sel),mx=0;
 if(!sel)c.sel=null;
 else{
  mx=xs((sel.t0+sel.t1)/2);
  g.globalAlpha=c.bars?0.25:1;g.fillStyle=g.strokeStyle=C('--mut');
  if(c.bars)g.fillRect(xs(sel.t0),padT,xs(sel.t1)-xs(sel.t0),ph);
  else{g.beginPath();g.moveTo(mx,padT);g.lineTo(mx,padT+ph);g.stroke()}
  g.globalAlpha=1;
  var tip=c.tip;tip.textContent=tipText(c,d,sel);tip.classList.remove('hide');
  var tw=tip.offsetWidth,left=mx+10+tw>w?mx-10-tw:mx+10;
  tip.style.left=Math.max(0,Math.min(w-tw,left))+'px';
 }
 if(c.bars){
  var gap=pw/24*0.1;
  c.s.forEach(function(s){
   g.fillStyle=C(s[1]);
   d[s[0]].forEach(function(v,j){
    if(v===null||T[j]+3600<=t0)return;
    var x1=xs(T[j]),x2=xs(T[j]+3600);
    if(T[j]>t0)x1+=gap;
    if(T[j]+3600<d.end)x2-=gap;
    if(x2<=x1)return;
    var y=ys(v);g.fillRect(x1,Math.min(y,y0),Math.max(1,x2-x1),Math.max(1,Math.abs(y0-y)));
   });
  });
  return;
 }
 var a=d[c.s[0][0]],seg=function(x1,y1,x2,y2,pos){
  g.strokeStyle=C(pos?'--c1':'--c2');g.beginPath();g.moveTo(x1,y1);g.lineTo(x2,y2);g.stroke();
 };
 g.lineWidth=1.5;
 a.forEach(function(v,j){
  var p=a[j-1];if(!j||v===null||p===null||T[j]<t0)return;
  var x1=xs(T[j-1]),x2=xs(T[j]),y1=ys(p),y2=ys(v);
  if(p*v<0){
   var xc=x1+(x2-x1)*p/(p-v);
   seg(x1,y1,xc,y0,p>0);seg(xc,y0,x2,y2,v>0);
  }else seg(x1,y1,x2,y2,(v||p)>0||(!v&&!p));
 });
 if(sel&&sel.v[0]!==null){g.fillStyle=C(sel.v[0]<0?'--c2':'--c1');g.beginPath();g.arc(mx,ys(sel.v[0]),4,0,2*Math.PI);g.fill()}
}
var lastData=null;
var DT=[['power_consumption','Delivery power','kW'],['power_production','Return delivery power','kW'],
 ['energy_consumption1','Delivery, tariff 1','kWh'],['energy_consumption2','Delivery, tariff 2','kWh'],
 ['energy_production1','Return delivery, tariff 1','kWh'],['energy_production2','Return delivery, tariff 2','kWh']];
function row(tb,k,v,u){
 var tr=document.createElement('tr'),a=document.createElement('th'),b=document.createElement('td');
 a.textContent=k;b.textContent=v+(u&&v!=='-'?' '+u:'');b.className='num';
 tr.appendChild(a);tr.appendChild(b);tb.appendChild(tr);
}
var REPO='https://github.com/AvansETI/p1-meter-v3/releases';
function notesUrl(v,ch){
 if(!v||v==='-')return '';
 if(ch==='beta')return REPO;
 return /^[0-9]{4}\.[0-9]{1,2}\.[0-9]+$/.test(v)?REPO+'/tag/'+v:REPO+'/latest';
}
function showData(d){
 var tb=$('dtab').tBodies[0];tb.textContent='';
 DT.forEach(function(r){var a=d[r[0]];row(tb,r[1],a&&a.length?a[a.length-1]:'-',r[2])});
 var seen=!!(d.power_consumption&&d.power_consumption.length),dv=d.DSMRVersion,dt=d.DSMRTimestamp;
 var none=seen?'not reported by the meter':'-';
 row(tb,'DSMR version',dv&&dv!=='-'?'DSMR '+(dv.length===2?dv.charAt(0)+'.'+dv.charAt(1):dv):none,'');
 row(tb,'DSMR timestamp',dt&&dt!=='-'?dt:none,'');
 row(tb,'Firmware',(d.firmware_version||'-')+(d.ota&&d.ota.channel?' ('+d.ota.channel+' channel)':''),'');
 row(tb,'Kit time',d.timestamp?d.timestamp.replace('T',' '):'not synchronised','');
}
var lastLog=null;
function dlLog(){
 if(!lastLog)return;
 var a=document.createElement('a'),u=URL.createObjectURL(new Blob([JSON.stringify(lastLog,null,1)],{type:'application/json'}));
 a.href=u;a.download='kit-log.json';document.body.appendChild(a);a.click();document.body.removeChild(a);
 setTimeout(function(){URL.revokeObjectURL(u)},1000);
}
function logs(){
 fetch('/logging?level='+encodeURIComponent($('llevel').value),{cache:'no-store'}).then(function(r){return r.json()}).then(function(j){
  lastLog=j;
  var tb=$('ltab').tBodies[0];tb.textContent='';
  var e=(j.entries||[]).slice().reverse();
  e.forEach(function(x){
   var tr=document.createElement('tr'),t=document.createElement('td'),l=document.createElement('td'),m=document.createElement('td');
   t.textContent=x.timestamp?x.timestamp.replace('T',' ').replace(/[+-]\d\d:\d\d$/,''):'+'+Math.round(x.uptime_ms/1000)+' s';
   l.textContent=x.level;l.className='lv lv-'+x.level;m.textContent=x.message;
   tr.appendChild(t);tr.appendChild(l);tr.appendChild(m);tb.appendChild(tr);
  });
  txt('lcap',e.length+' of '+j.total+' events'+(j.dropped?', '+j.dropped+' older ones were dropped':''));
 }).catch(function(){});
}
var curTab='dashboard';
function showTab(name){
 if(!/^(dashboard|status|data|logging|settings)$/.test(name))name='dashboard';
 curTab=name;
 ['dashboard','status','data','logging','settings'].forEach(function(t){$('tab-'+t).hidden=(t!==name)});
 Array.prototype.forEach.call(document.querySelectorAll('#tabs button'),function(b){b.classList.toggle('on',b.dataset.tab===name)});
 if(name==='dashboard'&&lastData)CH.forEach(function(c){draw(c,lastData)});
 if(name==='data'&&lastData)showData(lastData);
 if(name==='logging')logs();
 if(name==='settings')showSettings();
}
function data(){
 fetch('/data',{cache:'no-store'}).then(function(r){return r.json()}).then(function(d){
  lastData=d;prep(d);
  if(d.time_synced&&d.unix){
   var m=/([+-])(\d\d):(\d\d)$/.exec(d.timestamp||'');
   tzShift=m?(m[1]==='-'?-1:1)*(parseInt(m[2],10)*60+parseInt(m[3],10)):0;
   clockBase=d.unix;clockAt=Date.now();
  }else clockBase=null;
  if(curTab==='dashboard')CH.forEach(function(c){draw(c,d)});
  if(curTab==='data')showData(d);
  showClock();
  p1Line();
 }).catch(function(){});
}

function msgOf(form){return form.querySelector('.msg')}
var scanWatch=false,fwSeen=null;
// Text for 'no update': on the beta channel a plain release as newest means there is no newer beta
function upToDate(o){if(o.channel==='beta'&&!/b[0-9]+$/.test(o.latest))return 'No new beta available; '+o.latest+' (release) is the newest in the beta channel, you are up to date';
 return o.latest+' is the newest in the '+o.channel+' channel, you are up to date'}
// A green message disappears after 60 s; every new message (also a progress update) restarts the timer
function setMsg(el,t,ok){el.textContent=t;el.className='msg '+(ok?'ok':'err');var n=el._n=(el._n||0)+1;
 if(ok&&t)setTimeout(function(){if(el._n===n){el.textContent='';el.className='msg'}},60000)}
// Status poll with a timeout: right after a restart a connection can hang, which would stop the polling for good
function fetchT(url,ms){var c=new AbortController(),id=setTimeout(function(){c.abort()},ms);return fetch(url,{cache:'no-store',signal:c.signal}).then(function(r){clearTimeout(id);return r},function(e){clearTimeout(id);throw e})}
function result(el,r,okText){
 if(r.ok){setMsg(el,okText||'Saved.',true);return true}
 var t=r.error||'Failed';
 if(r.retry_after)t+=' (retry in '+r.retry_after+' s)';
 setMsg(el,t,false);return false;
}
// dirty:begin
// Save buttons are only enabled when the form differs from the stored state (#112)
var DIRTY=['fWifi','fTx','fMqtt','fP1','fLog','fTcp','fNet','fUpd'],base={};
function snap(f){return [].map.call(f.querySelectorAll('input,select'),function(e){return e.disabled?'':e.type==='checkbox'?(e.checked?'1':'0'):e.value}).join('\u0001')}
function isDirty(b,c){return b!==c}
function subBtn(f){return f.querySelector('button[type=submit]')}
function refreshDirty(f){if(DIRTY.indexOf(f.id)<0)return;subBtn(f).disabled=!isDirty(base[f.id],snap(f))}
function rebase(){DIRTY.forEach(function(id){var f=$(id);base[id]=snap(f);subBtn(f).disabled=true})}
['input','change','focusout'].forEach(function(ev){document.addEventListener(ev,function(e){var f=e.target.closest&&e.target.closest('form');if(f)refreshDirty(f)})});
// dirty:end
function post(form,url,body,okText,after){
 var el=msgOf(form),dirty=DIRTY.indexOf(form.id)>=0,btn=dirty?subBtn(form):null;
 setMsg(el,'Saving...',true);if(btn)btn.disabled=true;
 return api('POST',url,body).then(function(r){
  if(result(el,r,okText)){
   if(after)after(r);
   if(dirty){base[form.id]=snap(form);btn.disabled=true}
  }else if(dirty)refreshDirty(form);
 }).catch(function(){setMsg(el,'No connection to the meter.',false);if(dirty)refreshDirty(form)});
}

function showSettings(){
 var locked=sess.password_set&&!sess.logged_in;
 $('loginbox').classList.toggle('hide',!locked);
 $('settings').classList.toggle('hide',locked);
 $('logout').classList.toggle('hide',!sess.password_set);
 $('curbox').classList.toggle('hide',!sess.password_set);
 $('prem').classList.toggle('hide',!sess.password_set);
 txt('pset',sess.password_set?'Change password':'Set password');
 $('warn').classList.toggle('hide',sess.password_set);
 if(!locked)loadSettings();
}
function loadSettings(){
 api('GET','/api/settings').then(function(s){
  if(!s.mqtt)return;
  $('wssid').value=s.wifi.ssid;
  $('mhost').value=s.mqtt.host;$('mport').value=s.mqtt.port;$('muser').value=s.mqtt.user;
  $('mtls').checked=!!s.mqtt.tls;$('mfb').checked=s.mqtt.tls_fallback!==false;$('mplain').value=s.mqtt.plain_port||1883;
  $('mtlsw').classList.toggle('hide',!s.mqtt.tls);
  txt('mpwnote',s.mqtt.password.set?'A password is stored; leave empty to keep it.':'No password stored.');
  $('mqos').value=s.mqtt.qos===0?'0':'1';
  var m2=s.mqtt2||{host:'',port:0,user:'',password:{set:false}};
  $('m2host').value=m2.host;$('m2port').value=m2.host?m2.port:'';$('m2user').value=m2.user;
  $('m2tls').checked=m2.host?!!m2.tls:true;$('m2fb').checked=m2.tls_fallback!==false;$('m2plain').value=m2.plain_port||1883;
  $('m2tlsw').classList.toggle('hide',!$('m2tls').checked);
  txt('m2pwnote',m2.host?(m2.password.set?'A password is stored; leave empty to keep it.':'No password stored.'):'');
  $('pbaud').value=String(s.p1.baud);
  $('llevelset').value=s.log?s.log.level:'warning';
  $('txa').checked=!s.wifi||s.wifi.tx_adapt!==false;
  txMan=String(s.wifi&&s.wifi.tx_manual_dbm||11);txShow();
  $('tport').value=s.tcp.port;$('dns1').value=s.dns.primary;$('dns2').value=s.dns.secondary;
  $('nname').value=s.net.name;netUrl();$('nmode').value=s.net.mode;$('nip').value=s.net.ip;$('nmask').value=s.net.mask;$('ngw').value=s.net.gateway;netMode();
  $('uen').checked=s.updates.enabled;$('uch').value=s.updates.channel;$('betaw').hidden=$('uch').value!='beta';
  rebase();
 }).catch(function(){});
}

var lockTimer=0;
function lockCountdown(n){
 clearInterval(lockTimer);
 var b=$('lbtn');
 if(n<=0){b.disabled=false;b.textContent='Log in';return}
 b.disabled=true;b.textContent='Retry in '+n+' s';
 lockTimer=setInterval(function(){
  n--;
  if(n<=0){clearInterval(lockTimer);b.disabled=false;b.textContent='Log in'}
  else b.textContent='Retry in '+n+' s';
 },1000);
}

function init(){
 rebase();
 buildCharts();
 $('copy').onclick=function(){
  var t=$('sig').textContent,b=$('copy');
  var done=function(){b.textContent='Copied';setTimeout(function(){b.textContent='Copy'},1500)};
  if(navigator.clipboard&&window.isSecureContext){navigator.clipboard.writeText(t).then(done)}
  else{var a=document.createElement('textarea');a.value=t;document.body.appendChild(a);a.select();try{document.execCommand('copy');done()}catch(e){}document.body.removeChild(a)}
 };
 $('mre').onclick=function(){
  var el=$('mremsg'),b=$('mre');b.disabled=true;setMsg(el,'Reconnecting...',true);
  api('POST','/api/mqtt/reconnect').then(function(r){
   setMsg(el,r.ok?'Connecting again. The table shows the result.':(r.error||'Not possible'),!!r.ok);
   setTimeout(function(){b.disabled=false;status()},r.ok?3000:0);
  }).catch(function(){b.disabled=false;setMsg(el,'No connection to the meter.',false)});
 };
 $('chk').onclick=function(){
  var el=$('chkmsg'),b=$('chk');setMsg(el,'Checking...',true);
  fetch('/api/status',{cache:'no-store'}).then(function(r){return r.json()}).then(function(s0){
   var before=s0.ota.last_check;
   return api('POST','/update/check').then(function(r){
    if(!r.ok){setMsg(el,r.error||r.message||'Not possible',false);return}
    setMsg(el,'Checking the '+s0.ota.channel+' channel...',true);b.disabled=true;
    var tries=0;
    (function poll(){
     fetch('/api/status',{cache:'no-store'}).then(function(r){return r.json()}).then(function(s){
      var o=s.ota;
      if(o.last_check!==before&&!o.busy){
       b.disabled=false;status();
       if(/^failed/.test(o.state))setMsg(el,'Check failed: '+o.state.replace(/^failed: ?/,'')+'.',false);
       else if(!o.latest)setMsg(el,'Checked: '+o.state+'.',false);
       else if(o.available&&o.back_from_beta)setMsg(el,'Check succeeded: '+o.latest+' is available (back from beta '+s.firmware+'). Use the button to go back.',true);
       else if(o.available)setMsg(el,'Check succeeded: '+o.latest+' is available in the '+o.channel+' channel.',true);
       else setMsg(el,'Check succeeded: '+upToDate(o)+'.',true);
      }else if(++tries>=12){
       b.disabled=false;status();
       setMsg(el,'No result yet. The kit keeps trying; see the Logging tab.',false);
      }else setTimeout(poll,1500);
     }).catch(function(){if(++tries>=12){b.disabled=false;setMsg(el,'No connection to the meter.',false)}else setTimeout(poll,1500)});
    })();
   });
  }).catch(function(){b.disabled=false;setMsg(el,'No connection to the meter.',false)});
 };
 $('upd').onclick=function(){
  var el=$('chkmsg');
  var ver=$('upd').textContent.replace(/^(Install|Go back to) /,'');
  if(!confirm($('upd').dataset.back?ver+' is an older version than the beta this kit runs ('+$('fw').textContent+'). Go back to it now? The kit restarts when the download is done.':'Install '+ver+' now? The kit restarts when the download is done.'))return;
  setMsg(el,'Starting the update...',true);
  var b=$('upd'),was=$('fw').textContent;
  api('POST','/update/install').then(function(r){
   if(!r.ok){setMsg(el,r.error||r.message||'Not possible',false);return}
   b.disabled=true;$('chk').disabled=true;
   var tries=0,seenBusy=false,done=false; // done: the download is (almost) complete, a restart follows
   (function poll(){
    fetchT('/api/status',5000).then(function(r){return r.json()}).then(function(s){
     var o=s.ota;
     if(s.firmware!==was){
      $('chk').disabled=false;status();
      setMsg(el,'Updated: the kit now runs '+s.firmware+'.',true);return;
     }
     if(/^failed/.test(o.state)){$('chk').disabled=false;status();setMsg(el,'Update failed: '+o.state.replace(/^failed: ?/,'')+'.',false);return}
     if(o.busy)seenBusy=true;
     done=/verifying|reboot|downloading (9\d|100)%/.test(o.state);
     setMsg(el,'Updating: '+o.state+'...',true);
     if(++tries>=150){$('chk').disabled=false;setMsg(el,'The update is not finished; see the Logging tab.',false)}
     else setTimeout(poll,2000);
    }).catch(function(){
     // The kit restarts after the download; before that it can be too busy to answer
     setMsg(el,done?'The kit is restarting...':'Waiting for the kit...',true);
     if(++tries>=150){$('chk').disabled=false;setMsg(el,'The kit did not come back; check its power and WiFi.',false)}
     else setTimeout(poll,2000);
    });
   })();
  }).catch(function(){setMsg(el,'No connection to the meter.',false)});
 };
 $('scan').onclick=function(){
  var el=$('scanmsg');setMsg(el,'Searching...',true);
  api('POST','/api/p1/scan').then(function(r){
   if(!r.ok){setMsg(el,r.error||r.message||'Not possible',false);return}
   scanWatch=true;$('scan').disabled=true;
   var poll=function(){if(!scanWatch)return;status();setTimeout(poll,2000)};setTimeout(poll,1500);
  }).catch(function(){setMsg(el,'No connection to the meter.',false)});
 };
 $('restart').onclick=function(){
  if(!confirm('Restart the kit? Meter data is not sent for about half a minute.'))return;
  var el=$('restartmsg'),b=$('restart');b.disabled=true;setMsg(el,'Restarting...',true);
  api('POST','/api/restart').then(function(r){
   if(!r.ok){b.disabled=false;setMsg(el,r.error||'Not possible',false);return}
   var tries=0;
   (function poll(){
    setTimeout(function(){
     fetch('/api/status',{cache:'no-store'}).then(function(r){if(!r.ok)throw 0;return r.json()}).then(function(s){
      if(s.uptime_s<15||++tries>=3){b.disabled=false;status();setMsg(el,'The kit has restarted.',true)}else poll();
     }).catch(function(){if(++tries>=30){b.disabled=false;setMsg(el,'The kit did not come back. Check the power and WiFi.',false)}else poll()});
    },2000);
   })();
  }).catch(function(){b.disabled=false;setMsg(el,'No connection to the meter.',false)});
 };
 $('tsyncnow').onclick=function(){
  var el=$('tsyncmsg'),b=$('tsyncnow');setMsg(el,'Requesting...',true);
  fetch('/api/status',{cache:'no-store'}).then(function(r){return r.json()}).then(function(s0){
   var before=s0.time.last_sync;
   return api('POST','/api/time/sync').then(function(r){
    if(!r.ok){setMsg(el,r.error||r.message||'Not possible',false);return}
    setMsg(el,'Synchronising...',true);b.disabled=true;
    var tries=0;
    (function poll(){
     fetch('/api/status',{cache:'no-store'}).then(function(r){return r.json()}).then(function(s){
      var t=s.time;
      if(t.last_sync&&t.last_sync!==before){
       b.disabled=false;status();
       setMsg(el,'Time synchronised at '+t.last_sync.replace('T',' ')+' (offset '+t.last_offset_ms+' ms).',true);
      }else if(++tries>=12){
       b.disabled=false;status();
       setMsg(el,'Synchronisation not confirmed yet: no NTP answer within 20 s. The kit keeps trying; see the Logging tab.',false);
      }else setTimeout(poll,1700);
     }).catch(function(){if(++tries>=12){b.disabled=false;setMsg(el,'No connection to the meter.',false)}else setTimeout(poll,1700)});
    })();
   });
  }).catch(function(){b.disabled=false;setMsg(el,'No connection to the meter.',false)});
 };
 $('fLogin').onsubmit=function(e){
  e.preventDefault();var el=$('lmsg');setMsg(el,'',true);
  api('POST','/api/login',{password:$('lpw').value}).then(function(r){
   if(r.ok){$('lpw').value='';return getSession()}
   result(el,r);
   if(r.retry_after)lockCountdown(r.retry_after);
  }).catch(function(){setMsg(el,'No connection to the meter.',false)});
 };
 $('logout').onclick=function(){
  api('POST','/api/logout').then(function(){return getSession()});
 };
 // Names of networks come from outside: textContent only
 function scanList(nets){
  var l=$('wlist');l.textContent='';
  nets.forEach(function(n){
   var b=document.createElement('button'),name=document.createElement('span'),sig=document.createElement('span');
   b.type='button';b.className='sec';name.textContent=n.ssid;
   sig.textContent=(n.secure?'\uD83D\uDD12 ':'')+(n.rssi>=-55?'\u2582\u2584\u2586\u2588':n.rssi>=-67?'\u2582\u2584\u2586':n.rssi>=-75?'\u2582\u2584':'\u2582');
   sig.title=n.rssi+' dBm';
   b.appendChild(name);b.appendChild(sig);
   b.onclick=function(){$('wssid').value=n.ssid;$('wpw').value='';l.textContent='';refreshDirty($('fWifi'));(n.secure?$('wpw'):subBtn($('fWifi'))).focus()};
   l.appendChild(b);
  });
 }
 $('wscan').onclick=function(){
  var btn=this,el=msgOf($('fWifi')),tries=0;
  function end(t,ok){btn.disabled=false;setMsg(el,t,ok)}
  function lost(){end('No connection to the meter.',false)}
  function poll(){
   api('GET','/api/wifi/scan').then(function(r){
    if(r.networks){scanList(r.networks);end(r.networks.length?'':'No networks found.',!!r.networks.length)}
    else if(r.busy&&++tries<20)setTimeout(poll,1000);
    else end(r.error||'The scan took too long.',false);
   }).catch(function(){if(++tries<20)setTimeout(poll,1000);else lost()});
  }
  btn.disabled=true;$('wlist').textContent='';setMsg(el,'Scanning...',true);
  api('POST','/api/wifi/scan').then(function(r){if(r.ok)setTimeout(poll,1000);else{btn.disabled=false;result(el,r)}}).catch(lost);
 };
 $('fWifi').onsubmit=function(e){
  e.preventDefault();
  post(this,'/api/settings/wifi',{ssid:$('wssid').value,password:$('wpw').value},'Applying. The kit tries the new network for up to 20 s and goes back to the old one if that fails. Reconnect at http://'+((lastStatus&&lastStatus.name)||'p1-meter')+'.local or the new IP address; the result is shown under Status.',function(){$('wpw').value=''});
 };
 $('mtls').onchange=function(){tlsToggle(this.checked,$('mport'),$('mtlsw'))};
 $('m2tls').onchange=function(){tlsToggle(this.checked,$('m2port'),$('m2tlsw'))};
 function mqttBody(sec){
  var b={host:$('mhost').value,port:parseInt($('mport').value,10),tls:$('mtls').checked,tls_fallback:$('mfb').checked,plain_port:parseInt($('mplain').value,10),user:$('muser').value,password:$('mpw').value,qos:parseInt($('mqos').value,10)};
  b.secondary=sec?{host:$('m2host').value,port:parseInt($('m2port').value,10),tls:$('m2tls').checked,tls_fallback:$('m2fb').checked,plain_port:parseInt($('m2plain').value,10),user:$('m2user').value,password:$('m2pw').value}:null;
  return b;
 }
 $('fMqtt').onsubmit=function(e){
  e.preventDefault();
  post(this,'/api/settings/mqtt',mqttBody(true),'Saved.',function(){$('mpw').value='';$('m2pw').value='';loadSettings()});
 };
 $('m2rem').onclick=function(){
  post($('fMqtt'),'/api/settings/mqtt',mqttBody(false),'Secondary server removed.',function(){$('mpw').value='';$('m2pw').value='';loadSettings()});
 };
 $('fTx').onsubmit=function(e){
  e.preventDefault();
  post(this,'/api/settings/txpower',{adapt:$('txa').checked,level_dbm:+txMan},'Saved. Applies immediately.',status);
 };
 $('fP1').onsubmit=function(e){
  e.preventDefault();
  post(this,'/api/settings/p1',{baud:parseInt($('pbaud').value,10)},'Saved.',status);
 };
 $('fLog').onsubmit=function(e){
  e.preventDefault();
  post(this,'/api/settings/log',{level:$('llevelset').value},'Saved. Applies immediately.',status);
 };
 $('fTcp').onsubmit=function(e){
  e.preventDefault();
  post(this,'/api/settings/tcp',{port:parseInt($('tport').value,10)},'Saved. Clients of the old port were disconnected.',status);
 };
 $('fNet').onsubmit=function(e){
  e.preventDefault();
  post(this,'/api/settings/network',{name:$('nname').value,mode:$('nmode').value,ip:$('nip').value,mask:$('nmask').value,gateway:$('ngw').value,dns1:$('dns1').value,dns2:$('dns2').value},'Saved.',function(r){
   if(r.renamed){if(lastStatus)lastStatus.name=r.name;$('nname').value=r.name;netUrl();setMsg(msgOf($('fNet')),'Saved. The kit is now at http://'+r.name+'.local',true)}
   if(r.trial){netSince=Date.now();netShow(120,r.ip,false)}else status()});
 };
 $('fUpd').onsubmit=function(e){
  e.preventDefault();
  post(this,'/api/settings/updates',{enabled:$('uen').checked,channel:$('uch').value},'Saved.',status);
 };
 function pwDone(r){
  ['pcur','pnew','pnew2'].forEach(function(i){$(i).value=''});
  if(r.csrf)csrf=r.csrf;
  getSession().then(status);
 }
 $('fPw').onsubmit=function(e){
  e.preventDefault();
  if($('pnew').value!==$('pnew2').value){setMsg(msgOf(this),'The new passwords differ.',false);return}
  var b={'new':$('pnew').value};
  if(sess.password_set)b.current=$('pcur').value;
  post(this,'/api/password',b,'Password saved.',pwDone);
 };
 $('prem').onclick=function(){
  if(!confirm('Remove the password? Anyone on the network can then change the settings.'))return;
  post($('fPw'),'/api/password',{current:$('pcur').value,remove:true},'Password removed.',pwDone);
 };
 Array.prototype.forEach.call(document.querySelectorAll('#tabs button'),function(b){
  b.onclick=function(){location.hash=b.dataset.tab==='dashboard'?'':b.dataset.tab;showTab(b.dataset.tab)};
 });
 window.addEventListener('hashchange',function(){showTab(location.hash.replace('#',''))});
 $('llevel').onchange=logs;$('lrefresh').onclick=logs;$('ldown').onclick=dlLog;
 setInterval(function(){if(curTab==='logging')logs()},5000);
 getSession().then(status);
 data();
 showTab(location.hash.replace('#',''));
 setInterval(status,5000);
 setInterval(data,10000);
 setInterval(showClock,1000);
 setInterval(showNext,1000);
 window.addEventListener('resize',function(){if(lastData&&curTab==='dashboard')CH.forEach(function(c){draw(c,lastData)})});
}
init();
})();
</script>
</body>
</html>
)WEBUI";

#endif
