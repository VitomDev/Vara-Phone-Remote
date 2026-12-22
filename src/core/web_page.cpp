#include "core/web_page.h"

namespace vara {

namespace {

// Split in parts: MSVC limits a single string literal to about 16 KB.
constexpr const char* kPageParts[] = {
R"VARA(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, maximum-scale=1, user-scalable=no, viewport-fit=cover">
<meta name="color-scheme" content="light dark">
<meta name="referrer" content="no-referrer">
<meta name="apple-mobile-web-app-capable" content="yes">
<meta name="mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-title" content="Vara">
<meta name="apple-mobile-web-app-status-bar-style" content="default">
<link rel="apple-touch-icon" href="/apple-touch-icon.png">
<title>Vara — Phone Remote</title>
<style>
:root {
  --bg: #f5f4f2; --card: #ffffff; --text: #1d1b19; --muted: #6f6a65; --line: #e6e2dd;
  --accent: #e8591f; --accent-text: #ffffff; --soft: #fbe9df; --key: #efece8; --key-down: #ddd8d2;
  --bad: #c0392b; --ok: #1e8e3e;
}
@media (prefers-color-scheme: dark) {
  :root {
    --bg: #151413; --card: #1f1d1b; --text: #f2efec; --muted: #a29b94; --line: #2f2c29;
    --accent: #ff8a4c; --accent-text: #2a1206; --soft: #3a2519; --key: #2a2724; --key-down: #3a3632;
    --bad: #ff7b6b; --ok: #5fd07c;
  }
}
* { box-sizing: border-box; -webkit-tap-highlight-color: transparent; }
html, body { height: 100%; }
body {
  margin: 0; background: var(--bg); color: var(--text); overflow: hidden;
  font: 16px/1.4 -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, "Helvetica Neue", Arial, sans-serif;
  -webkit-text-size-adjust: 100%; -webkit-user-select: none; user-select: none; -webkit-touch-callout: none;
  display: flex; flex-direction: column; height: 100dvh;
  padding: max(10px, env(safe-area-inset-top)) 14px 0;
}
header { display: flex; align-items: center; gap: 10px; flex: none; padding: 2px 2px 10px; }
.logo { width: 38px; height: 38px; border-radius: 10px; flex: none;
        background: linear-gradient(135deg, #ff9a3c, #e8453c); display: grid; place-items: center; }
.logo svg { width: 26px; height: 26px; }
h1 { font-size: 19px; margin: 0; line-height: 1.15; }
.sub { font-size: 13px; color: var(--muted); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
.dot { width: 9px; height: 9px; border-radius: 5px; background: var(--muted); flex: none; margin-left: auto; }
.dot.ok { background: var(--ok); } .dot.bad { background: var(--bad); }
header > div:nth-child(2) { min-width: 0; }
main { flex: 1; min-height: 0; position: relative; }
.view { position: absolute; inset: 0; display: none; flex-direction: column; gap: 10px; }
.view.on { display: flex; }
#v-keys { overflow-y: auto; -webkit-overflow-scrolling: touch; padding-bottom: 12px; }
nav { flex: none; display: flex; gap: 6px; padding: 10px 0 max(10px, env(safe-area-inset-bottom)); }
nav button { flex: 1; border: 0; background: none; color: var(--muted); font: inherit; font-size: 12px; font-weight: 600;
             display: flex; flex-direction: column; align-items: center; gap: 3px; padding: 6px 0; border-radius: 12px; }
nav button svg { width: 24px; height: 24px; }
nav button.on { color: var(--accent); background: var(--soft); }
button { -webkit-appearance: none; appearance: none; font: inherit; color: inherit; cursor: pointer; touch-action: manipulation; }
.k { border: 0; border-radius: 14px; background: var(--key); color: var(--text); font-weight: 600; font-size: 15px;
     min-height: 52px; padding: 6px 8px; display: flex; align-items: center; justify-content: center; gap: 6px; }
.k svg { width: 22px; height: 22px; flex: none; }
.k.down, .k:active { background: var(--key-down); }
.k.primary { background: var(--accent); color: var(--accent-text); }
.k.primary.down { filter: brightness(.9); }
.card { background: var(--card); border: 1px solid var(--line); border-radius: 18px; padding: 12px; display: flex; flex-direction: column; gap: 8px; }
.card h2 { font-size: 13px; text-transform: uppercase; letter-spacing: .04em; color: var(--muted); margin: 2px 4px 2px; }
.grid { display: grid; gap: 8px; }
.g2 { grid-template-columns: repeat(2, 1fr); } .g3 { grid-template-columns: repeat(3, 1fr); } .g4 { grid-template-columns: repeat(4, 1fr); }
.hint { color: var(--muted); font-size: 13px; margin: 0; }
.row { display: flex; gap: 8px; }
.row > * { flex: 1; }
.seg { display: flex; background: var(--key); border-radius: 14px; padding: 4px; gap: 4px; }
.seg button { flex: 1; border: 0; background: none; border-radius: 10px; padding: 9px 4px; font-weight: 600; font-size: 14px; color: var(--muted); }
.seg button.on { background: var(--card); color: var(--text); box-shadow: 0 1px 2px rgba(0,0,0,.15); }
/* Pointer */
#start { flex: 1; display: flex; flex-direction: column; align-items: center; justify-content: center; gap: 14px; text-align: center; padding: 0 10px; }
#start svg.big { width: 92px; height: 92px; color: var(--accent); }
#start h2 { margin: 0; font-size: 21px; }
#start p { margin: 0; color: var(--muted); }
.cta { border: 0; border-radius: 16px; background: var(--accent); color: var(--accent-text); font-weight: 700; font-size: 18px;
       padding: 16px 28px; min-width: 220px; }
#aim { flex: 1; min-height: 0; display: none; flex-direction: column; gap: 10px; }
#calib { flex: 1; display: none; flex-direction: column; align-items: center; justify-content: center; gap: 14px; text-align: center; padding: 0 10px; }
#calib.on { display: flex; }
#calib svg.screen { width: 70%; max-width: 260px; color: var(--muted); }
#calibDot { fill: var(--accent); transition: cx .3s, cy .3s; }
#calib .step { font-size: 13px; font-weight: 700; color: var(--accent); letter-spacing: .04em; text-transform: uppercase; }
#calib h2 { margin: 0; font-size: 21px; }
#calib p { margin: 0; color: var(--muted); min-height: 3em; }
#aim.on { display: flex; }
#aimMain { flex: 1; min-height: 0; display: flex; gap: 10px; }
#btnA { flex: 1; border: 0; border-radius: 28px; background: var(--accent); color: var(--accent-text);
        display: flex; flex-direction: column; align-items: center; justify-content: center; gap: 4px; touch-action: none; }
#btnA b { font-size: 64px; line-height: 1; }
#btnA span { font-size: 13px; opacity: .85; font-weight: 600; }
#btnA.down { filter: brightness(.88); }
.strip { width: 64px; flex: none; border-radius: 22px; background: var(--key); display: flex; flex-direction: column;
         align-items: center; justify-content: space-between; padding: 14px 0; color: var(--muted); touch-action: none; }
.strip svg { width: 22px; height: 22px; }
.strip .lines { flex: 1; width: 100%; margin: 10px 0;
  background: repeating-linear-gradient(to bottom, transparent 0 13px, var(--line) 13px 15px); background-size: 60% 100%;
  background-repeat: no-repeat; background-position: center; }
#btnB { font-size: 20px; }
details { background: var(--card); border: 1px solid var(--line); border-radius: 14px; padding: 4px 12px; }
summary { font-size: 14px; font-weight: 600; color: var(--muted); padding: 8px 0; list-style: none; }
summary::-webkit-details-marker { display: none; }
label.line { display: flex; justify-content: space-between; align-items: center; gap: 12px; padding: 8px 0; font-size: 15px; }
input[type=range] { width: 100%; accent-color: var(--accent); margin: 4px 0 8px; }
.switch { -webkit-appearance: none; appearance: none; flex: none; width: 46px; height: 28px; border-radius: 14px;
          background: var(--key-down); position: relative; margin: 0; }
.switch::after { content: ""; position: absolute; top: 3px; left: 3px; width: 22px; height: 22px; border-radius: 11px;
                 background: #fff; box-shadow: 0 1px 2px rgba(0,0,0,.3); transition: left .15s; }
.switch:checked { background: var(--accent); }
.switch:checked::after { left: 21px; }
/* Touchpad */
#pad { flex: 1; min-height: 0; border-radius: 24px; background: var(--card); border: 1px solid var(--line); touch-action: none;
       display: flex; align-items: flex-end; justify-content: center; padding: 14px; position: relative; overflow: hidden; }
#pad p { margin: 0; color: var(--muted); font-size: 13px; text-align: center; pointer-events: none; }
#pad.dragging { border-color: var(--accent); }
#pad .touch { position: absolute; width: 56px; height: 56px; margin: -28px 0 0 -28px; border-radius: 28px;
              background: var(--accent); opacity: .18; pointer-events: none; }
/* Keys */
textarea { width: 100%; min-height: 76px; resize: none; border-radius: 12px; border: 1px solid var(--line); background: var(--bg);
           color: var(--text); font: inherit; padding: 10px 12px; -webkit-user-select: text; user-select: text; }
textarea:focus { outline: 2px solid var(--accent); outline-offset: -1px; }
.dpad { display: grid; grid-template-columns: repeat(3, 1fr); gap: 8px; }
.dpad .k { min-height: 58px; }
#powerCard.hidden { display: none; }
.danger { color: var(--bad); }
/* Overlay */
#overlay { position: fixed; inset: 0; background: var(--bg); display: none; flex-direction: column; align-items: center;
           justify-content: center; gap: 14px; text-align: center; padding: 24px; z-index: 5; }
#overlay.on { display: flex; }
#overlay h2 { margin: 0; font-size: 21px; }
#overlay p { margin: 0; color: var(--muted); max-width: 340px; }
.spinner { width: 42px; height: 42px; border-radius: 21px; border: 4px solid var(--key-down); border-top-color: var(--accent);
           animation: spin 0.9s linear infinite; }
@keyframes spin { to { transform: rotate(360deg); } }
#toast { position: fixed; left: 50%; bottom: calc(86px + env(safe-area-inset-bottom)); transform: translateX(-50%);
         background: var(--text); color: var(--bg); padding: 9px 16px; border-radius: 12px; font-size: 14px; font-weight: 600;
         opacity: 0; transition: opacity .2s; pointer-events: none; z-index: 6; max-width: 90vw; text-align: center; }
#toast.on { opacity: .92; }
</style>
</head>
)VARA",
R"VARA(<body>
<header>
  <div class="logo"><svg viewBox="0 0 32 32" fill="#fff"><path d="M9 7.5v17.2l4.6-4.4 3.3 7 2.9-1.3-3.3-6.9h6.4z" stroke="#fff" stroke-width="1.4" stroke-linejoin="round"/>
    <path d="M19.5 5.2a7.5 7.5 0 0 1 7.3 7.3M19.6 1.6a11 11 0 0 1 10.8 10.8" fill="none" stroke="#fff" stroke-width="2.2" stroke-linecap="round"/></svg></div>
  <div><h1>Vara</h1><div class="sub" id="sub">Connecting…</div></div>
  <div class="dot" id="dot"></div>
</header>

<main>
  <section class="view on" id="v-point">
    <div id="start">
      <svg class="big" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round">
        <rect x="7" y="9" width="10" height="13" rx="2"/><path d="M12 6V2M8.5 4.5 12 1l3.5 3.5"/><circle cx="12" cy="18.5" r=".6" fill="currentColor"/></svg>
      <h2>Point at the screen</h2>
      <p id="startText">Hold the phone like a remote, top edge towards the PC's screen. Turn it to move the pointer.</p>
      <button class="cta" id="startBtn" type="button">Start pointer</button>
    </div>
    <div id="calib">
      <svg class="screen" viewBox="0 0 160 100"><rect x="4" y="4" width="152" height="92" rx="8" fill="none" stroke="currentColor" stroke-width="4"/>
        <circle id="calibDot" cx="80" cy="50" r="9"/></svg>
      <div class="step" id="calibStep">1 of 5</div>
      <h2 id="calibTitle">Point at the center</h2>
      <p id="calibText"></p>
      <button class="cta" id="calibNext" type="button">Next</button>
      <button class="k" id="calibSkip" type="button" style="min-width:140px;min-height:44px">Cancel</button>
    </div>
    <div id="aim">
      <div class="row">
        <button class="k" id="center" type="button"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><circle cx="12" cy="12" r="7"/><circle cx="12" cy="12" r="1.5" fill="currentColor"/><path d="M12 1v4M12 19v4M1 12h4M19 12h4"/></svg>Center</button>
        <div class="seg" id="laser" style="flex:1.5">
          <button type="button" data-m="off" class="on">Cursor</button><button type="button" data-m="dot">Laser</button><button type="button" data-m="spot">Spot</button>
        </div>
      </div>
      <div id="aimMain">
        <button id="btnA" type="button"><b>A</b><span>Click · hold to drag</span></button>
        <div class="strip" id="aimScroll"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="m6 15 6-6 6 6"/></svg><div class="lines"></div><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="m6 9 6 6 6-6"/></svg></div>
      </div>
      <div class="row">
        <button class="k" data-key="left" type="button" aria-label="Previous"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round"><path d="m15 5-7 7 7 7"/></svg></button>
        <button class="k" id="btnB" type="button" style="flex:1.6">B · Right click</button>
        <button class="k" data-key="right" type="button" aria-label="Next"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round"><path d="m9 5 7 7-7 7"/></svg></button>
      </div>
      <details>
        <summary>Pointer settings</summary>
        <label class="line" for="speed">Reach <b id="speedVal">100 %</b></label>
        <input id="speed" type="range" min="30" max="300" step="10" value="100">
        <label class="line">Swap left and right<input class="switch" type="checkbox" id="invX"></label>
        <label class="line">Swap up and down<input class="switch" type="checkbox" id="invY"></label>
        <label class="line">Move only while touching A<input class="switch" type="checkbox" id="hold"></label>
        <button class="k" id="recalibrate" type="button" style="width:100%;margin:4px 0 10px">Calibrate again</button>
      </details>
    </div>
  </section>

