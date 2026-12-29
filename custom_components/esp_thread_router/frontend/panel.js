// SPDX-License-Identifier: MPL-2.0
// The sidebar entry "Thread radio" in Home Assistant. The router's web pages are shown
// in a frame, so that their style and Home Assistant's cannot mix. The frame gets the
// data from here: over Home Assistant's own connection, which needs a login.

class EspThreadRadioPanel extends HTMLElement {
  set hass(hass) {
    this._hass = hass;
    if (!this._frame) this._build();
    this._theme();
    this._menu();
  }

  set narrow(narrow) {
    this._narrow = narrow;
    this._menu();
  }

  connectedCallback() {
    if (this._hass && !this._frame) this._build();
  }

  _build() {
    const root = this.shadowRoot || this.attachShadow({ mode: 'open' });
    root.innerHTML = `<style>
      :host { display: flex; flex-direction: column; height: 100vh; height: 100dvh; }
      header { display: flex; align-items: center; gap: 8px; padding: 8px 12px;
        font: 600 16px/1.5 system-ui, sans-serif; color: var(--primary-text-color);
        background: var(--primary-background-color); border-bottom: 1px solid var(--divider-color); }
      header[hidden] { display: none; }
      button { display: flex; padding: 6px; border: 0; background: none; color: inherit; cursor: pointer; }
      iframe { flex: 1; width: 100%; border: 0; }
    </style>
    <header hidden><button type="button" aria-label="Open the menu">
      <svg viewBox="0 0 24 24" width="22" height="22"><path fill="currentColor" d="M3 6h18v2H3zM3 11h18v2H3zM3 16h18v2H3z"/></svg>
    </button>Thread radio</header>`;
    this._header = root.querySelector('header');
    root.querySelector('button').addEventListener('click', () =>
      this.dispatchEvent(new CustomEvent('hass-toggle-menu', { bubbles: true, composed: true })));
    const frame = document.createElement('iframe');
    frame.title = 'Thread radio';
    // Read by the page inside the frame.
    frame.etrHost = { dark: () => this._dark(), api: (path, options) => this._api(path, options) };
    frame.addEventListener('load', () => this._theme());
    frame.src = '/esp_thread_router_static/pages/index.html';
    this._frame = frame;
    root.append(frame);
  }

  _dark() {
    return Boolean(this._hass.themes && this._hass.themes.darkMode);
  }

  _theme() {
    const page = this._frame && this._frame.contentDocument;
    if (page && page.documentElement) page.documentElement.dataset.theme = this._dark() ? 'dark' : 'light';
  }

  // Without a visible sidebar, for example on a phone, there has to be a way back.
  _menu() {
    if (this._header && this._hass) {
      this._header.hidden = !(this._narrow || this._hass.dockedSidebar === 'always_hidden');
    }
  }

  async _api(path, options = {}) {
    const method = options.method || (options.json !== undefined ? 'POST' : 'GET');
    try {
      return await this._hass.callWS({ type: 'esp_thread_router/usb', path, method });
    } catch (e) {
      throw new Error((e && e.message) || 'Home Assistant did not answer.');
    }
  }
}

customElements.define('esp-thread-radio-panel', EspThreadRadioPanel);
