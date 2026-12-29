// SPDX-License-Identifier: MPL-2.0
// One function per page. Each builds the page into `main` and may return a
// function that refreshes the parts that change.
'use strict';

const PAGES = {};

// Replaces the content of an element only when what it shows has changed, so
// that focus and scrolling are left alone.
function live(el, data, build) {
  const key = JSON.stringify(data);
  if (el.dataset.key === key) return;
  el.dataset.key = key;
  el.replaceChildren(...[build(data)].flat(Infinity).filter(Boolean));
}

function deviceName(d) {
  return d.name || '\u2026' + d.address.slice(-4);
}

function deviceType(d) {
  return d.role === 'router' ? T.devices.router : d.mains_powered ? T.devices.child : T.devices.battery;
}

function deviceRows(list) {
  return list.map((d) => [deviceName(d), deviceType(d), signal(d.rssi), h('span', {}, percent(d.frame_error)), ago(d.age_s)]);
}

function deviceTable(list) {
  const t = T.devices;
  return table([t.name, t.type, t.signalHeader, t.errors, t.heard], deviceRows(list), [3, 4]);
}

function lossChart(hours) {
  const words = usb() ? T.usb : T.overview;
  // In USB mode an hour without a figure is empty (null), not zero.
  if (!hours.some((x) => x.lost !== null)) return h('p', { class: 'note' }, words.lossNone);
  // Even, so that the middle line is a whole number too.
  const max = Math.max(6, 2 * Math.ceil(Math.max(...hours.map((x) => x.lost)) / 2));
  const bars = hours.map((x, i) => {
    const height = Math.max(x.lost > 0 ? 2 : 0, (x.lost / max) * 119);
    return h('svg:rect', { x: (24 - hours.length + i) * 40 + 4, y: 119 - height, width: 32, height,
      class: x.lost > 3 ? 'hi' : null });
  });
  return [
    h('div', { class: 'plot' },
      h('div', { class: 'scale', 'aria-hidden': 'true' }, [max, max / 2, 0].map((n) => h('span', {}, n + ' %'))),
      h('svg:svg', { class: 'chart', viewBox: '0 0 960 120', preserveAspectRatio: 'none', role: 'img',
        'aria-label': words.lossLabel(hours.length, max) },
      [0.5, 60, 119.5].map((y) => h('svg:line', { x1: 0, x2: 960, y1: y, y2: y })), bars),
      h('div', { class: 'axis' }, [24, 18, 12, 6].map((n) => h('span', {}, T.overview.agoHours(n))), h('span', {}, T.overview.now))),
    h('p', { class: 'note' }, words.lossNote),
  ];
}

function advice(v) {
  if (v.health === 'Good') return null;
  if (v.interrupted_by_wifi > 5) return T.advise.interrupted;
  if (v.channel_busy > 10) return T.advise.busy;
  if (v.wifi_signal !== null && v.wifi_signal < -75) return T.advise.wifiSignal;
  if ((usb() ? v.failed_messages : v.lost_messages) > 2) return T.advise.lost;
  return null;
}

function radioNote() {
  const list = h('ul', { hidden: true }, T.advice.map((a) => h('li', {}, a)));
  const toggle = h('button', { type: 'button', class: 'link', 'aria-expanded': 'false' }, T.whatYouCanDo);
  toggle.addEventListener('click', () => {
    list.hidden = !list.hidden;
    toggle.setAttribute('aria-expanded', String(!list.hidden));
  });
  return [h('p', { class: 'note' }, T.radioLimit + ' ', toggle), list];
}