  <section class="view" id="v-pad">
    <div id="pad"><p>Move with one finger · tap to click · tap, then touch and hold to drag<br>Two fingers: scroll, or tap for right click</p></div>
    <div class="row">
      <button class="k" data-btn="l" type="button">Left click</button>
      <button class="k" data-btn="r" type="button">Right click</button>
    </div>
    <div class="grid g4">
      <button class="k" data-key="esc" type="button">Esc</button>
      <button class="k" id="switcher" type="button">Alt+Tab</button>
      <button class="k" data-key="win" type="button" aria-label="Start"><svg viewBox="0 0 24 24" fill="currentColor"><path d="M3 3h8.5v8.5H3zM12.5 3H21v8.5h-8.5zM3 12.5h8.5V21H3zM12.5 12.5H21V21h-8.5z"/></svg></button>
      <button class="k" data-key="enter" type="button">Enter</button>
    </div>
  </section>

  <section class="view" id="v-keys">
    <div class="card">
      <h2>Type</h2>
      <textarea id="typing" placeholder="Type here: it goes straight to the PC" autocomplete="off" autocapitalize="off" spellcheck="false"></textarea>
      <div class="grid g3">
        <button class="k" data-key="back" data-repeat="1" type="button" aria-label="Backspace"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linejoin="round" stroke-linecap="round"><path d="M21 5H8l-6 7 6 7h13z"/><path d="m11 9 6 6M17 9l-6 6"/></svg></button>
        <button class="k" data-key="space" type="button">Space</button>
        <button class="k" data-key="enter" type="button">Enter</button>
      </div>
      <button class="k" id="clearTyping" type="button" style="min-height:40px;font-size:14px">Clear this box (the PC keeps the text)</button>
    </div>

