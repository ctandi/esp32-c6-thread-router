// SPDX-License-Identifier: MPL-2.0
// Small helpers. Text from the network (device names, Wi-Fi names) is only ever
// set as text, never as HTML.
'use strict';

function h(tag, props, ...children) {
  const el = tag.startsWith('svg:')
    ? document.createElementNS('http://www.w3.org/2000/svg', tag.slice(4))
    : document.createElement(tag);
  for (const [key, value] of Object.entries(props || {})) {
    if (value === undefined || value === null || value === false) continue;
    if (key.startsWith('on')) el.addEventListener(key.slice(2), value);
    else if (key === 'value') el.value = value;
    else if (key === 'checked') el.checked = value;
    else el.setAttribute(key, value === true ? '' : value);
  }
  for (const child of children.flat(Infinity)) {
    if (child === undefined || child === null || child === false) continue;
    el.append(child instanceof Node ? child : String(child));
  }
  return el;
}

let csrf = '';
let onLoggedOut = () => {};

// In Home Assistant's sidebar (USB mode) these pages sit in a frame, and the data comes
// from Home Assistant instead of from a router. See the integration's panel.js.
const HOST = (window.frameElement && window.frameElement.etrHost) || null;

async function api(path, options = {}) {
  if (HOST) return HOST.api(path, options);
  const headers = {};
  let body = options.body;
  if (options.json !== undefined) {
    headers['Content-Type'] = 'application/json';
    body = JSON.stringify(options.json);
  } else if (body !== undefined) {
    headers['Content-Type'] = 'application/octet-stream';
  }
  const method = options.method || (body !== undefined ? 'POST' : 'GET');
  if (method !== 'GET') headers['X-CSRF-Token'] = csrf;
  const signal = options.timeout && AbortSignal.timeout(options.timeout);
  const response = await fetch('/router/v1/' + path, { method, headers, body, signal, cache: 'no-store' });
  let data = null;
  try { data = await response.json(); } catch (e) { /* no content */ }
  if (!response.ok) {
    if (response.status === 401 && path !== 'login') onLoggedOut();
    const error = new Error((data && data.error) || T.requestFailed);
    error.status = response.status;
    throw error;
  }
  return data;
}

// Runs a button's action, shows what went wrong next to it.
function button(label, action, props = {}) {
  const message = h('span', { class: 'message bad', role: 'alert' });
  const el = h('button', { type: 'button', ...props }, label);
  el.addEventListener('click', async () => {
    el.disabled = true;
    message.textContent = '';
    try { await action(); } catch (e) { message.textContent = e.message; }
    el.disabled = false;
  });
  return [el, message];
}

// Rows of [label, value] as a table.
function facts(rows) {
  return h('table', {}, h('tbody', {}, rows.filter(Boolean).map(([label, value]) =>
    h('tr', {}, h('th', { scope: 'row' }, label), h('td', { class: 'num' }, value)))));
}

function table(headers, rows, numeric = []) {
  const cls = (i) => (numeric.includes(i) ? 'num' : null);
  return h('div', { class: 'scroll' }, h('table', {},
    h('thead', {}, h('tr', {}, headers.map((t, i) => h('th', { scope: 'col', class: cls(i) }, t)))),
    h('tbody', {}, rows.map((row) => h('tr', {}, row.map((c, i) => h('td', { class: cls(i) }, c)))))));
}

const percent = (x) => (x === null || x === undefined ? T.unknown : x.toFixed(1) + ' %');

function ago(seconds) {
  if (seconds < 90) return T.ago(seconds + ' s');
  if (seconds < 5400) return T.ago(Math.round(seconds / 60) + ' min');
  return T.ago(Math.round(seconds / 3600) + ' h');
}

function duration(seconds) {
  const d = Math.floor(seconds / 86400), hours = Math.floor((seconds % 86400) / 3600), m = Math.floor((seconds % 3600) / 60);
  return d ? d + ' d ' + hours + ' h' : hours ? hours + ' h ' + m + ' min' : m + ' min';
}

// A value with its unit, with seconds and bytes turned into something readable.
function reading(value, unit) {
  if (typeof value !== 'number' || !unit) return String(value);
  if (unit === 's') return duration(value);
  if (unit === 'B') return Math.round(value / 1024) + ' KB';
  return value + ' ' + unit;
}

// Word and colour class for a signal strength.
function signal(dbm) {
  if (dbm === null || dbm === undefined) return T.unknown;
  const [word, cls] = dbm >= -70 ? [T.signalGood, null] : dbm >= -85 ? [T.signalFair, null] : [T.signalWeak, 'bad'];
  return h('span', { class: cls }, word + ', ' + String(dbm).replace('-', '\u2212') + ' dBm');
}