PAGES.overview = async (main) => {
  const head = h('div'), chart = h('div'), radio = h('div'), connections = h('div'), devices = h('div');
  const o = T.overview;
  main.append(head,
    h('section', {}, h('h2', {}, usb() ? T.usb.lossTitle : o.lossTitle), chart),
    h('div', { class: 'cols' },
      h('section', {}, h('h2', {}, usb() ? T.usb.radio : o.radio), radio,
        usb() ? h('p', { class: 'note' }, T.usb.radioNote) : radioNote()),
      h('section', {}, h('h2', {}, o.connections), connections)),
    h('section', {}, h('h2', {}, o.devices), devices));

  const refresh = async () => {
    const [s, history, d] = await Promise.all([api('status'), api('history'), api('devices')]);
    const v = s.values;
    live(head, [v.health, v.health_reason, s.has_network, advice(v), s.update_available, s.latest_version], () => {
      if (!s.has_network) {
        if (usb()) return [h('h1', {}, T.usb.noNetworkTitle), h('p', { class: 'lead' }, T.usb.noNetwork)];
        return [h('h1', {}, o.noNetworkTitle), h('p', { class: 'lead' }, o.noNetwork),
          h('p', { class: 'actions' }, h('a', { href: '#/thread' }, o.setUp))];
      }
      const cls = { Good: 'good', Fair: 'warn', Poor: 'bad' }[v.health];
      return [
        h('p', { class: 'state ' + cls }, v.health),
        h('h1', {}, v.health === 'Good' ? o.working : v.health_reason),
        h('p', { class: 'lead' }, v.health === 'Good' ? v.health_reason : advice(v)),
        v.health !== 'Good' && !usb() && h('p', { class: 'actions' }, h('a', { href: '#/diagnostics' }, o.radioTest)),
        s.update_available && h('p', { class: 'lead' }, o.updateReady(s.latest_version) + ' ',
          h('a', { href: '#/updates' }, o.updateLink)),
      ];
    });
    live(chart, history.hours.map((x) => x.lost), () => lossChart(history.hours));
    if (usb()) {
      live(radio, [v.channel_busy, v.damaged_frames], () => facts([
        [o.busy, percent(v.channel_busy)],
        [T.usb.damaged, percent(v.damaged_frames)],
      ]));
      live(connections, [v.thread_role, v.thread_network_name, v.network_devices], () => facts([
        [o.role, v.thread_role],
        [T.usb.network, v.thread_network_name || T.none],
        [T.usb.devices, v.network_devices ?? T.unknown],
      ]));
    } else live(radio, [v.interrupted_by_wifi, v.channel_busy, v.radio_mode, v.radio_priority], () => facts([
      [o.interrupted, percent(v.interrupted_by_wifi)],
      [o.busy, percent(v.channel_busy)],
      [o.radioMode, v.radio_mode],
      [o.priority, v.radio_priority],
    ]));
    if (!usb()) live(connections, [v.wifi_signal, v.thread_role, v.thread_channel, s.mqtt_enabled, s.mqtt_connected], () => facts([
      [o.wifi, signal(v.wifi_signal)],
      [o.role, v.thread_role],
      [o.channel, v.thread_channel === null ? T.none : v.thread_channel],
      [o.mqtt, s.mqtt_enabled ? (s.mqtt_connected ? o.mqttOn : h('span', { class: 'warn' }, o.mqttFail)) : o.mqttOff],
    ]));
    live(devices, d.neighbors, () => (d.neighbors.length
      ? [deviceTable(d.neighbors.slice(0, 5)), h('p', { class: 'note' }, h('a', { href: '#/devices' }, o.allDevices))]
      : h('p', { class: 'note' }, T.devices.empty)));
  };
  await refresh();
  return refresh;
};

PAGES.devices = async (main) => {
  const t = T.devices, neighbors = h('div'), names = h('div');
  const registered = h('section', {}, h('h2', {}, t.names), names);
  main.append(h('h1', {}, t.title),
    h('section', {}, h('h2', {}, t.neighbors), neighbors, h('p', { class: 'note' }, t.failedNote)),
    registered);
  const refresh = async () => {
    const d = await api('devices');
    live(neighbors, d.neighbors, () => (d.neighbors.length ? deviceTable(d.neighbors) : h('p', { class: 'note' }, t.empty)));
    registered.hidden = usb() && !d.hosts.length;
    live(names, d.hosts, () => (d.hosts.length
      ? table([t.name, t.address], d.hosts.map((x) => [x.name, x.ip]))
      : h('p', { class: 'note' }, t.noNames)));
  };
  await refresh();
  return refresh;
};