    <div class="card">
      <h2>Navigate</h2>
      <div class="dpad">
        <button class="k" data-key="esc" type="button">Back</button>
        <button class="k" data-key="up" data-repeat="1" type="button" aria-label="Up"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round"><path d="m5 15 7-7 7 7"/></svg></button>
        <button class="k" data-key="tab" type="button">Tab</button>
        <button class="k" data-key="left" data-repeat="1" type="button" aria-label="Left"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round"><path d="m15 5-7 7 7 7"/></svg></button>
        <button class="k primary" data-key="enter" type="button">OK</button>
        <button class="k" data-key="right" data-repeat="1" type="button" aria-label="Right"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round"><path d="m9 5 7 7-7 7"/></svg></button>
        <button class="k" data-key="f11" type="button">Full screen</button>
        <button class="k" data-key="down" data-repeat="1" type="button" aria-label="Down"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round"><path d="m5 9 7 7 7-7"/></svg></button>
        <button class="k" data-key="f5" type="button">F5</button>
      </div>
      <div class="grid g3">
        <button class="k" data-key="win+d" type="button">Desktop</button>
        <button class="k" data-key="browserback" type="button">Page back</button>
        <button class="k" data-key="alt+f4" data-confirm="Close the window in front on the PC?" type="button">Close</button>
      </div>
    </div>

    <div class="card">
      <h2>Media</h2>
      <div class="grid g3">
        <button class="k" data-key="prev" type="button" aria-label="Previous track"><svg viewBox="0 0 24 24" fill="currentColor"><path d="M6 5h2v14H6zM20 5.5v13L9.5 12z"/></svg></button>
        <button class="k primary" data-key="playpause" type="button" aria-label="Play or pause"><svg viewBox="0 0 24 24" fill="currentColor"><path d="M4 5v14l9-7zM15 5h2.5v14H15zM19.5 5H22v14h-2.5z"/></svg></button>
        <button class="k" data-key="next" type="button" aria-label="Next track"><svg viewBox="0 0 24 24" fill="currentColor"><path d="M16 5h2v14h-2zM4 5.5v13L14.5 12z"/></svg></button>
        <button class="k" data-key="voldown" data-repeat="1" type="button" aria-label="Volume down"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linejoin="round" stroke-linecap="round"><path d="M4 9h4l5-4v14l-5-4H4zM17 12h4"/></svg></button>
        <button class="k" data-key="mute" type="button" aria-label="Mute"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linejoin="round" stroke-linecap="round"><path d="M4 9h4l5-4v14l-5-4H4zM17 9l5 6M22 9l-5 6"/></svg></button>
        <button class="k" data-key="volup" data-repeat="1" type="button" aria-label="Volume up"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linejoin="round" stroke-linecap="round"><path d="M4 9h4l5-4v14l-5-4H4zM17 12h4M19 10v4"/></svg></button>
      </div>
    </div>

    <div class="card" id="powerCard">
      <h2>This PC</h2>
      <div class="grid g3">
        <button class="k" data-power="lock" type="button">Lock</button>
        <button class="k" data-power="screenoff" type="button">Screen off</button>
        <button class="k" data-power="sleep" data-confirm="Put the PC to sleep?" type="button">Sleep</button>
      </div>
      <div class="grid g2">
        <button class="k" data-power="restart" data-confirm="Restart the PC now? Unsaved work may be lost." type="button">Restart</button>
        <button class="k danger" data-power="shutdown" data-confirm="Shut down the PC now? Unsaved work may be lost." type="button">Shut down</button>
      </div>
    </div>
    <p class="hint" style="padding:0 6px">Programs running as administrator, and the Windows lock screen, don't take input from Vara.</p>
  </section>
</main>
)VARA",
R"VARA(
<nav>
  <button type="button" data-view="v-point" class="on"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><rect x="7" y="9" width="10" height="13" rx="2"/><path d="M12 6V2M9 4.5 12 1.5l3 3"/></svg>Pointer</button>
  <button type="button" data-view="v-pad"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linejoin="round"><rect x="3" y="4" width="18" height="16" rx="3"/><path d="M3 15h18M12 15v5"/></svg>Touchpad</button>
  <button type="button" data-view="v-keys"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><rect x="2" y="6" width="20" height="13" rx="2"/><path d="M6 10h.01M10 10h.01M14 10h.01M18 10h.01M8 15h8"/></svg>Keys</button>
