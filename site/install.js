// SPDX-License-Identifier: MPL-2.0
// Shows which version the button installs. versions.json is written when the site is built.
'use strict';

fetch('versions.json').then((response) => response.json()).then((versions) => {
  const button = document.getElementById('button');
  const beta = document.getElementById('beta');
  // Otherwise the dialog treats a board that already runs this firmware as an update: it then hides
  // the question about erasing, and for the same version even the install entry.
  button.overrides = { checkSameFirmware: () => false };
  const show = () => {
    const channel = !versions.stable || beta.checked ? 'beta' : 'stable';
    button.setAttribute('manifest', 'flash/' + channel + '/manifest.json');
    document.getElementById('version').textContent = 'Version ' + versions[channel] +
      (channel === 'beta' ? ' (test version)' : '');
  };
  if (!versions.stable && !versions.beta) throw new Error('nothing released');
  if (versions.stable) {
    document.getElementById('maturity').textContent = 'The project is young. Expect faults.';
    document.getElementById('beta-choice').hidden = versions.beta === versions.stable;
    beta.addEventListener('change', show);
  }
  show();
  document.getElementById('install').hidden = false;
}).catch(() => {
  document.getElementById('version').textContent = 'There is nothing to install yet.';
});