function drawMap(routers, names) {
  const t = T.map, size = 640, mid = size / 2;
  const radius = routers.length > 1 ? 190 : 0;
  const at = new Map(routers.map((r, i) => {
    const a = (i / routers.length) * 2 * Math.PI - Math.PI / 2;
    return [r.router_id, { x: mid + radius * Math.cos(a), y: mid + radius * Math.sin(a), a }];
  }));
  const label = (r) => (r.self ? t.self : names.get(r.address) || t.router + ' ' + r.rloc16.toString(16));
  const lines = [], nodes = [];
  let children = 0;
  for (const r of routers) {
    const p = at.get(r.router_id);
    for (const link of r.links) {
      const q = at.get(link.router_id);
      if (q && r.router_id < link.router_id) {
        lines.push(h('svg:line', { x1: p.x, y1: p.y, x2: q.x, y2: q.y, class: link.quality < 2 ? 'weak' : null }));
      }
    }
    r.children.forEach((c, i) => {
      const spread = (i - (r.children.length - 1) / 2) * 0.35;
      const a = (routers.length > 1 ? p.a : -Math.PI / 2) + spread;
      const reach = routers.length > 1 ? 85 : 180;
      const x = p.x + reach * Math.cos(a), y = p.y + reach * Math.sin(a);
      lines.push(h('svg:line', { x1: p.x, y1: p.y, x2: x, y2: y, class: 'child' }));
      nodes.push(h('svg:circle', { cx: x, cy: y, r: 5 }, h('svg:title', {}, t.child + ' ' + c.rloc16.toString(16))));
      children++;
    });
    nodes.push(h('svg:circle', { cx: p.x, cy: p.y, r: 10, class: r.self ? 'self' : null }),
      h('svg:text', { x: p.x, y: p.y + 26 }, label(r)));
  }
  const role = (r) => [r.leader && t.leader, r.border_router && t.border].filter(Boolean).join(', ') || t.router.toLowerCase();
  return [
    h('svg:svg', { class: 'map', viewBox: '0 0 ' + size + ' ' + size, role: 'img', 'aria-label': t.label(routers.length, children) },
      lines, nodes),
    h('p', { class: 'note' }, t.legend),
    h('section', {}, h('h2', {}, t.table),
      table(t.columns, routers.map((r) => [label(r), role(r), String(r.links.length), String(r.children.length)]), [2, 3])),
  ];
}

PAGES.map = async (main) => {
  const t = T.map, content = h('div'), status = h('p', { class: 'note' });
  let running = false;
  const refresh = async () => {
    const [m, d] = await Promise.all([api('topology'), api('devices')]);
    running = m.running;
    status.textContent = m.running ? t.reading : '';
    const names = new Map(d.neighbors.filter((x) => x.name).map((x) => [x.address, x.name]));
    live(content, m.routers, () => (m.routers.length ? drawMap(m.routers, names) : h('p', { class: 'note' }, t.empty)));
  };
  main.append(h('h1', {}, t.title),
    h('p', { class: 'actions' }, button(t.refresh, async () => {
      await api('topology', { method: 'POST' });
      status.textContent = t.reading;
      setTimeout(() => refresh().catch(() => {}), 3000);
    })), status, content);
  await refresh();
  if (usb()) api('topology', { method: 'POST' }).then(refresh).catch(() => {});
  return async () => { if (running || usb()) await refresh(); };
};