</nav>

<div id="overlay" class="on">
  <div class="spinner" id="ovSpin"></div>
  <h2 id="ovTitle">Connecting…</h2>
  <p id="ovText">Looking for Vara on your PC.</p>
</div>
<div id="toast"></div>

<script>
"use strict";
const $ = (id) => document.getElementById(id);
const params = new URLSearchParams(location.search);
const token = params.get('t') || '';
const store = {
  get(k, d) { try { const v = localStorage.getItem('vara.' + k); return v === null ? d : v; } catch (e) { return d; } },
  set(k, v) { try { localStorage.setItem('vara.' + k, String(v)); } catch (e) {} }
};
const randomId = () => Array.from(crypto.getRandomValues(new Uint8Array(16)), (b) => b.toString(16).padStart(2, '0')).join('');
let deviceId = store.get('device', '');
if (!/^[0-9a-f]{32}$/.test(deviceId)) {
  deviceId = randomId();
  store.set('device', deviceId);
}

const buzz = (ms) => { try { if (navigator.vibrate) navigator.vibrate(ms || 8); } catch (e) {} };
let toastTimer = 0;
function toast(text) {
  const t = $('toast');
  t.textContent = text;
  t.classList.add('on');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => t.classList.remove('on'), 2200);
}

// --- Connection -----------------------------------------------------------
let ws = null, ready = false, postMode = false, failures = 0, everOpened = false;
let postQueue = [], postBusy = false, lastPost = 0, pcName = '';
// The PC runs each post of this page once, even if the browser sends it again
// by itself. `run` tells Vara on the PC from the one before it restarted.
const pageId = randomId();
let postNumber = 0, postAgain = null, run = '';

function overlay(spin, title, text) {
  $('overlay').classList.toggle('on', !!title);
  if (!title) return;
  $('ovSpin').style.display = spin ? '' : 'none';
  $('ovTitle').textContent = title;
  $('ovText').textContent = text;
}

function setState(msg) {
  if (msg.t === 'ack') { typedOnPc([[msg.n, msg.c]]); return; }
  if (msg.pc) pcName = msg.pc;
  if (msg.t === 'hello') {
    const back = !ready || (run && msg.run !== run);
    run = msg.run;
    ready = true;
    failures = 0;
    overlay(false, '');
    $('sub').textContent = pcName ? 'Connected to ' + pcName : 'Connected';
    $('dot').className = 'dot ok';
    $('powerCard').classList.toggle('hidden', !msg.power);
    if (back) {
      // Letting go of a button may have been lost with the old connection.
      altHeld = false;
      sendRaw({ t: 'x' });
      syncTyping();
    }
  } else if (msg.t === 'wait') {
    ready = false;
    overlay(true, 'Allow this phone on the PC', 'Vara is asking on ' + (pcName || 'the PC') + ' whether this phone may control it. Choose Allow there; you only need to do it once.');
  } else if (msg.t === 'denied') {
    ready = false;
    overlay(false, 'Not allowed', 'The PC refused this phone. Ask its owner to allow it, wait a minute and reload this page.');
    if (ws) { try { ws.close(); } catch (e) {} }
    stopped = true;
  }
}
let stopped = false;

function connect() {
  if (stopped) return;
  if (!token) {
    overlay(false, 'Scan the code again', 'This page needs the link from the QR code in Vara on your PC.');
    return;
  }
  if (postMode) { postFlush(); return; }
  const proto = location.protocol === 'https:' ? 'wss://' : 'ws://';
  let opened = false;
  try {
    ws = new WebSocket(proto + location.host + '/ws?t=' + encodeURIComponent(token) + '&d=' + deviceId);
  } catch (e) { ws = null; onClosed(false); return; }
  ws.onopen = () => { opened = true; everOpened = true; };
  ws.onmessage = (event) => { try { setState(JSON.parse(event.data)); } catch (e) {} };
  ws.onclose = () => { ws = null; typingUnsure(typingSent.keys()); onClosed(opened); };
}

function onClosed(opened) {
  ready = false;
  if (stopped) return;
  $('dot').className = 'dot bad';
  $('sub').textContent = 'Reconnecting…';
  if (!opened) failures++;
  if (opened || failures < 2) { setTimeout(connect, opened ? 300 : 1000); return; }
  // Can't open a WebSocket: is the link wrong, the PC away, or only
  // WebSockets refused?
  fetch('/api/ping?t=' + encodeURIComponent(token), { cache: 'no-store' }).then((r) => {
    if (r.status === 403) {
      stopped = true;
      overlay(false, 'This link has changed', 'Scan the new QR code in Vara on your PC.');
    } else if (!everOpened) {
      postMode = true;
      connect();
    } else {
      overlay(true, 'Reconnecting…', 'Vara on ' + (pcName || 'your PC') + ' is not answering.');
      setTimeout(connect, 2000);
    }
  }).catch(() => {
    overlay(true, 'Reconnecting…', 'Can\'t reach ' + (pcName || 'your PC') + '. Is it on, with Vara running, on the same Wi-Fi?');
    setTimeout(connect, 2000);
  });
}

function postFlush() {
  if (postBusy || stopped) return;
  postBusy = true;
  lastPost = Date.now();
  let batch = postAgain;
  postAgain = null;
  if (!batch) {
    // The PC takes 16 KB at a time, and a character is up to 3 bytes.
    let count = 0, size = 0;
    while (count < postQueue.length && (!count || size + postQueue[count].json.length < 5000)) size += postQueue[count++].json.length + 1;
    batch = { items: postQueue.splice(0, count), number: ++postNumber };
  }
  const body = batch.items.map((item) => item.json).join('\n');
  const numbers = batch.items.map((item) => item.n).filter((n) => n);
  fetch('/api/in?t=' + encodeURIComponent(token) + '&d=' + deviceId + '&p=' + pageId + '&n=' + batch.number + '&r=' + run,
    { method: 'POST', body: body, cache: 'no-store', keepalive: true })
    .then((r) => { if (r.status === 403) throw new Error('link'); return r.json(); })
    .then((msg) => {
      postBusy = false;
      typedOnPc(msg.done || []);
      typingUnsure(numbers);  // those without an answer
      setState(msg);
      if (postQueue.length) postFlush();
    })
    .catch((e) => {
      postBusy = false; ready = false;
      // It may have arrived or not. What was typed is sent again with the
      // same number, so the PC doesn't type it twice; clicks and moves are
      // stale by then. What was still waiting is typed from its box, and the
      // PC is told to let go of everything on the way back.
      if (numbers.length) postAgain = { items: batch.items.filter((item) => item.n), number: batch.number };
      postQueue.forEach((item) => typingSent.delete(item.n));
      postQueue = [];
      if (e && e.message === 'link') {
        stopped = true;
        overlay(false, 'This link has changed', 'Scan the new QR code in Vara on your PC.');
        return;
      }
      $('dot').className = 'dot bad';
      overlay(true, 'Reconnecting…', 'Can\'t reach ' + (pcName || 'your PC') + '.');
      setTimeout(postFlush, 1500);
    });
}

