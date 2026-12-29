// SPDX-License-Identifier: MPL-2.0
// Shows which version the button installs, and for which board. versions.json is written when
// the site is built.
'use strict';

const REPORT = 'https://github.com/ctandi/esp32-c6-thread-router/issues/new?template=board_report.yml';

fetch('versions.json').then((response) => response.json()).then((versions) => {
  const button = document.getElementById('button');
  const beta = document.getElementById('beta');
  const select = document.getElementById('board');
  const note = document.getElementById('board-note');
  const modeRow = document.getElementById('mode-row');
  const usbNote = document.getElementById('usb-note');
  const usbChosen = () => document.querySelector('input[name="mode"]:checked').value === 'usb';
  // Otherwise the dialog treats a board that already runs this firmware as an update: it then hides
  // the question about erasing, and for the same version even the install entry.
  button.overrides = { checkSameFirmware: () => false };
  const channel = () => (!versions.stable || beta.checked ? 'beta' : 'stable');
  // Releases from before there was a choice of boards have no list.
  const boards = () => (versions.boards && versions.boards[channel()]) || null;

  const describe = (board) => {
    note.textContent = '';
    if (!board) {
      note.textContent = 'Choose your board to continue.';
      return;
    }
    if (board.note) note.append(board.note + ' ');
    if (board.status === 'experimental' && board.id !== 'generic_esp32c6') {
      const link = document.createElement('a');
      link.href = REPORT;
      link.textContent = 'Please tell us how it went';
      note.append('Experimental: nobody has reported a test on this board yet. ', link, '.');
    }
  };

  const choose = () => {
    const list = boards();
    const board = list && list.find((b) => b.id === select.value);
    button.hidden = Boolean(list) && !board;
    // Only offered for releases that contain the radio firmware.
    modeRow.hidden = !(versions.radio && versions.radio[channel()] && list);
    const usb = !modeRow.hidden && usbChosen();
    usbNote.hidden = !usb;
    button.setAttribute('manifest',
      'flash/' + channel() + (board ? '/' + board.id : '') + (usb ? '/usb.json' : '/manifest.json'));
    if (list) describe(board);
  };

  const show = () => {
    const list = boards();
    const before = select.value;
    select.textContent = '';
    for (const board of [{ id: '', name: 'Please choose' }, ...(list || [])]) {
      const option = new Option(board.status === 'experimental' && board.id !== 'generic_esp32c6'
        ? board.name + ' (experimental)' : board.name, board.id);
      select.append(option);
    }
    select.value = (list || []).some((b) => b.id === before) ? before : '';
    document.getElementById('board-row').hidden = !list;
    document.getElementById('version').textContent = 'Version ' + versions[channel()] +
      (channel() === 'beta' ? ' (test version)' : '');
    choose();
  };

  if (!versions.stable && !versions.beta) throw new Error('nothing released');
  if (versions.stable) {
    document.getElementById('maturity').textContent = 'The project is young. Expect faults.';
    document.getElementById('beta-choice').hidden = versions.beta === versions.stable;
    beta.addEventListener('change', show);
  }
  select.addEventListener('change', choose);
  for (const box of document.querySelectorAll('input[name="mode"]')) box.addEventListener('change', choose);
  show();
  document.getElementById('install').hidden = false;
}).catch(() => {
  document.getElementById('version').textContent = 'There is nothing to install yet.';
});