// USB mode: the network belongs to Home Assistant, so this page only shows it.
async function showThread(main) {
  const t = T.thread, content = h('div');
  main.append(h('h1', {}, t.title), h('section', {}, h('h2', {}, t.status), content),
    h('p', { class: 'note' }, T.usb.threadText));
  const refresh = async () => {
    const info = await api('thread');
    live(content, info, () => facts([
      [t.name, info.network_name || T.none],
      [t.role, info.role],
      [t.extPanId, info.ext_pan_id || T.none],
    ]));
  };
  await refresh();
  return refresh;
}

PAGES.thread = async (main, again) => {
  if (usb()) return showThread(main);
  const t = T.thread;
  const [info, settings] = await Promise.all([api('thread'), api('tokens')]);
  main.append(h('h1', {}, t.title));
  const replaceOk = () => !info.has_network || window.confirm(t.replaceAsk);

  if (info.has_network) {
    main.append(h('section', {}, h('h2', {}, t.status), facts([
      [t.name, info.network_name],
      [t.channel, info.channel],
      [t.role, info.role],
      [t.panId, '0x' + info.pan_id.toString(16).padStart(4, '0')],
      [t.extPanId, info.ext_pan_id],
    ]), info.pending_change && h('p', { class: 'note' }, t.pending),
    h('p', { class: 'actions' }, info.enabled
      ? button(t.disable, async () => { await api('thread/disable', { method: 'POST' }); again(); })
      : button(t.enable, async () => { await api('thread/enable', { method: 'POST' }); again(); }))));
  }

  const name = h('input', { id: 'net-name', maxlength: 16 });
  const dataset = h('textarea', { id: 'dataset', spellcheck: 'false', autocomplete: 'off' });
  const create = h('section', {}, h('h2', {}, t.createTitle), h('p', {}, t.createText),
    h('label', { for: 'net-name' }, t.createName), name,
    h('p', { class: 'actions' }, button(t.create, async () => {
      if (!replaceOk()) return;
      await api('thread/create', { json: { name: name.value.trim() || undefined, replace: true } });
      again();
    })));
  const join = h('section', {}, h('h2', {}, t.joinTitle), h('p', {}, t.joinText),
    h('label', { for: 'dataset' }, t.dataset), dataset,
    h('p', { class: 'actions' }, button(t.join, async () => {
      if (!replaceOk()) return;
      await api('thread/join', { json: { dataset: dataset.value.replace(/\s/g, ''), replace: true } });
      again();
    })));
  if (!info.has_network) main.append(create, join);

  // Home Assistant's own Thread integration.
  const url = h('div');
  main.append(h('section', {}, h('h2', {}, t.haTitle), h('p', {}, t.haText),
    settings.otbr && h('p', { class: 'note' }, t.haSet),
    h('p', { class: 'actions' },
      button(t.haCreate, async () => {
        const r = await api('tokens', { json: { name: 'otbr' } });
        url.replaceChildren(h('code', { class: 'secret' }, r.url));
      }),
      settings.otbr && button(t.haRevoke, async () => { await api('tokens/otbr', { method: 'DELETE' }); again(); })),
    url));
  if (!info.has_network) return null;

  const channels = h('div');
  main.append(h('section', {}, h('h2', {}, t.channelTitle), h('p', {}, t.channelText),
    h('p', { class: 'actions' }, button(t.scan, async () => {
      await api('channels/scan', { method: 'POST' });
      channels.replaceChildren(h('p', { class: 'note' }, t.scanning));
      let r;
      for (let i = 0; i < 30 && (!r || r.state === 'running'); i++) {
        await new Promise((done) => setTimeout(done, 2000));
        // The Wi-Fi connection of the router can drop for a moment while it measures.
        try { r = await api('channels/scan', { timeout: 4000 }); } catch { r = undefined; }
      }
      if (!r || r.state !== 'done') {
        channels.replaceChildren();
        throw new Error(t.scanFailed);
      }
      channels.replaceChildren(table(t.columns, r.channels.map((c) => [
        c.channel + (c.channel === r.current ? ', ' + t.current : '') + (c.channel === r.suggested ? ', ' + t.suggested : ''),
        c.rssi === null ? T.unknown : String(c.rssi).replace('-', '\u2212') + ' dBm',
        c.overlaps_wifi ? T.yes : T.no,
        c.channel === r.current ? '' : button(t.move(c.channel), async () => {
          if (!window.confirm(t.moveAsk(c.channel))) return;
          await api('channels/move', { json: { channel: c.channel } });
          channels.replaceChildren(h('p', { class: 'note' }, t.moved));
        }),
      ]), [1]));
    })), channels));

  const key = h('div');
  main.append(h('section', {}, h('h2', {}, t.keyTitle), h('p', {}, t.keyText),
    h('p', { class: 'actions' }, button(t.showKey, async () => {
      const r = await api('thread/dataset', { method: 'POST' });
      key.replaceChildren(h('code', { class: 'secret' }, r.dataset));
    })), key));

  main.append(create, join, h('section', {}, h('h2', {}, t.leaveTitle), h('p', {}, t.leaveText),
    h('p', { class: 'actions' }, button(t.leave, async () => {
      if (!window.confirm(t.leaveAsk)) return;
      await api('thread/leave', { method: 'POST' });
      again();
    }, { class: 'danger' }))));
  return null;
};