function send(obj) {
  flushMotion();
  sendRaw(obj);
}
// False when it can't be sent now.
function sendRaw(obj) {
  if (!ready) return false;
  const json = JSON.stringify(obj);
  if (postMode) { postQueue.push({ json, n: obj.n }); if (!postBusy) postFlush(); return true; }
  if (!ws || ws.readyState !== 1) return false;
  ws.send(json);
  return true;
}
setInterval(() => {
  if (postMode) { if (Date.now() - lastPost > 2500) postFlush(); }
  else if (ws && ws.readyState === 1) ws.send('{"t":"h"}');
}, 3000);
)VARA",
R"VARA(
// --- Motion, gathered and sent once per frame ------------------------------
// `point` is where the phone points: -1 to 1 from the screen's middle to its
// edges, sent only when it changed.
const acc = { mx: 0, my: 0, wx: 0, wy: 0, point: null };
const r3 = (v) => Math.round(v * 1000) / 1000;
function flushMotion() {
  if (acc.point) { sendRaw({ t: 'q', x: r3(acc.point[0]), y: r3(acc.point[1]) }); acc.point = null; }
  if (acc.mx || acc.my) { sendRaw({ t: 'm', x: r3(acc.mx), y: r3(acc.my) }); acc.mx = acc.my = 0; }
  if (Math.abs(acc.wx) >= 0.01 || Math.abs(acc.wy) >= 0.01) { sendRaw({ t: 'w', x: r3(acc.wx), y: r3(acc.wy) }); acc.wx = acc.wy = 0; }
}
(function frame() { flushMotion(); requestAnimationFrame(frame); })();

// --- Views ------------------------------------------------------------------
let view = 'v-point';
document.querySelectorAll('nav button').forEach((b) => b.addEventListener('click', () => {
  view = b.dataset.view;
  document.querySelectorAll('nav button').forEach((x) => x.classList.toggle('on', x === b));
  document.querySelectorAll('.view').forEach((v) => v.classList.toggle('on', v.id === view));
  store.set('view', view);
  if (view !== 'v-point') releaseA();
}));

// Buttons that press keys, mouse buttons and power actions.
const holds = [];
function holdable(el, down, up) {
  const start = (e) => { e.preventDefault(); el.classList.add('down'); buzz(); down(); };
  const end = (e) => { if (!el.classList.contains('down')) return; if (e) e.preventDefault(); el.classList.remove('down'); up(); };
  holds.push(end);
  el.addEventListener('pointerdown', start);
  el.addEventListener('pointerup', end);
  el.addEventListener('pointercancel', end);
  el.addEventListener('pointerleave', end);
  el.addEventListener('contextmenu', (e) => e.preventDefault());
}
document.querySelectorAll('[data-key]').forEach((el) => {
  let timer = 0;
  if (el.dataset.confirm) {
    el.addEventListener('click', () => { if (confirm(el.dataset.confirm)) send({ t: 'k', k: el.dataset.key }); });
    return;
  }
  const repeat = el.dataset.repeat;
  holdable(el, () => {
    send({ t: 'k', k: el.dataset.key });
    if (repeat) timer = setTimeout(function again() { send({ t: 'k', k: el.dataset.key }); timer = setTimeout(again, 110); }, 450);
  }, () => clearTimeout(timer));
});
document.querySelectorAll('[data-btn]').forEach((el) => {
  holdable(el, () => send({ t: 'c', k: el.dataset.btn, s: 'd' }), () => send({ t: 'c', k: el.dataset.btn, s: 'u' }));
});
document.querySelectorAll('[data-power]').forEach((el) => el.addEventListener('click', () => {
  if (el.dataset.confirm && !confirm(el.dataset.confirm)) return;
  send({ t: 'p', k: el.dataset.power });
  toast(el.textContent + ' sent');
}));

// Alt+Tab: the first tap opens the switcher, the next ones move along it,
// and it closes on the chosen window a moment after the last tap.
let altTimer = 0, altHeld = false;
$('switcher').addEventListener('click', () => {
  buzz();
  if (!altHeld) { send({ t: 'k', k: 'alt', s: 'd' }); altHeld = true; }
  send({ t: 'k', k: 'tab' });
  clearTimeout(altTimer);
  altTimer = setTimeout(() => { send({ t: 'k', k: 'alt', s: 'u' }); altHeld = false; }, 1200);
});

)VARA",
R"VARA(
// --- Pointer (motion sensors) --------------------------------------------------
const D2R = Math.PI / 180;
let up = [0, 0, 1], sawOrientation = false, motionOn = false, lastMotion = 0, sawRotation = false, aDown = false;
let speed = Number(store.get('speed', '100')) || 100;
$('speed').value = speed; $('speedVal').textContent = speed + ' %';
$('speed').addEventListener('input', () => { speed = Number($('speed').value); $('speedVal').textContent = speed + ' %'; store.set('speed', speed); });
for (const id of ['invX', 'invY', 'hold']) {
  $(id).checked = store.get(id, '0') === '1';
  $(id).addEventListener('change', () => store.set(id, $(id).checked ? '1' : '0'));
}

const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const norm = (a) => Math.hypot(a[0], a[1], a[2]);
const unit = (a) => { const n = norm(a) || 1; return [a[0] / n, a[1] / n, a[2] / n]; };
const minus = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];

// What calibration learned about this phone, kept on it:
// - how the browser reports rotation: the phone's true rate about its axis i
//   is sign[i] * raw[pick[i]] * scale, with raw = [alpha, beta, gamma].
//   Browsers differ (WebKit on iPhone swaps axes, some report radians).
// - how far the user turns to reach each edge of the screen, in degrees
//   from the middle (left and top are negative).
// The default is the standard reporting and about 40 by 25 degrees.
let aim = { pick: [1, 2, 0], sign: [1, 1, 1], scale: 1, left: -20, right: 20, top: -12, bottom: 12 };
try {
  const saved = JSON.parse(store.get('aim', 'null'));
  if (saved && saved.pick && saved.sign && saved.scale > 0 && saved.left < 0 && saved.right > 0 && saved.top < 0 && saved.bottom > 0) aim = saved;
} catch (e) {}
const deviceRate = (raw) => [0, 1, 2].map((i) => aim.sign[i] * raw[aim.pick[i]] * aim.scale);

