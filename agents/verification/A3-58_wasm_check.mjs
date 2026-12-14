// A3-58: WASM smoke check через CDP (headless Chrome).
//  - консоль: [world]/[sim]/[dynres] stderr-строки, никаких JS-ошибок;
//  - HUD: перехват загрузки HUD-текстуры (512x256) и декод 5x7 шрифта -
//    проверяем "GATE n/N": N = route_count маршрута (30), а не 100;
//  - скриншот страницы для отчёта.
import { readFileSync, writeFileSync } from 'node:fs';

const CDP = 'http://127.0.0.1:9222';
const URL = 'http://127.0.0.1:8765/index.html';
const WAIT_MS = Number(process.env.WAIT_MS || 15000);
const OUT_PNG = process.env.OUT_PNG || 'a3_58_wasm_route.png';
const HUDSRC = process.env.HUDSRC || 'src/render/hud.cpp';

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// ── шрифт 5x7 из hud.cpp ──────────────────────────────────────────────
const font = {};
for (const m of readFileSync(HUDSRC, 'utf8').matchAll(/G\((\w+),([^)]+)\);/g)) {
  const name = m[1];
  const vals = m[2].split(',').map((s) => Number(s.trim()));
  if (vals.length !== 7 || vals.some((v) => Number.isNaN(v))) continue;
  let ch = null;
  if (/^g\d$/.test(name)) ch = name[1];
  else if (/^g[A-Z]$/.test(name)) ch = name[1];
  else ch = { gMinus: '-', gDot: '.', gColon: ':', gPct: '%', gPlus: '+',
              gSlash: '/', gUp: '^', gLeft: '<', gRight: '>' }[name];
  if (ch != null) font[ch] = vals;
}
const reverse = new Map();
reverse.set('00'.repeat(7), ' ');
for (const [ch, rows] of Object.entries(font))
  reverse.set(rows.map((v) => v.toString(16).padStart(2, '0')).join(''), ch);

// ── CDP-соединение ────────────────────────────────────────────────────
const targets = await (await fetch(`${CDP}/json`)).json();
const page = targets.find((t) => t.type === 'page');
if (!page) throw new Error('no page target');
const ws = new WebSocket(page.webSocketDebuggerUrl);
await new Promise((res, rej) => { ws.onopen = res; ws.onerror = rej; });
let seq = 0;
const pending = new Map();
const events = [];
ws.onmessage = (m) => {
  const msg = JSON.parse(m.data);
  if (msg.id && pending.has(msg.id)) { pending.get(msg.id)(msg); pending.delete(msg.id); }
  else if (msg.method) events.push(msg);
};
const send = (method, params = {}) => {
  const id = ++seq;
  ws.send(JSON.stringify({ id, method, params }));
  return new Promise((res) => pending.set(id, res));
};

await send('Runtime.enable');
await send('Page.enable');

// Перехват HUD-текстуры: рисуем HUD в 512x256 canvas и грузим его в GL каждый
// кадр; копируем пиксели в window.__hud до отправки в GPU.
await send('Page.addScriptToEvaluateOnNewDocument', {
  source: `
    window.__hud = null;
    (function () {
      function hook(proto) {
        if (!proto) return;
        const sub = proto.texSubImage2D;
        if (sub) proto.texSubImage2D = function () {
          const a = arguments;
          if (a[4] === 512 && a[5] === 256 && a[8] && a[8].length >= 512 * 256 * 4)
            window.__hud = new Uint8Array(a[8].buffer.slice(a[8].byteOffset, a[8].byteOffset + 512 * 256 * 4));
          return sub.apply(this, a);
        };
        const img = proto.texImage2D;
        if (img) proto.texImage2D = function () {
          const a = arguments;
          if (a[3] === 512 && a[4] === 256 && a[8] && a[8].length >= 512 * 256 * 4)
            window.__hud = new Uint8Array(a[8].buffer.slice(a[8].byteOffset, a[8].byteOffset + 512 * 256 * 4));
          return img.apply(this, a);
        };
      }
      hook(window.WebGLRenderingContext && WebGLRenderingContext.prototype);
      hook(window.WebGL2RenderingContext && WebGL2RenderingContext.prototype);
    })();
  `,
});

await send('Page.navigate', { url: URL });
await sleep(WAIT_MS);

// ── HUD: декод строки GATE (canvas 300,18, шаг 6 px) ─────────────────
const decode = await send('Runtime.evaluate', {
  awaitPromise: true,
  returnByValue: true,
  expression: `
    (() => {
      const hud = window.__hud;
      if (!hud) return { error: 'HUD texture not captured' };
      const REV = new Map(${JSON.stringify([...reverse])});
      const cell = (cx, cy) => {
        const rows = [];
        for (let row = 0; row < 7; ++row) {
          let bits = '';
          for (let col = 0; col < 5; ++col) {
            const i = ((cy + row) * 512 + (cx + col)) * 4;
            bits += hud[i + 3] ? '1' : '0';
          }
          rows.push(parseInt(bits, 2).toString(16).padStart(2, '0'));
        }
        return rows.join('');
      };
      const text = (cy, n) => {
        let s = '';
        for (let i = 0; i < n; ++i) {
          const key = cell(300 + i * 6, cy);
          s += REV.has(key) ? REV.get(key) : '?';
        }
        return s.trimEnd();
      };
      return { gate: text(18, 20), lap: text(6, 20) };
    })()
  `,
});

// ── консоль и ошибки ─────────────────────────────────────────────────
const consoleLines = [];
const jsErrors = [];
for (const ev of events) {
  if (ev.method === 'Runtime.consoleAPICalled') {
    const line = ev.params.args.map((a) => a.value ?? a.description ?? '').join(' ');
    consoleLines.push(`${ev.params.type}: ${line}`);
    if (ev.params.type === 'error' && !/^\[[a-z]+\]/.test(line))
      jsErrors.push(line);
  } else if (ev.method === 'Runtime.exceptionThrown') {
    jsErrors.push(ev.params.exceptionDetails.text + ' ' +
                  (ev.params.exceptionDetails.exception?.description || ''));
  }
}
const routeLine = consoleLines.find((l) => /route \d+/.test(l)) || '(нет строки route)';

// ── скриншот ────────────────────────────────────────────────────────
const shot = await send('Page.captureScreenshot', { format: 'png' });
writeFileSync(OUT_PNG, Buffer.from(shot.result.data, 'base64'));

console.log('HUD GATE :', decode.result?.result?.value?.gate ?? decode.result?.result?.value);
console.log('HUD LAP  :', decode.result?.result?.value?.lap);
console.log('WORLD    :', routeLine);
console.log('JS ERRORS:', jsErrors.length ? jsErrors : 'нет');
console.log('CONSOLE  :', consoleLines.length, 'строк; stress errors:', consoleLines.filter((l) => l.startsWith('error:')).length);
console.log('SCREENSHOT:', OUT_PNG);
ws.close();