// The values of the mode the pages are shown in.
function allValues(values) {
  const mode = usb() ? 'usb' : 'wifi';
  const list = table(T.diagnostics.columns, ENTITIES.filter((e) => e.modes.includes(mode)).map((e) => {
    const x = values[e.key];
    const shown = x === null || x === undefined || x === '' ? T.none : reading(x, e.unit);
    return [e.name, shown];
  }), [1]);
  // Some values are sentences: they must wrap, not leave the screen.
  list.classList.add('wrap');
  return list;
}

// USB mode: no radio test, and the events carry a time of day.
async function showDiagnostics(main) {
  const t = T.diagnostics, values = h('div'), events = h('div');
  main.append(h('h1', {}, t.title),
    h('section', {}, h('h2', {}, t.values), values, h('p', { class: 'note' }, t.percentNote + ' ' + T.usb.missing)),
    h('section', {}, h('h2', {}, t.events), events),
    h('section', {}, h('h2', {}, t.fileTitle), h('p', {}, T.usb.fileText)));
  const refresh = async () => {
    const [s, ev] = await Promise.all([api('status'), api('events')]);
    live(values, s.values, () => allValues(s.values));
    live(events, ev.events, () => (ev.events.length
      ? table([T.usb.time, ''], ev.events.map((e) => [new Date(e.time).toLocaleString(), e.text]))
      : h('p', { class: 'note' }, t.noEvents)));
  };
  await refresh();
  return refresh;
}