// Where the phone points now, in degrees from where it pointed at the middle.
let angle = [0, 0];

function onOrientation(e) {
  if (e.beta === null || e.gamma === null) return;
  sawOrientation = true;
  const b = e.beta * D2R, g = e.gamma * D2R;
  // The direction of "up" in the phone's own axes (x right, y top, z out
  // of the screen), from the standard angles every browser agrees on.
  up = [-Math.cos(b) * Math.sin(g), Math.sin(b), Math.cos(b) * Math.cos(g)];
}
// The horizontal axis across the phone: turning about it tilts the top
// edge up or down, however the phone is held.
function sideAxis() { return unit([up[2], 0, -up[0]]); }

// Degrees from the middle to -1..1 from the middle to the edges; each side
// has its own reach, as calibrated.
function toScreen(degrees, low, high) { return degrees < 0 ? -degrees / low : degrees / high; }

function onMotion(e) {
  const r = e.rotationRate;
  if (!r || r.alpha === null) return;
  sawRotation = true;
  const now = performance.now();
  const dt = Math.min(Math.max((now - lastMotion) / 1000, 0), 0.1);
  lastMotion = now;
  if (!dt || view !== 'v-point' || document.hidden) return;
  const raw = [r.alpha || 0, r.beta || 0, r.gamma || 0];
  if (calib) {
    for (let i = 0; i < 3; i++) calib.sum[i] += raw[i] * dt;
    return;
  }
  if (!ready || ($('hold').checked && !aDown)) return;
  // Turning about "up" moves left and right; tilting the top edge moves up
  // and down.
  const w = deviceRate(raw);
  const yaw = dot(w, up);
  const pitch = dot(w, sideAxis());
  // A soft dead zone hides the sensor's noise but keeps slow aiming.
  const mag = Math.hypot(yaw, pitch);
  const k = mag < 0.6 ? 0 : mag < 3 ? (mag - 0.6) / 2.4 : 1;
  const s = speed / 100;
  angle[0] += -yaw * dt * k * s * ($('invX').checked ? -1 : 1);
  angle[1] += -pitch * dt * k * s * ($('invY').checked ? -1 : 1);
  // Off the screen, the pointer waits at the edge and the phone's angle is
  // still followed, so coming back lines up again. Only a phone turned far
  // away (put down, say) stops being followed; Center lines it up again.
  angle[0] = Math.max(aim.left * 3 - 30, Math.min(aim.right * 3 + 30, angle[0]));
  angle[1] = Math.max(aim.top * 3 - 30, Math.min(aim.bottom * 3 + 30, angle[1]));
  const x = Math.max(-1, Math.min(1, toScreen(angle[0], aim.left, aim.right)));
  const y = Math.max(-1, Math.min(1, toScreen(angle[1], aim.top, aim.bottom)));
  if (k > 0) acc.point = [x, y];
}

// Calibration, like a console's: point at the middle of the screen and at
// each edge, pressing Next each time. The turns between the points tell
// which raw reading is which axis (tilting up turns the phone about +side,
// turning right about -up, as gravity shows), and how far this user turns
// to reach each edge.
let calib = null;
const calibSteps = [
  ['center', 'Point at the center', 'Aim the top of the phone at the middle of the screen, then tap Next.', 80, 50],
  ['top', 'Point at the top edge', 'Tilt up until you aim at the top of the screen.', 80, 8],
  ['bottom', 'Point at the bottom edge', 'Now aim at the bottom of the screen.', 80, 92],
  ['left', 'Point at the left edge', 'Aim at the left side of the screen.', 8, 50],
  ['right', 'Point at the right edge', 'Last one: aim at the right side of the screen.', 152, 50],
];
function showCalibration() {
  const [, title, text, x, y] = calibSteps[calib.step];
  $('calibStep').textContent = (calib.step + 1) + ' of ' + calibSteps.length;
  $('calibTitle').textContent = title;
  $('calibText').textContent = calib.note || text;
  $('calibDot').setAttribute('cx', x);
  $('calibDot').setAttribute('cy', y);
}
function startCalibration(note) {
  releaseA();
  calib = { step: 0, sum: [0, 0, 0], at: {}, note: note || '' };
  $('aim').classList.remove('on');
  $('calib').classList.add('on');
  showCalibration();
}
function endCalibration(done) {
  calib = null;
  $('calib').classList.remove('on');
  $('aim').classList.add('on');
  if (done) {
    // The phone is aiming at the right edge now: start the pointer there.
    send({ t: 'r' });
    angle = [aim.right, 0];
    acc.point = [1, 0];
    toast('Pointer calibrated');
  }
}
// The signed axis assignment (of all 48) that best turns the raw readings
// of both turns into their true axes.
function bestAxes(rawA, trueA, rawB, trueB) {
  const a = unit(rawA), b = unit(rawB);
  let best = null, bestScore = -Infinity;
  for (const pick of [[0, 1, 2], [0, 2, 1], [1, 0, 2], [1, 2, 0], [2, 0, 1], [2, 1, 0]]) {
    for (let signs = 0; signs < 8; signs++) {
      const sign = [signs & 1 ? -1 : 1, signs & 2 ? -1 : 1, signs & 4 ? -1 : 1];
      let score = 0;
      for (let i = 0; i < 3; i++) score += sign[i] * (a[pick[i]] * trueA[i] + b[pick[i]] * trueB[i]);
      if (score > bestScore) { bestScore = score; best = { pick, sign }; }
    }
  }
  return best;
}
// From the five points: the axes, the unit, and each edge's angle.
function solveCalibration(at) {
  const c = at.center;
  const tilt = minus(at.top.sum, at.bottom.sum);
  const turn = minus(at.right.sum, at.left.sum);
  const upC = c.up, sideC = unit([upC[2], 0, -upC[0]]);
  const found = bestAxes(tilt, sideC, turn, upC.map((v) => -v));
  // Degrees or radians: gravity tells the real angle between top and bottom.
  let scale = 1;
  if (sawOrientation) {
    const real = Math.acos(Math.max(-1, Math.min(1, dot(at.top.up, at.bottom.up)))) / D2R;
    if (real > 2 && norm(tilt) > 0 && real / norm(tilt) > 10) scale = 180 / Math.PI;
  }
  const rate = (v) => [0, 1, 2].map((i) => found.sign[i] * v[found.pick[i]] * scale);
  const xOf = (p) => -dot(rate(minus(at[p].sum, c.sum)), upC);
  const yOf = (p) => -dot(rate(minus(at[p].sum, c.sum)), sideC);
  return { pick: found.pick, sign: found.sign, scale, left: xOf('left'), right: xOf('right'), top: yOf('top'), bottom: yOf('bottom') };
}
$('calibNext').addEventListener('click', () => {
  if (!calib) return;
  buzz(20);
  calib.at[calibSteps[calib.step][0]] = { sum: calib.sum.slice(), up: up.slice() };
  calib.note = '';
  if (++calib.step < calibSteps.length) { showCalibration(); return; }
  if (!sawRotation) { endCalibration(false); toast('No gyroscope found: use the Touchpad tab'); return; }
  const result = solveCalibration(calib.at);
  // Each edge must be on its own side of the middle, a few degrees away.
  if (!(result.left < -2 && result.right > 2 && result.top < -1.5 && result.bottom > 1.5)) {
    startCalibration('That didn\'t look right. Let\'s try again: aim at the middle of the screen, then tap Next.');
    return;
  }
  aim = result;
  store.set('aim', JSON.stringify(aim));
  // The manual switches start over from what calibration found.
  $('invX').checked = $('invY').checked = false;
  store.set('invX', '0');
  store.set('invY', '0');
  endCalibration(true);
});
$('calibSkip').addEventListener('click', () => endCalibration(false));
$('recalibrate').addEventListener('click', () => { $('aim').querySelector('details').open = false; startCalibration(); });

