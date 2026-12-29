// SPDX-License-Identifier: MPL-2.0
// Start, login, navigation and the refresh every few seconds.
'use strict';

const root = document.getElementById('app');
let info = null;
let refresh = null;
let timer = null;
let generation = 0;
// The board is only the radio, plugged into Home Assistant.
const usb = () => Boolean(info && info.mode === 'usb');
const USB_PAGES = ['overview', 'devices', 'map', 'thread', 'diagnostics'];

function stop() {
  clearTimeout(timer);
  timer = null;
  refresh = null;
  generation++;
}

// A narrow page without navigation: login and first steps.
function single(...children) {
  stop();
  root.replaceChildren(h('main', { class: 'single' }, children));
}

function passwordInput(id, label, autocomplete) {
  const input = h('input', { id, type: 'password', autocomplete, minlength: 8, maxlength: 64, required: true });
  return { input, el: [h('label', { for: id }, label), input] };
}

function form(submitLabel, fields, submit) {
  const message = h('p', { class: 'message bad', role: 'alert' });
  const el = h('form', {}, fields, h('p', { class: 'actions' }, h('button', { type: 'submit' }, submitLabel)), message);
  el.addEventListener('submit', async (event) => {
    event.preventDefault();
    message.textContent = '';
    try { await submit(); } catch (e) { message.textContent = e.message; }
  });
  return el;
}

function showLogin() {
  const t = T.login;
  const pass = passwordInput('password', t.password, 'current-password');
  single(h('h1', {}, info.name), h('p', { class: 'lead' }, t.title),
    form(t.submit, pass.el, async () => {
      csrf = (await api('login', { json: { password: pass.input.value } })).csrf;
      showShell();
    }),
    h('p', { class: 'note' }, t.forgot));
  pass.input.focus();
}

function showFirstRun() {
  const t = T.firstRun;
  if (!info.setup_allowed) {
    single(h('h1', {}, t.title), h('p', { class: 'lead' }, t.tooLate));
    return;
  }
  const one = passwordInput('p1', t.password, 'new-password'), two = passwordInput('p2', t.repeat, 'new-password');
  single(h('h1', {}, t.title), h('p', { class: 'lead' }, t.intro),
    form(t.submit, [one.el, two.el], async () => {
      if (one.input.value !== two.input.value) throw new Error(t.mismatch);
      csrf = (await api('setup', { json: { password: one.input.value } })).csrf;
      location.hash = '#/thread?first';
      showShell();
    }),
    h('p', { class: 'note' }, t.plain), h('p', { class: 'note' }, T.radioLimit));
  one.input.focus();
}

function showShell() {
  stop();
  const name = usb() ? T.usb.appName : T.appName;
  const nav = h('nav', { 'aria-label': name }, Object.entries(T.pages)
    .filter(([key]) => !usb() || USB_PAGES.includes(key))
    .map(([key, label]) => h('a', { href: '#/' + key, 'data-page': key }, label)));
  root.replaceChildren(h('div', { class: 'app' },
    h('header', { class: 'side' },
      h('p', { class: 'device' }, info.name, h('span', {}, usb() ? T.usb.kind : info.hostname), h('span', {}, info.version)),
      nav,
      // Home Assistant has its own login, so there is nothing to log out of here.
      !usb() && h('p', { class: 'out' }, h('button', { type: 'button', class: 'link', onclick: async () => {
        await api('logout', { method: 'POST' }).catch(() => {});
        csrf = '';
        showLogin();
      } }, T.logout))),
    h('main', { id: 'main' })));
  showPage();
}

async function showPage() {
  const slot = document.getElementById('main');
  if (!slot) return;
  stop();
  const mine = generation;
  const [route, query] = location.hash.replace('#/', '').split('?');
  const key = PAGES[route] && (!usb() || USB_PAGES.includes(route)) ? route : 'overview';
  for (const link of document.querySelectorAll('nav a')) {
    if (link.dataset.page === key) link.setAttribute('aria-current', 'page');
    else link.removeAttribute('aria-current');
  }
  // Built aside and swapped in, so a slow page cannot land on top of another.
  const main = h('main', { id: 'main' });
  if (query === 'first') main.append(h('p', { class: 'state' }, T.assistant));
  let result = null;
  try {
    result = await PAGES[key](main, showPage);
  } catch (e) {
    if (e.status === 401) return;
    main.append(h('p', { class: 'message bad' }, e.message));
    // In Home Assistant the app may come back at any time: try the page again.
    if (usb()) result = showPage;
  }
  if (mine !== generation) return;
  slot.replaceWith(main);
  refresh = result;
  schedule();
}

// Polls only while the page is visible, to leave air for Thread.
function schedule() {
  clearTimeout(timer);
  if (!refresh) return;
  timer = setTimeout(async () => {
    const mine = generation;
    if (!document.hidden) {
      const slot = document.getElementById('main');
      try {
        await refresh();
        slot.querySelector('.offline')?.remove();
      } catch (e) {
        if (e.status !== 401 && slot && !slot.querySelector('.offline')) {
          slot.prepend(h('p', { class: 'message warn offline', role: 'status' }, usb() ? e.message : T.offline));
        }
      }
    }
    if (mine === generation) schedule();
  }, 5000);
}

async function start() {
  if (HOST) document.documentElement.dataset.theme = HOST.dark() ? 'dark' : 'light';
  try {
    info = await api('info');
  } catch (e) {
    root.replaceChildren(h('p', { class: 'loading' }, HOST ? e.message : T.offline));
    setTimeout(start, 3000);
    return;
  }
  document.title = info.name;
  if (info.wifi_setup) {
    const main = h('main', { class: 'single' });
    root.replaceChildren(main);
    PAGES.wifi(main);
  } else if (!info.password_set) {
    showFirstRun();
  } else {
    try {
      csrf = (await api('session')).csrf;
      showShell();
    } catch (e) {
      showLogin();
    }
  }
}

onLoggedOut = () => { if (document.querySelector('.app')) showLogin(); };
window.addEventListener('hashchange', showPage);
start();