PAGES.diagnostics = async (main) => {
  if (usb()) return showDiagnostics(main);
  const t = T.diagnostics;
  const [d, radioNow] = await Promise.all([api('devices'), api('radio')]);
  const values = h('div'), test = h('div'), events = h('div');
  const powered = d.neighbors.filter((x) => x.mains_powered);
  const pick = h('select', { id: 'test-device' }, powered.map((x) => h('option', { value: x.rloc16 }, deviceName(x))));

  main.append(h('h1', {}, t.title),
    h('section', {}, h('h2', {}, t.testTitle), h('p', {}, t.testText),
      powered.length
        ? [h('label', { for: 'test-device' }, t.testDevice), pick,
          h('p', { class: 'actions' },
            button(t.testStart, async () => { await api('radio/test', { json: { rloc16: Number(pick.value) } }); await refresh(); }),
            button(t.testStop, async () => { await api('radio/test', { method: 'DELETE' }); await refresh(); }))]
        : !radioNow.test.running && h('p', { class: 'note' }, t.testNoDevice),
      test),
    h('section', {}, h('h2', {}, t.values), values, h('p', { class: 'note' }, t.percentNote)),
    h('section', {}, h('h2', {}, t.events), events),
    h('section', {}, h('h2', {}, t.fileTitle), h('p', {}, t.fileText),
      h('p', { class: 'actions' }, h('a', { href: '/router/v1/diagnostics', download: '' }, t.download))));

  const testResult = (r) => {
    const x = r.test;
    const row = (mode, side) => [T.modes[mode], String(side.sent), String(side.received),
      percent(side.sent ? (100 * (side.sent - side.received)) / side.sent : null), side.avg_ms + ' ms'];
    return [
      x.running && h('p', { class: 'message' }, t.testRunning(Math.floor(x.elapsed_s / 60), x.total_s / 60)),
      x.aborted && h('p', { class: 'message warn' }, t.testAborted),
      x.finished && h('p', { class: 'message' }, t.verdict[x.verdict]),
      (x.running || x.finished || x.aborted) && table(t.testColumns,
        [row('balanced', x.balanced), row('prefer_thread', x.prefer_thread)], [1, 2, 3, 4]),
      x.finished && x.verdict !== 'no_clear_difference' && h('p', { class: 'actions' }, button(
        t.usePreferred(T.modes[x.verdict === 'balanced_better' ? 'balanced' : 'prefer_thread']),
        () => api('settings', { json: { radio_mode: x.verdict === 'balanced_better' ? 'balanced' : 'prefer_thread' } }))),
    ];
  };

  const refresh = async () => {
    const [s, radio, ev] = await Promise.all([api('status'), api('radio'), api('events')]);
    live(test, radio.test, () => testResult(radio));
    live(values, s.values, () => allValues(s.values));
    live(events, ev.events, () => (ev.events.length
      ? table([t.after, ''], ev.events.map((e) => [duration(e.uptime_s), e.text]))
      : h('p', { class: 'note' }, t.noEvents)));
  };
  await refresh();
  return refresh;
};

PAGES.updates = async (main, again) => {
  const t = T.updates;
  const settings = await api('settings');
  const state = h('div'), file = h('input', { type: 'file', id: 'fw', accept: '.bin' }), sent = h('p', { class: 'message', role: 'status' });

  const option = (key, label) => {
    const box = h('input', { type: 'checkbox', checked: settings[key] });
    box.addEventListener('change', () => api('settings', { json: { [key]: box.checked } }).then(again, again));
    return h('label', { class: 'check' }, box, label);
  };

  const refresh = async () => {
    const u = await api('update');
    live(state, u, () => {
      const busy = u.state === 'checking' || u.state === 'downloading' || u.state === 'restarting';
      return [
        facts([[t.current, u.current], u.checked && [t.latest, u.latest]]),
        u.testing && h('p', { class: 'message warn' }, t.testing),
        u.state === 'failed' && h('p', { class: 'message bad' }, u.error),
        u.state === 'downloading' && [h('p', { class: 'message' }, t.downloading(u.progress)),
          h('progress', { max: 100, value: u.progress })],
        u.state === 'restarting' && h('p', { class: 'message' }, t.restarting),
        !u.checked && !busy && h('p', { class: 'note' }, t.never),
        u.checked && !u.available && h('p', { class: 'note' }, t.upToDate),
        u.available && u.notes && h('section', {}, h('h2', {}, t.notes), h('p', {}, u.notes)),
        h('p', { class: 'actions' },
          button(t.check, async () => { await api('update/check', { method: 'POST' }); await refresh(); },
            { disabled: busy || u.testing }),
          u.available && button(t.install, async () => { await api('update/install', { method: 'POST' }); await refresh(); },
            { disabled: busy || u.testing })),
      ];
    });
  };

  main.append(h('h1', {}, t.title), state,
    h('section', {}, h('h2', {}, t.options),
      option('update_check', t.optCheck), option('update_auto', t.optAuto), option('update_beta', t.optBeta)),
    h('section', {}, h('h2', {}, t.uploadTitle), h('p', {}, t.uploadText),
      h('label', { for: 'fw' }, t.file), file,
      h('p', { class: 'actions' }, button(t.upload, async () => {
        if (!file.files[0]) return;
        sent.textContent = t.uploading;
        try {
          await api('update/upload', { body: file.files[0] });
          sent.textContent = t.uploaded;
        } catch (e) {
          sent.textContent = '';
          throw e;
        }
      })), sent));
  await refresh();
  return refresh;
};