let wakeLock = null;
async function keepAwake() {
  try { if ('wakeLock' in navigator && !wakeLock && !document.hidden) { wakeLock = await navigator.wakeLock.request('screen'); wakeLock.addEventListener('release', () => { wakeLock = null; }); } } catch (e) {}
}
document.addEventListener('visibilitychange', () => {
  if (!document.hidden) keepAwake();
  else letGo();
});

async function startPointer() {
  if (!window.isSecureContext) {
    $('startText').textContent = 'The phone\'s motion sensors only work over a secure (https) link. Use the link from Vara\'s QR code.';
    return;
  }
  try {
    if (typeof DeviceMotionEvent !== 'undefined' && typeof DeviceMotionEvent.requestPermission === 'function') {
      const answer = await DeviceMotionEvent.requestPermission();
      if (answer !== 'granted') throw new Error('denied');
    }
    if (typeof DeviceOrientationEvent !== 'undefined' && typeof DeviceOrientationEvent.requestPermission === 'function') {
      await DeviceOrientationEvent.requestPermission().catch(() => {});
    }
  } catch (e) {
    $('startText').textContent = 'Motion access was refused. On iPhone, close this tab, open the link again and allow "Motion & Orientation Access".';
    return;
  }
  if (!motionOn) {
    window.addEventListener('deviceorientation', onOrientation);
    window.addEventListener('devicemotion', onMotion);
    motionOn = true;
  }
  lastMotion = performance.now();
  $('start').style.display = 'none';
  store.set('pointer', '1');
  if (store.get('aim', '') !== '') $('aim').classList.add('on');
  else startCalibration();
  keepAwake();
  setTimeout(() => { if (!sawRotation) toast('No gyroscope found: use the Touchpad tab'); }, 1500);
}
$('startBtn').addEventListener('click', startPointer);
// Android needs no permission: start right away if it was on before.
if (store.get('pointer', '0') === '1' && typeof DeviceMotionEvent !== 'undefined' &&
    typeof DeviceMotionEvent.requestPermission !== 'function' && window.isSecureContext) startPointer();

const btnA = $('btnA');
function releaseA() {
  if (!aDown) return;
  aDown = false;
  btnA.classList.remove('down');
  send({ t: 'c', k: 'l', s: 'u' });
}
// The page is leaving the screen: nothing may stay pressed on the PC.
function letGo() {
  releaseA();
  holds.forEach((end) => end());
  clearTimeout(tapTimer);
  clearTimeout(altTimer);
  pendingTap = dragging = altHeld = false;
  gesture = null;
  touches.clear();
  pad.classList.remove('dragging');
  pad.querySelectorAll('.touch').forEach((el) => el.remove());
  send({ t: 'x' });
}
btnA.addEventListener('pointerdown', (e) => { e.preventDefault(); aDown = true; btnA.classList.add('down'); buzz(12); send({ t: 'c', k: 'l', s: 'd' }); });
btnA.addEventListener('pointerup', (e) => { e.preventDefault(); releaseA(); });
btnA.addEventListener('pointercancel', releaseA);
btnA.addEventListener('contextmenu', (e) => e.preventDefault());
holdable($('btnB'), () => send({ t: 'c', k: 'r', s: 'd' }), () => send({ t: 'c', k: 'r', s: 'u' }));
// Center: the phone points at the middle again, and so does the pointer.
$('center').addEventListener('click', () => { buzz(); angle = [0, 0]; acc.point = null; send({ t: 'r' }); });
document.querySelectorAll('#laser button').forEach((b) => b.addEventListener('click', () => {
  document.querySelectorAll('#laser button').forEach((x) => x.classList.toggle('on', x === b));
  buzz();
  send({ t: 'l', k: b.dataset.m });
}));

// A strip to scroll with the thumb.
function scrollStrip(el) {
  let lastY = null;
  el.addEventListener('pointerdown', (e) => { e.preventDefault(); lastY = e.clientY; el.setPointerCapture(e.pointerId); });
  el.addEventListener('pointermove', (e) => {
    if (lastY === null) return;
    acc.wy += (lastY - e.clientY) / 28;
    lastY = e.clientY;
  });
  const end = () => { lastY = null; };
  el.addEventListener('pointerup', end);
  el.addEventListener('pointercancel', end);
}
scrollStrip($('aimScroll'));
)VARA",
R"VARA(
// --- Touchpad ----------------------------------------------------------------
const pad = $('pad');
const touches = new Map();
let gesture = null, tapTimer = 0, pendingTap = false, dragging = false;
function spot(id, x, y) {
  let el = pad.querySelector('[data-id="' + id + '"]');
  if (!el) { el = document.createElement('div'); el.className = 'touch'; el.dataset.id = id; pad.appendChild(el); }
  const box = pad.getBoundingClientRect();
  el.style.left = (x - box.left) + 'px';
  el.style.top = (y - box.top) + 'px';
}
function unspot(id) { const el = pad.querySelector('[data-id="' + id + '"]'); if (el) el.remove(); }

pad.addEventListener('touchstart', (e) => {
  e.preventDefault();
  for (const t of e.changedTouches) { touches.set(t.identifier, { x: t.clientX, y: t.clientY }); spot(t.identifier, t.clientX, t.clientY); }
  if (!gesture) gesture = { start: performance.now(), moved: 0, fingers: 0 };
  gesture.fingers = Math.max(gesture.fingers, touches.size);
  // Tap, then touch again quickly: hold the button and drag.
  if (touches.size === 1 && pendingTap) {
    clearTimeout(tapTimer);
    pendingTap = false;
    dragging = true;
    pad.classList.add('dragging');
    send({ t: 'c', k: 'l', s: 'd' });
  }
}, { passive: false });

pad.addEventListener('touchmove', (e) => {
  e.preventDefault();
  let dx = 0, dy = 0, n = 0;
  for (const t of e.changedTouches) {
    const last = touches.get(t.identifier);
    if (!last) continue;
    dx += t.clientX - last.x; dy += t.clientY - last.y; n++;
    last.x = t.clientX; last.y = t.clientY;
    spot(t.identifier, t.clientX, t.clientY);
  }
  if (!n || !gesture) return;
  gesture.moved += Math.hypot(dx, dy);
  if (touches.size >= 2) {
    // Two fingers scroll; the content follows the fingers.
    acc.wy += dy / n / 26;
    acc.wx += -dx / n / 26;
  } else {
    const dist = Math.hypot(dx, dy);
    const boost = 1 + Math.min(dist / 6, 2.5);  // faster swipes go further
    acc.mx += dx * boost;
    acc.my += dy * boost;
  }
}, { passive: false });

function touchEnd(e) {
  e.preventDefault();
  for (const t of e.changedTouches) { touches.delete(t.identifier); unspot(t.identifier); }
  if (touches.size || !gesture) return;
  const quick = performance.now() - gesture.start < 250 && gesture.moved < 10;
  const fingers = gesture.fingers;
  gesture = null;
  if (dragging) {
    dragging = false;
    pad.classList.remove('dragging');
    send({ t: 'c', k: 'l', s: 'u' });
    return;
  }
  if (!quick) return;
  if (fingers >= 2) { buzz(); send({ t: 'c', k: 'r' }); return; }
  // Wait a moment: a second touch turns the tap into a drag.
  pendingTap = true;
  tapTimer = setTimeout(() => { pendingTap = false; buzz(); send({ t: 'c', k: 'l' }); }, 220);
}
pad.addEventListener('touchend', touchEnd, { passive: false });
pad.addEventListener('touchcancel', touchEnd, { passive: false });

// --- Typing -------------------------------------------------------------------
// Whatever changes in the box is typed on the PC: added text is typed,
// removed text becomes backspaces. Works with any phone keyboard.
const typing = $('typing');
// Whole characters: an emoji is one, however many pieces it is made of, and
// takes one Backspace.
const wholeChar = /\p{RI}\p{RI}|\p{Emoji}(?:\p{EMod}|\uFE0F\u20E3?|[\u{E0020}-\u{E007F}]{1,8})?(?:\u200D\p{Emoji}(?:\p{EMod}|\uFE0F)?){0,8}|./gsu;
const chars = (text) => text.replace(/[\uD800-\uDFFF]/gu, '').match(wholeChar) || [];
const typeChunk = 500;  // UTF-16 units in one command; the PC takes up to 1000
let typed = [];         // the characters of the box that are on the PC
let unsure = 0;         // of those, the first ones that may not have arrived
let typingRound = 0;    // changes when the box is cleared
let typingNumber = 0;
let typingDone = false, typingRefused = false;  // since the last answer to all of it
const typingSent = new Map();  // by number, what the PC hasn't answered yet

// `apply` gets how much of it was done, once the PC says so.
function sendTyping(obj, size, apply) {
  obj.n = ++typingNumber;
  typingSent.set(obj.n, { round: typingRound, size, apply });
  if (sendRaw(obj)) return true;
  typingSent.delete(obj.n);
  return false;
}
// Makes the PC's text match the box. Only what the PC says it typed counts as
// typed; without a connection, it is sent when the connection is back.
function syncTyping() {
  if (!ready || typingSent.size) return;
  const now = chars(typing.value);
  let same = 0;
  while (same < typed.length && same < now.length && typed[same] === now[same]) same++;
  if (same === typed.length && same === now.length) return;
  // Never erase what may not be there: it would delete other text.
  const keep = Math.max(same, unsure);
  for (let i = typed.length; i > keep; i--) {
    if (!sendTyping({ t: 'k', k: 'back' }, 1, (count) => { if (count) typed.pop(); })) return;
  }
  if (keep > same) {
    if (typingSent.size) return;  // comes back here with the answer
    typed.length = unsure = same;
  }
  for (let start = same; start < now.length;) {
    let end = start, size = 0;
    while (end < now.length && (end === start || size + now[end].length <= typeChunk)) size += now[end++].length;
    const part = now.slice(start, end);
    if (!sendTyping({ t: 's', s: part.join('') }, size, (count) => {
      for (const c of part) {
        if (count <= 0) break;
        typed.push(c.slice(0, count));  // a piece of a character doesn't match: it is typed again
        count -= c.length;
      }
    })) return;
    start = end;
  }
}
// The PC's answers: pairs of a number and how much of it was done.
function typedOnPc(answers) {
  let any = false;
  for (const [n, count] of answers) {
    const sent = typingSent.get(n);
    if (!sent) continue;
    any = typingSent.delete(n);
    if (sent.round === typingRound) sent.apply(count);
    if (count > 0) typingDone = true;
    if (count < sent.size) typingRefused = true;
  }
  if (!any || typingSent.size) return;
  const again = typingDone || !typingRefused;
  typingDone = typingRefused = false;
  if (again) { syncTyping(); return; }  // the rest, when it was too much at once
  // Not again until something changes: the PC may be locked for long.
  toast('The PC didn\'t take the last text');
}
// The connection was lost before the PC said whether it typed these.
function typingUnsure(numbers) {
  let any = false;
  for (const n of [...numbers]) {
    const sent = typingSent.get(n);
    if (!sent) continue;
    typingSent.delete(n);
    if (sent.round !== typingRound) continue;
    sent.apply(sent.size);
    any = true;
  }
  if (!any) return;
  unsure = typed.length;
  toast('Check the PC: the last text may be missing');
}
typing.addEventListener('input', () => { flushMotion(); syncTyping(); });
$('clearTyping').addEventListener('click', () => { typing.value = ''; typed = []; unsure = 0; typingRound++; typing.focus(); });

// --- Start ----------------------------------------------------------------------
const savedButton = document.querySelector('nav button[data-view="' + store.get('view', 'v-point') + '"]');
if (savedButton) savedButton.click();
document.addEventListener('pointerdown', keepAwake);
window.addEventListener('pagehide', letGo);
connect();
</script>
</body>
</html>
)VARA",
};

}  // namespace

const std::string& PageHtml() {
    static const std::string page = [] {
        std::string html;
        for (const char* part : kPageParts) html += part;
        return html;
    }();
    return page;
}

}  // namespace vara