// A labelled field. Returns the element to place and the input to read.
function field(id, label, props = {}, hint) {
  const input = h(props.options ? 'select' : 'input', { id, ...props, options: null, value: null },
    (props.options || []).map(([v, text]) => h('option', { value: v }, text)));
  if (props.value !== undefined) input.value = props.value;
  return { input, el: h('div', {}, h('label', { for: id }, label, hint && h('span', { class: 'hint' }, hint)), input) };
}

function check(label, checked) {
  const input = h('input', { type: 'checkbox', checked });
  return { input, el: h('label', { class: 'check' }, input, label) };
}

PAGES.settings = async (main, again) => {
  const t = T.settings;
  const [s, tokens] = await Promise.all([api('settings'), api('tokens')]);
  const note = h('p', { class: 'message', role: 'status' });
  const save = async (values) => {
    const r = await api('settings', { json: values });
    note.textContent = r.restart_needed ? t.restartNeeded : t.saved;
  };
  const section = (title, ...children) => h('section', {}, h('h2', {}, title), children);

  const name = field('name', t.name, { maxlength: 32, value: s.name });
  const boards = BOARDS.map((b) => [b.id, b.experimental ? `${b.name} (${t.boardExperimental})` : b.name]);
  const board = field('board', t.board, { options: boards, value: s.board }, t.boardHint);
  const antenna = check(t.antenna, s.external_antenna);
  // Only some boards can switch to an external antenna.
  const showAntenna = () => { antenna.el.hidden = !BOARDS.find((b) => b.id === board.input.value)?.antenna; };
  board.input.addEventListener('change', showAntenna);
  showAntenna();
  const extra = field('extra', t.extraHost, { value: s.extra_host }, t.extraHostHint);
  const mode = field('mode', t.radio, { options: Object.entries(t.radioModes), value: s.radio_mode }, t.radioHint);
  const channelAuto = check(t.channelAuto, s.channel_auto);
  const cca = field('cca', t.expert, { type: 'number', min: -95, max: -55, value: s.cca_threshold }, t.expertHint);
  const mqttOn = check(t.mqttOn, s.mqtt_enabled);
  const mqttUrl = field('murl', t.mqttUrl, { value: s.mqtt_url }, t.mqttUrlHint);
  const mqttUser = field('muser', t.mqttUser, { value: s.mqtt_user, autocomplete: 'off' });
  const mqttPass = field('mpass', t.mqttPass, { type: 'password', autocomplete: 'new-password' },
    s.mqtt_password_set ? t.passKeep : null);
  const ca = h('textarea', { id: 'mca', spellcheck: 'false' });
  const force = check(t.mqttForce, s.mqtt_force_discovery);
  const oldPass = field('old', t.oldPassword, { type: 'password', autocomplete: 'current-password' });
  const newPass = field('new', t.newPassword, { type: 'password', autocomplete: 'new-password', minlength: 8 });
  const resetPass = field('reset', T.login.password, { type: 'password', autocomplete: 'current-password' });

  main.append(h('h1', {}, t.title), note,
    section(t.general, name.el, board.el, antenna.el, extra.el,
      h('p', { class: 'actions' }, button(t.save, () => save({ name: name.input.value.trim(), board: board.input.value,
        external_antenna: antenna.input.checked, extra_host: extra.input.value.trim() })))),
    section(t.radio, mode.el, channelAuto.el, cca.el, h('p', { class: 'note' }, T.radioLimit),
      h('p', { class: 'actions' }, button(t.save, () => save({ radio_mode: mode.input.value,
        channel_auto: channelAuto.input.checked, cca_threshold: Number(cca.input.value) })))),
    section(t.mqtt, mqttOn.el, mqttUrl.el, mqttUser.el, mqttPass.el, h('label', { for: 'mca' }, t.mqttCa), ca, force.el,
      h('p', { class: 'actions' }, button(t.save, () => save({
        mqtt_enabled: mqttOn.input.checked, mqtt_url: mqttUrl.input.value.trim(), mqtt_user: mqttUser.input.value,
        mqtt_password: mqttPass.input.value || undefined, mqtt_ca: ca.value.trim() || undefined,
        mqtt_force_discovery: force.input.checked })))),
    section(t.ha, h('p', {}, tokens.integration ? t.haSet : t.haNotSet),
      tokens.integration && h('p', { class: 'actions' },
        button(t.haRevoke, async () => { await api('tokens/integration', { method: 'DELETE' }); again(); }))),
    section(t.wifiTitle, facts([[t.wifiNow, s.wifi_ssid]]),
      h('p', { class: 'actions' }, h('a', { href: '#/wifi' }, t.wifiChange))),
    section(t.password, oldPass.el, newPass.el,
      h('p', { class: 'actions' }, button(t.changePassword, async () => {
        const r = await api('password', { json: { old: oldPass.input.value, new: newPass.input.value } });
        csrf = r.csrf;
        oldPass.input.value = newPass.input.value = '';
        note.textContent = t.passwordChanged;
        window.scrollTo(0, 0);
      }))),
    section(t.system, h('p', { class: 'actions' }, button(t.restart, async () => {
      if (!window.confirm(t.restartAsk)) return;
      await api('restart', { method: 'POST' });
      note.textContent = t.restarting;
      window.scrollTo(0, 0);
    }))),
    section(t.reset, h('p', {}, t.resetText), resetPass.el,
      h('p', { class: 'actions' }, button(t.reset, async () => {
        if (!window.confirm(t.resetAsk)) return;
        await api('factory_reset', { json: { password: resetPass.input.value } });
        note.textContent = t.restarting;
        window.scrollTo(0, 0);
      }, { class: 'danger' }))));
  return null;
};

// Choosing a Wi-Fi network, on the setup hotspot or later from the settings.
PAGES.wifi = async (main) => {
  const t = T.wifi;
  const ssid = field('ssid', t.network, { maxlength: 32, list: 'networks', autocomplete: 'off' });
  const pass = field('wpass', t.password, { type: 'password', maxlength: 63 });
  const found = h('datalist', { id: 'networks' });
  const state = h('p', { class: 'message', role: 'status' });
  const scan = async () => {
    const r = await api('wifi/scan');
    found.replaceChildren(...r.networks.map((n) => h('option', { value: n.ssid })));
    if (!ssid.input.value && r.networks[0]) ssid.input.value = r.networks[0].ssid;
  };
  main.append(h('h1', {}, t.title), h('p', { class: 'lead' }, t.intro), ssid.el, found, pass.el,
    h('p', { class: 'actions' }, button(t.submit, async () => {
      await api('wifi', { json: { ssid: ssid.input.value, password: pass.input.value } });
      state.textContent = t.connecting;
      for (let i = 0; i < 40; i++) {
        await new Promise((done) => setTimeout(done, 2000));
        let r;
        try { r = await api('wifi'); } catch (e) { continue; }
        if (r.state === 'connected') { state.textContent = t.done('http://' + r.ip + '/'); return; }
        if (r.state === 'failed') { state.textContent = t.failed; return; }
      }
      state.textContent = t.failed;
    }), button(t.scan, scan)), state, h('p', { class: 'note' }, T.radioLimit));
  scan().catch(() => {});
  return null;
};
