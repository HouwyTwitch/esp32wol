/* WOL Gateway web UI. Plain JavaScript, no dependencies.
 * All text coming from the device or the network is inserted with
 * textContent (see h()), never as HTML. */
'use strict';
(() => {
  const app = document.getElementById('app');

  /* ================================================================ DOM */

  const PROPS = new Set(['value', 'checked', 'disabled', 'selected', 'hidden', 'required', 'multiple']);
  function h(tag, props, ...kids) {
    const el = document.createElement(tag);
    if (props) {
      for (const [k, v] of Object.entries(props)) {
        if (v == null || v === false) continue;
        if (k === 'class') el.className = v;
        else if (k.startsWith('on') && typeof v === 'function') el.addEventListener(k.slice(2), v);
        else if (PROPS.has(k)) el[k] = v;
        else el.setAttribute(k, v === true ? '' : String(v));
      }
    }
    add(el, kids);
    return el;
  }
  function add(el, kids) {
    for (const c of kids.flat(Infinity)) {
      if (c == null || c === false) continue;
      el.append(c instanceof Node ? c : document.createTextNode(String(c)));
    }
    return el;
  }
  const $ = (sel, root = document) => root.querySelector(sel);

  const ICONS = {
    power: '<path d="M12 2v10"/><path d="M18.4 6.6a9 9 0 1 1-12.77.04"/>',
    desktop: '<rect x="2" y="3" width="20" height="14" rx="2"/><path d="M8 21h8M12 17v4"/>',
    laptop: '<rect x="4" y="4" width="16" height="11" rx="2"/><path d="M2 20h20"/>',
    server: '<rect x="3" y="3" width="18" height="7" rx="2"/><rect x="3" y="14" width="18" height="7" rx="2"/><path d="M7 6.5h.01M7 17.5h.01"/>',
    nas: '<rect x="4" y="2" width="16" height="20" rx="2"/><path d="M8 6h8M8 10h8"/><circle cx="12" cy="16" r="2"/>',
    tv: '<rect x="2" y="7" width="20" height="13" rx="2"/><path d="m17 2-5 5-5-5"/>',
    console: '<rect x="2" y="6" width="20" height="12" rx="6"/><path d="M6 12h4M8 10v4M15 11h.01M18 13h.01"/>',
    router: '<rect x="2" y="14" width="20" height="7" rx="2"/><path d="M6 17.5h.01M10 17.5h.01M17 14V9"/><path d="M13.5 7.5a5 5 0 0 1 7 0M11 5a8.5 8.5 0 0 1 12 0"/>',
    other: '<rect x="4" y="4" width="16" height="16" rx="2"/><rect x="9" y="9" width="6" height="6"/><path d="M9 1v3M15 1v3M9 20v3M15 20v3M20 9h3M20 14h3M1 9h3M1 14h3"/>',
    wifi: '<path d="M5 12.55a11 11 0 0 1 14.08 0M1.42 9a16 16 0 0 1 21.16 0M8.53 16.11a6 6 0 0 1 6.95 0M12 20h.01"/>',
    wifioff: '<path d="m2 2 20 20M8.5 16.4a5 5 0 0 1 7 0M5 12.9a10 10 0 0 1 5.2-2.7M19 12.9a10 10 0 0 0-2.1-1.5M2 8.8a15 15 0 0 1 4.2-2.6M22 8.8a15 15 0 0 0-11.3-3.7M12 20h.01"/>',
    globe: '<circle cx="12" cy="12" r="10"/><path d="M2 12h20M12 2a15.3 15.3 0 0 1 4 10 15.3 15.3 0 0 1-4 10 15.3 15.3 0 0 1-4-10 15.3 15.3 0 0 1 4-10z"/>',
    radar: '<circle cx="12" cy="12" r="2"/><path d="M16.24 7.76a6 6 0 0 1 0 8.49M7.76 16.24a6 6 0 0 1 0-8.49M19.07 4.93a10 10 0 0 1 0 14.14M4.93 19.07a10 10 0 0 1 0-14.14"/>',
    list: '<path d="M8 6h13M8 12h13M8 18h13M3 6h.01M3 12h.01M3 18h.01"/>',
    sliders: '<path d="M4 21v-7M4 10V3M12 21v-9M12 8V3M20 21v-5M20 12V3M1 14h6M9 8h6M17 16h6"/>',
    plus: '<path d="M12 5v14M5 12h14"/>',
    edit: '<path d="M17 3a2.83 2.83 0 1 1 4 4L7.5 20.5 2 22l1.5-5.5Z"/>',
    trash: '<path d="M3 6h18M8 6V4a2 2 0 0 1 2-2h4a2 2 0 0 1 2 2v2M19 6l-1 14a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2L5 6"/>',
    logout: '<path d="M9 21H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h4M16 17l5-5-5-5M21 12H9"/>',
    sun: '<circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M4.93 4.93l1.41 1.41M17.66 17.66l1.41 1.41M2 12h2M20 12h2M6.34 17.66l-1.41 1.41M19.07 4.93l-1.41 1.41"/>',
    moon: '<path d="M12 3a6 6 0 0 0 9 9 9 9 0 1 1-9-9Z"/>',
    refresh: '<path d="M21 12a9 9 0 1 1-3-6.7L21 8"/><path d="M21 3v5h-5"/>',
    x: '<path d="M18 6 6 18M6 6l12 12"/>',
    check: '<path d="M20 6 9 17l-5-5"/>',
    alert: '<path d="M10.29 3.86 1.82 18a2 2 0 0 0 1.71 3h16.94a2 2 0 0 0 1.71-3L13.71 3.86a2 2 0 0 0-3.42 0z"/><path d="M12 9v4M12 17h.01"/>',
    info: '<circle cx="12" cy="12" r="10"/><path d="M12 16v-4M12 8h.01"/>',
    lock: '<rect x="3" y="11" width="18" height="11" rx="2"/><path d="M7 11V7a5 5 0 0 1 10 0v4"/>',
    zap: '<path d="M13 2 3 14h9l-1 8 10-12h-9l1-8z"/>',
    upload: '<path d="M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4M17 8l-5-5-5 5M12 3v12"/>',
    download: '<path d="M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4M7 10l5 5 5-5M12 15V3"/>',
    external: '<path d="M15 3h6v6M10 14 21 3M18 13v6a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V8a2 2 0 0 1 2-2h6"/>',
    search: '<circle cx="11" cy="11" r="8"/><path d="m21 21-4.3-4.3"/>',
    eye: '<path d="M2 12s3-7 10-7 10 7 10 7-3 7-10 7-10-7-10-7Z"/><circle cx="12" cy="12" r="3"/>',
    copy: '<rect x="9" y="9" width="13" height="13" rx="2"/><path d="M5 15H4a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v1"/>',
    cpu: '<rect x="4" y="4" width="16" height="16" rx="2"/><rect x="9" y="9" width="6" height="6"/><path d="M9 1v3M15 1v3M9 20v3M15 20v3M20 9h3M20 14h3M1 9h3M1 14h3"/>',
    clock: '<circle cx="12" cy="12" r="10"/><path d="M12 6v6l4 2"/>',
    activity: '<path d="M22 12h-4l-3 9L9 3l-3 9H2"/>',
    link: '<path d="M10 13a5 5 0 0 0 7.54.54l3-3a5 5 0 0 0-7.07-7.07l-1.72 1.71"/><path d="M14 11a5 5 0 0 0-7.54-.54l-3 3a5 5 0 0 0 7.07 7.07l1.71-1.71"/>',
  };
  const SVGNS = 'http://www.w3.org/2000/svg';
  function icon(name, cls = '') {
    const s = document.createElementNS(SVGNS, 'svg');
    s.setAttribute('viewBox', '0 0 24 24');
    s.setAttribute('class', ('i ' + cls).trim());
    s.setAttribute('aria-hidden', 'true');
    s.innerHTML = ICONS[name] || ICONS.other;   // constant markup only
    return s;
  }

  /* ============================================================ helpers */

  function plural(n, one, few, many) {
    const m10 = n % 10, m100 = n % 100;
    if (m10 === 1 && m100 !== 11) return one;
    if (m10 >= 2 && m10 <= 4 && (m100 < 12 || m100 > 14)) return few;
    return many;
  }
  function ago(sec) {
    if (sec == null) return '';
    sec = Math.max(0, Math.round(sec));
    if (sec < 10) return 'только что';
    if (sec < 60) return `${sec} с назад`;
    const m = Math.floor(sec / 60);
    if (m < 60) return `${m} мин назад`;
    const hrs = Math.floor(m / 60);
    if (hrs < 24) return `${hrs} ч назад`;
    const d = Math.floor(hrs / 24);
    return `${d} ${plural(d, 'день', 'дня', 'дней')} назад`;
  }
  function duration(sec) {
    sec = Math.floor(sec || 0);
    const d = Math.floor(sec / 86400), hr = Math.floor(sec % 86400 / 3600), m = Math.floor(sec % 3600 / 60);
    if (d) return `${d} д ${hr} ч`;
    if (hr) return `${hr} ч ${m} мин`;
    if (m) return `${m} мин`;
    return `${sec} с`;
  }
  function bytes(n) {
    if (n == null) return '—';
    if (n >= 1048576) return (n / 1048576).toFixed(1) + ' МБ';
    return Math.round(n / 1024) + ' КБ';
  }
  function rssiLevel(rssi) {
    if (!rssi) return 0;
    return rssi >= -55 ? 4 : rssi >= -65 ? 3 : rssi >= -75 ? 2 : 1;
  }
  function bars(rssi) {
    return h('span', { class: `bars b${rssiLevel(rssi)}`, title: `${rssi} dBm` }, h('i'), h('i'), h('i'), h('i'));
  }
  const sleep = ms => new Promise(r => setTimeout(r, ms));

  async function copyText(text) {
    try {
      await navigator.clipboard.writeText(text);
    } catch {
      const ta = h('textarea', { class: 'hidden-copy' });
      ta.value = text;
      document.body.append(ta);
      ta.select();
      document.execCommand('copy');
      ta.remove();
    }
    toast('Скопировано');
  }

  /* ================================================================ API */

  class ApiError extends Error {
    constructor(status, message) { super(message); this.status = status; }
  }
  const ERRORS = {
    unauthorized: 'Требуется вход',
    csrf: 'Запрос отклонён',
    not_found: 'Не найдено',
    no_mem: 'Недостаточно памяти на устройстве',
  };
  async function api(method, url, body) {
    const opt = { method, credentials: 'same-origin', cache: 'no-store', headers: { 'X-Requested-With': 'wol' } };
    if (body !== undefined) {
      opt.headers['Content-Type'] = 'application/json';
      opt.body = JSON.stringify(body);
    }
    let res;
    try {
      res = await fetch(url, opt);
    } catch {
      throw new ApiError(0, 'Нет связи с устройством');
    }
    let data = null;
    try { data = await res.json(); } catch { /* empty body */ }
    if (!res.ok) {
      const code = (data && data.error) || `HTTP ${res.status}`;
      if (res.status === 401 && code === 'unauthorized') sessionLost();
      if (res.status === 403 && code === 'setup_required') boot();
      throw new ApiError(res.status, ERRORS[code] || code);
    }
    return data;
  }

  /* ============================================================== state */

  const S = {
    session: null,
    status: null,
    devices: [],
    sent: {},            // device id -> time the magic packet was sent
    viewTimers: [],
    viewCleanup: [],
    shellTimers: [],
    route: '',
  };
  function every(fn, ms, list = S.viewTimers) {
    const id = setInterval(() => { if (!document.hidden) fn(); }, ms);
    list.push(id);
    return id;
  }
  function clearTimers(list) { list.forEach(clearInterval); list.length = 0; }
  function clearView() {
    clearTimers(S.viewTimers);
    S.viewCleanup.splice(0).forEach(fn => fn());
  }
  function clearAll() { clearView(); clearTimers(S.shellTimers); }
  /* Call fn whenever /api/status was refreshed, while the current view is shown */
  function onStatus(fn) {
    document.addEventListener('wol-status', fn);
    S.viewCleanup.push(() => document.removeEventListener('wol-status', fn));
  }

  /* ============================================================ widgets */

  function toast(msg, type = 'ok') {
    const t = h('div', { class: `toast ${type}`, role: 'status' }, icon(type === 'ok' ? 'check' : type === 'info' ? 'info' : 'alert'), h('span', null, msg));
    $('#toasts').append(t);
    setTimeout(() => { t.classList.add('out'); setTimeout(() => t.remove(), 300); }, type === 'err' ? 5000 : 3200);
  }

  let uid = 0;
  function field(label, control, hint) {
    const input = control.input || control;
    if (!input.id) input.id = `f${++uid}`;
    return h('div', { class: 'field' }, h('label', { for: input.id }, label), control, hint ? h('div', { class: 'hint' }, hint) : null);
  }
  function input(props = {}) {
    return h('input', { class: 'input', type: 'text', autocomplete: 'off', spellcheck: 'false', ...props });
  }
  function passwordInput(props = {}) {
    const inp = input({ type: 'password', ...props });
    const btn = h('button', {
      type: 'button', class: 'icon-btn', 'aria-label': 'Показать или скрыть',
      onclick: () => { inp.type = inp.type === 'password' ? 'text' : 'password'; },
    }, icon('eye', 'sm'));
    const wrap = h('div', { class: 'input-wrap' }, inp, btn);
    wrap.input = inp;
    return wrap;
  }
  function switchEl(checked, label) {
    const inp = h('input', { type: 'checkbox', checked });
    const el = h('label', { class: 'switch' }, inp, h('span', { class: 'track' }), h('span', null, label));
    el.input = inp;
    return el;
  }
  function button(label, props = {}, ico) {
    return h('button', { type: 'button', class: 'btn', ...props }, ico ? icon(ico) : null, label);
  }
  async function busy(btn, fn) {
    const old = [...btn.childNodes];
    btn.disabled = true;
    btn.replaceChildren(h('span', { class: 'spinner sm' }), ...old.filter(n => n.nodeType === 3));
    try { return await fn(); } finally { btn.disabled = false; btn.replaceChildren(...old); }
  }
  function callout(type, ico, ...content) {
    return h('div', { class: `callout ${type}` }, icon(ico), h('div', { class: 'grow' }, ...content));
  }
  function emptyState(ico, title, text, ...actions) {
    return h('div', { class: 'card empty' }, h('div', { class: 'big-ico' }, icon(ico)), h('h3', null, title),
      text ? h('p', null, text) : null, actions.length ? h('div', { class: 'row' }, ...actions) : null);
  }

  function openModal(title, body, opts = {}) {
    let onKey;
    const close = () => { bd.remove(); document.removeEventListener('keydown', onKey); if (opts.onclose) opts.onclose(); };
    onKey = e => { if (e.key === 'Escape') close(); };
    const card = h('div', { class: `card modal ${opts.size || ''}`, role: 'dialog', 'aria-modal': 'true', 'aria-label': title },
      h('div', { class: 'card-head' }, h('h3', null, title),
        h('button', { type: 'button', class: 'icon-btn', 'aria-label': 'Закрыть', onclick: close }, icon('x'))),
      body);
    const bd = h('div', { class: 'modal-backdrop', onmousedown: e => { if (e.target === bd) close(); } }, card);
    document.body.append(bd);
    document.addEventListener('keydown', onKey);
    setTimeout(() => {
      if (card.contains(document.activeElement)) return;   // the user is already typing
      const f = card.querySelector('input:not([type=checkbox]):not([type=radio]), select');
      if (f) f.focus();
    }, 40);
    return { close, card };
  }

  function confirmDialog(title, text, okLabel = 'Подтвердить', danger = false) {
    return new Promise(resolve => {
      let done = false;
      const finish = v => { if (!done) { done = true; resolve(v); } };
      const m = openModal(title, h('div', { class: 'form' },
        h('p', { class: 'muted' }, text),
        h('div', { class: 'form-actions' },
          button('Отмена', { onclick: () => { finish(false); m.close(); } }),
          button(okLabel, { class: danger ? 'btn danger' : 'btn primary', onclick: () => { finish(true); m.close(); } }))),
      { size: 'sm', onclose: () => finish(false) });
    });
  }

  /* ============================================================== theme */

  const THEME_KEY = 'wol-theme';
  function applyTheme(t) {
    if (t) document.documentElement.dataset.theme = t;
    else delete document.documentElement.dataset.theme;
    const meta = $('meta[name="theme-color"]');
    if (meta) meta.content = currentTheme() === 'light' ? '#f4f6fb' : '#0b0f17';
  }
  function currentTheme() {
    return document.documentElement.dataset.theme || (matchMedia('(prefers-color-scheme: light)').matches ? 'light' : 'dark');
  }
  function toggleTheme() {
    const next = currentTheme() === 'dark' ? 'light' : 'dark';
    applyTheme(next);
    try { localStorage.setItem(THEME_KEY, next); } catch { /* private mode */ }
    document.querySelectorAll('.theme-btn').forEach(b => b.replaceChildren(icon(next === 'dark' ? 'sun' : 'moon')));
  }
  try { applyTheme(localStorage.getItem(THEME_KEY)); } catch { applyTheme(null); }

  /* =============================================================== boot */

  async function boot() {
    clearAll();
    try {
      S.session = await api('GET', '/api/session');
    } catch (e) {
      app.className = 'boot';
      app.replaceChildren(h('div', { class: 'card empty' }, h('div', { class: 'big-ico' }, icon('wifioff')),
        h('h3', null, 'Устройство недоступно'), h('p', null, e.message),
        h('div', { class: 'row' }, button('Повторить', { class: 'btn primary', onclick: boot }, 'refresh'))));
      return;
    }
    app.className = '';
    if (S.session.setup_required) return viewSetup();
    if (!S.session.authenticated) return viewLogin();
    renderShell();
  }

  let lostShown = false;
  function sessionLost() {
    if (lostShown) return;
    lostShown = true;
    clearAll();
    viewLogin('Сессия завершена, войдите снова');
  }

  /* ============================================================== login */

  function brandLogo() {
    return h('div', { class: 'logo' }, icon('power'));
  }

  function viewLogin(message) {
    clearAll();
    const user = input({ autocomplete: 'username', value: '', required: true, autocapitalize: 'none' });
    const pass = passwordInput({ autocomplete: 'current-password', required: true });
    const remember = h('input', { type: 'checkbox', checked: true });
    const err = h('div', { class: 'error-text' }, message || '');
    const submit = h('button', { type: 'submit', class: 'btn primary block' }, 'Войти');
    const form = h('form', {
      class: 'form',
      onsubmit: async e => {
        e.preventDefault();
        err.textContent = '';
        await busy(submit, async () => {
          try {
            await api('POST', '/api/login', { username: user.value.trim(), password: pass.input.value, remember: remember.checked });
            lostShown = false;
            boot();
          } catch (ex) {
            err.textContent = ex.message;
            pass.input.select();
          }
        });
      },
    },
    field('Имя пользователя', user),
    field('Пароль', pass),
    h('label', { class: 'check' }, remember, 'Запомнить меня'),
    err,
    submit);

    app.replaceChildren(h('div', { class: 'auth-wrap' },
      h('div', { class: 'card auth-card' },
        h('div', { class: 'auth-head' }, brandLogo(), h('h2', null, 'WOL Gateway'),
          h('p', { class: 'mono' }, (S.session && S.session.hostname) || '')),
        form)));
    setTimeout(() => user.focus(), 50);
  }

  /* ============================================================== setup */

  const WIFI_REASONS = {
    2: 'Ошибка аутентификации — проверьте пароль',
    15: 'Неверный пароль Wi-Fi',
    202: 'Неверный пароль Wi-Fi',
    204: 'Неверный пароль Wi-Fi',
    201: 'Сеть не найдена — проверьте имя сети',
    205: 'Не удалось подключиться',
    210: 'Сеть использует несовместимый тип защиты',
    211: 'Сеть использует несовместимый тип защиты',
  };

  function viewSetup() {
    clearAll();
    const st = {
      step: 0, username: 'admin', password: '', password2: '',
      hostname: (S.session && S.session.hostname) || 'esp32-wol',
      ssid: '', wpass: '', ts_enabled: false, ts_authkey: '', networks: null,
    };
    const card = h('div', { class: 'card auth-card wide' });
    app.replaceChildren(h('div', { class: 'auth-wrap' }, card));

    const head = () => h('div', { class: 'auth-head' }, brandLogo(), h('h2', null, 'Первоначальная настройка'),
      h('p', null, 'Три шага — и устройство готово будить ваши компьютеры'));
    const steps = () => h('div', { class: 'steps' }, ['Учётная запись', 'Wi-Fi', 'Tailscale'].map((t, i) =>
      h('div', { class: i < st.step ? 'done' : i === st.step ? 'active' : '' }, t)));
    const draw = () => card.replaceChildren(head(), steps(), [stepAccount, stepWifi, stepTailscale][st.step]());

    function stepAccount() {
      const user = input({ value: st.username, autocomplete: 'username', autocapitalize: 'none' });
      const p1 = passwordInput({ value: st.password, autocomplete: 'new-password' });
      const p2 = passwordInput({ value: st.password2, autocomplete: 'new-password' });
      const host = input({ value: st.hostname, autocapitalize: 'none' });
      const err = h('div', { class: 'error-text' });
      return h('form', {
        class: 'form',
        onsubmit: e => {
          e.preventDefault();
          st.username = user.value.trim(); st.password = p1.input.value; st.password2 = p2.input.value;
          st.hostname = host.value.trim().toLowerCase();
          if (!/^[A-Za-z0-9._-]{1,32}$/.test(st.username)) return (err.textContent = 'Имя пользователя: латиница, цифры, точка, дефис, подчёркивание');
          if (st.password.length < 8) return (err.textContent = 'Пароль — минимум 8 символов');
          if (st.password !== st.password2) return (err.textContent = 'Пароли не совпадают');
          if (!/^[a-z0-9]([a-z0-9-]{0,30}[a-z0-9])?$/.test(st.hostname)) return (err.textContent = 'Имя устройства: строчная латиница, цифры и дефис');
          st.step = 1;
          draw();
        },
      },
      field('Имя администратора', user),
      h('div', { class: 'form-grid' }, field('Пароль', p1), field('Повтор пароля', p2)),
      field('Имя устройства в сети', host, 'Будет доступно как http://<имя>.local и в Tailscale'),
      callout('', 'lock', h('span', null, 'Этот же пароль защитит резервную точку доступа, которая включается, если Wi-Fi недоступен.')),
      err,
      h('div', { class: 'form-actions' }, h('button', { type: 'submit', class: 'btn primary' }, 'Далее')));
    }

    function stepWifi() {
      const ssid = input({ value: st.ssid, placeholder: 'Имя сети (SSID)' });
      const pass = passwordInput({ value: st.wpass, autocomplete: 'off', placeholder: 'Пусто для открытой сети' });
      const list = h('div', { class: 'net-list' });
      const err = h('div', { class: 'error-text' });
      const refresh = button('Обновить', { class: 'btn sm ghost' }, 'refresh');

      const drawList = () => {
        if (!st.networks) { list.replaceChildren(h('div', { class: 'muted small' }, h('span', { class: 'spinner sm' }), ' Поиск сетей…')); return; }
        if (!st.networks.length) { list.replaceChildren(h('div', { class: 'muted small' }, 'Сети не найдены')); return; }
        list.replaceChildren(...st.networks.map(n => h('button', {
          type: 'button', class: `net-item ${n.ssid === ssid.value ? 'selected' : ''}`,
          onclick: () => { ssid.value = n.ssid; drawList(); pass.input.focus(); },
        }, icon(n.secure ? 'lock' : 'wifi', 'sm'), h('span', { class: 'name' }, n.ssid), bars(n.rssi))));
      };
      const scan = async () => {
        st.networks = null; drawList();
        try {
          const r = await api('GET', '/api/wifi/scan');
          st.networks = r.networks.sort((a, b) => b.rssi - a.rssi);
        } catch (e) { st.networks = []; err.textContent = e.message; }
        drawList();
      };
      refresh.addEventListener('click', scan);
      ssid.addEventListener('input', drawList);
      if (!st.networks) scan(); else drawList();

      return h('form', {
        class: 'form',
        onsubmit: e => {
          e.preventDefault();
          st.ssid = ssid.value.trim(); st.wpass = pass.input.value;
          if (!st.ssid) return (err.textContent = 'Выберите или введите сеть');
          if (st.wpass && (st.wpass.length < 8 || st.wpass.length > 63)) return (err.textContent = 'Пароль Wi-Fi: от 8 до 63 символов');
          st.step = 2;
          draw();
        },
      },
      h('div', { class: 'card-head' }, h('div', null, h('h3', null, 'Домашняя сеть'), h('div', { class: 'sub' }, 'ESP32-S3 работает только в диапазоне 2,4 ГГц')), refresh),
      list,
      field('Сеть', ssid),
      field('Пароль', pass),
      err,
      h('div', { class: 'form-actions' },
        button('Назад', { onclick: () => { st.ssid = ssid.value; st.wpass = pass.input.value; st.step = 0; draw(); } }),
        h('button', { type: 'submit', class: 'btn primary' }, 'Далее')));
    }

    function stepTailscale() {
      const sw = switchEl(st.ts_enabled, 'Подключить к Tailscale');
      const key = passwordInput({ value: st.ts_authkey, placeholder: 'tskey-auth-…', class: 'input mono' });
      const err = h('div', { class: 'error-text' });
      const submit = h('button', { type: 'submit', class: 'btn primary' }, 'Завершить');
      const keyField = field('Ключ авторизации', key, 'Оставьте пустым, чтобы войти по ссылке из панели после подключения');
      const sync = () => keyField.classList.toggle('hidden', !sw.input.checked);
      sw.input.addEventListener('change', sync);
      sync();

      return h('form', {
        class: 'form',
        onsubmit: async e => {
          e.preventDefault();
          st.ts_enabled = sw.input.checked; st.ts_authkey = key.input.value.trim();
          err.textContent = '';
          await busy(submit, async () => {
            try {
              await api('POST', '/api/setup', {
                username: st.username, password: st.password, hostname: st.hostname,
                wifi_ssid: st.ssid, wifi_pass: st.wpass,
                ts_enabled: st.ts_enabled, ts_authkey: st.ts_enabled ? st.ts_authkey : '',
              });
              connecting();
            } catch (ex) { err.textContent = ex.message; }
          });
        },
      },
      h('p', { class: 'muted' }, 'Tailscale даёт доступ к панели из любой точки мира без проброса портов. Можно настроить позже.'),
      sw,
      keyField,
      callout('', 'info', h('span', null, 'Ключ создаётся в админ-панели Tailscale: Settings → Keys → Generate auth key. Рекомендуется многоразовый ключ (Reusable); для устройства отключите срок действия ключа узла (Disable key expiry).')),
      err,
      h('div', { class: 'form-actions' },
        button('Назад', { onclick: () => { st.ts_enabled = sw.input.checked; st.ts_authkey = key.input.value; st.step = 1; draw(); } }),
        submit));
    }

    async function connecting() {
      const started = Date.now();
      const body = h('div', { class: 'big-status' });
      card.replaceChildren(head(), body);
      let hadError = false;
      for (;;) {
        let status = null;
        try { status = await api('GET', '/api/status'); } catch { hadError = true; }
        const w = status && status.wifi;
        if (w && w.connected) {
          const lan = `http://${w.ip}/`;
          const mdns = `http://${status.device.hostname}.local/`;
          body.replaceChildren(
            h('div', { class: 'ring' }, icon('check')),
            h('h3', null, `Подключено к «${w.ssid}»`),
            h('p', { class: 'muted' }, 'Адреса панели управления в домашней сети:'),
            h('div', { class: 'linkbox' }, h('a', { href: lan }, lan), h('button', { type: 'button', class: 'icon-btn', 'aria-label': 'Копировать', onclick: () => copyText(lan) }, icon('copy', 'sm'))),
            h('div', { class: 'linkbox' }, h('a', { href: mdns }, mdns), h('button', { type: 'button', class: 'icon-btn', 'aria-label': 'Копировать', onclick: () => copyText(mdns) }, icon('copy', 'sm'))),
            callout('', 'info', h('span', null, `Точка доступа ${w.ap_ssid || ''} отключится через несколько минут. Подключите телефон или компьютер к домашней сети и откройте адрес выше.`)),
            button('Открыть панель', { class: 'btn primary block', onclick: () => { location.hash = '#/devices'; boot(); } }));
          return;
        }
        const waited = (Date.now() - started) / 1000;
        const reason = w && w.last_reason ? (WIFI_REASONS[w.last_reason] || `Код ошибки ${w.last_reason}`) : '';
        body.replaceChildren(
          h('div', { class: 'spinner' }),
          h('h3', null, `Подключение к «${st.ssid}»…`),
          h('p', { class: 'muted' }, hadError ? 'Связь с точкой доступа кратковременно прерывалась — это нормально при переключении канала.' : 'Обычно это занимает 5–15 секунд.'),
          waited > 40 && reason ? callout('warn', 'alert', h('span', null, reason),
            h('div', null, button('Изменить настройки Wi-Fi', { class: 'btn sm', onclick: () => { location.hash = '#/settings'; boot(); } }))) : null);
        await sleep(2000);
      }
    }

    draw();
  }

  /* ============================================================== shell */

  const ROUTES = {
    devices: { title: 'Устройства', icon: 'power', render: viewDevices },
    network: { title: 'Сеть', icon: 'radar', render: viewNetwork },
    tailscale: { title: 'Tailscale', icon: 'globe', render: viewTailscale },
    log: { title: 'Журнал', icon: 'list', render: viewLog },
    settings: { title: 'Настройки', icon: 'sliders', render: viewSettings },
  };
  let shell = null;

  function renderShell() {
    const navLinks = cls => Object.entries(ROUTES).map(([key, r]) =>
      h('a', { href: `#/${key}`, 'data-route': key, class: cls }, icon(r.icon), h('span', null, r.title)));
    const themeBtn = () => h('button', { type: 'button', class: 'icon-btn theme-btn', title: 'Тема', 'aria-label': 'Сменить тему', onclick: toggleTheme },
      icon(currentTheme() === 'dark' ? 'sun' : 'moon'));
    const logoutBtn = () => h('button', { type: 'button', class: 'icon-btn', title: 'Выйти', 'aria-label': 'Выйти', onclick: logout }, icon('logout'));

    shell = {
      title: h('div', { class: 'title' }),
      chips: h('div', { class: 'chips' }),
      view: h('section', { class: 'view' }),
    };
    const sidebar = h('aside', { class: 'sidebar' },
      h('div', { class: 'brand' }, brandLogo(), h('div', null, h('div', { class: 'brand-name' }, 'WOL Gateway'),
        h('div', { class: 'brand-host' }, S.session.hostname))),
      h('nav', { class: 'nav' }, navLinks('')),
      h('div', { class: 'sidebar-foot' }, themeBtn(), logoutBtn()));
    const topbar = h('header', { class: 'topbar' },
      h('div', { class: 'mobile-brand' }, brandLogo(), h('span', null, 'WOL')),
      shell.title, shell.chips,
      h('div', { class: 'topbar-tools' }, themeBtn(), logoutBtn()));
    const tabbar = h('nav', { class: 'tabbar' }, navLinks(''));
    app.replaceChildren(h('div', { class: 'layout' }, sidebar, h('main', { class: 'main' }, topbar, shell.view), tabbar));

    refreshStatus();
    every(refreshStatus, 10000, S.shellTimers);
    route();
  }

  async function logout() {
    try { await api('POST', '/api/logout'); } catch { /* ignore */ }
    S.session.authenticated = false;
    viewLogin();
  }

  function route() {
    if (!shell) return;
    let key = (location.hash.match(/^#\/(\w+)/) || [])[1];
    if (!ROUTES[key]) key = 'devices';
    S.route = key;
    clearView();
    document.querySelectorAll('[data-route]').forEach(a => a.classList.toggle('active', a.dataset.route === key));
    shell.title.textContent = ROUTES[key].title;
    document.title = `${ROUTES[key].title} · WOL Gateway`;
    shell.view.replaceChildren();
    window.scrollTo(0, 0);
    ROUTES[key].render(shell.view);
  }
  window.addEventListener('hashchange', () => { if (shell && S.session && S.session.authenticated) route(); });

  async function refreshStatus() {
    try {
      S.status = await api('GET', '/api/status');
    } catch { return; }
    drawChips();
    document.dispatchEvent(new CustomEvent('wol-status'));
  }

  function tsInfo(t) {
    if (!t || !t.enabled) return { cls: '', text: 'Tailscale выкл.', short: 'Выключен' };
    switch (t.state) {
      case 'connected': return { cls: 'ok', text: t.ip || 'Подключено', short: 'Подключено' };
      case 'needs_login': return { cls: 'err', text: 'Нужен вход', short: 'Нужен вход' };
      case 'auth_failed': return { cls: 'err', text: 'Ключ отклонён', short: 'Ключ отклонён' };
      case 'error': return { cls: 'err', text: 'Ошибка', short: 'Ошибка' };
      case 'waiting_network': return { cls: 'warn', text: 'Ждёт сеть', short: 'Ожидание сети' };
      case 'reconnecting': return { cls: 'warn', text: 'Переподключение', short: 'Переподключение' };
      default: return { cls: 'warn', text: 'Подключение…', short: 'Подключение…' };
    }
  }

  function drawChips() {
    if (!shell || !S.status) return;
    const w = S.status.wifi, t = S.status.tailscale;
    const wifiChip = w.connected
      ? h('span', { class: 'chip ok', title: `${w.ssid} · ${w.rssi} dBm · ${w.ip}` }, icon('wifi'), h('span', { class: 'lbl' }, w.ssid))
      : w.ap_active
        ? h('span', { class: 'chip warn', title: 'Включена точка доступа' }, icon('wifi'), h('span', { class: 'lbl' }, w.ap_ssid))
        : h('span', { class: 'chip err' }, icon('wifioff'), h('span', { class: 'lbl' }, 'Нет Wi-Fi'));
    const ti = tsInfo(t);
    const tsChip = h('a', { class: `chip ${ti.cls}`, href: '#/tailscale', title: 'Tailscale' }, icon('globe'), h('span', { class: 'lbl' }, ti.text));
    shell.chips.replaceChildren(wifiChip, tsChip);
  }

  function pageHead(title, sub, ...actions) {
    return h('div', { class: 'page-head' }, h('div', null, h('h2', null, title), sub ? h('p', null, sub) : null),
      actions.length ? h('div', { class: 'actions' }, ...actions) : null);
  }

  /* ============================================================ devices */

  const DEVICE_ICONS = { desktop: 'Компьютер', laptop: 'Ноутбук', server: 'Сервер', nas: 'NAS', tv: 'ТВ', console: 'Приставка', router: 'Сетевое', other: 'Другое' };

  function viewDevices(root) {
    const sub = h('span');
    const summary = h('div', { class: 'summary' });
    const grid = h('div', { class: 'grid' });
    root.append(
      pageHead('Устройства', sub,
        button('Разбудить по MAC', { onclick: () => quickWakeModal() }, 'zap'),
        button('Добавить', { class: 'btn primary', onclick: () => deviceModal(null, {}, load) }, 'plus')),
      summary, grid);

    const drawSummary = () => {
      const st = S.status;
      if (!st) return;
      const w = st.wifi, t = st.tailscale, ti = tsInfo(t);
      const stat = (ico, cls, k, v) => h('div', { class: 'card stat' }, h('div', { class: `ico ${cls}` }, icon(ico)), h('div', null, h('div', { class: 'k' }, k), h('div', { class: 'v' }, v)));
      summary.replaceChildren(
        stat('wifi', w.connected ? 'ok' : 'err', 'Wi-Fi', w.connected ? w.ip : 'Нет подключения'),
        stat('globe', ti.cls, 'Tailscale', t.enabled ? (t.state === 'connected' ? t.ip : ti.short) : 'Выключен'),
        stat('activity', '', 'В сети', `${st.devices.online} из ${st.devices.total}`),
        stat('clock', '', 'Работает', duration(st.device.uptime)));
    };

    const draw = () => {
      const devs = S.devices;
      const online = devs.filter(d => d.state === 'online').length;
      sub.textContent = devs.length ? `${online} из ${devs.length} в сети` : 'Компьютеры, которые можно разбудить';
      if (!devs.length) {
        grid.replaceChildren();
        grid.className = '';
        grid.append(emptyState('power', 'Пока нет устройств',
          'Найдите компьютеры в локальной сети сканированием или добавьте вручную по MAC-адресу. Не забудьте включить Wake-on-LAN в BIOS/UEFI и в настройках сетевой карты.',
          button('Сканировать сеть', { class: 'btn primary', onclick: () => { location.hash = '#/network'; } }, 'radar'),
          button('Добавить вручную', { onclick: () => deviceModal(null, {}, load) }, 'plus')));
        return;
      }
      grid.className = 'grid';
      grid.replaceChildren(...devs.map(deviceCard));
    };

    const deviceCard = d => {
      const sentRecently = S.sent[d.id] && Date.now() - S.sent[d.id] < 4000;
      const waking = d.waking;
      const state = d.state === 'online' ? 'online' : waking ? 'waking' : d.state;
      let statusEl;
      if (d.state === 'online') {
        statusEl = [h('span', { class: 'dot ok' }), h('span', null, 'В сети'), d.rtt ? h('span', { class: 'muted' }, `${d.rtt} мс`) : null];
      } else if (waking) {
        statusEl = [h('span', { class: 'dot warn' }), h('span', null, 'Пробуждение…')];
      } else if (d.state === 'offline') {
        statusEl = [h('span', { class: 'dot' }), h('span', null, 'Не в сети'), d.seen_ago != null ? h('span', { class: 'muted' }, `был ${ago(d.seen_ago)}`) : null];
      } else {
        statusEl = [h('span', { class: 'dot' }), h('span', { class: 'muted' }, d.ip || d.seen_ip ? 'Проверка…' : 'Нет IP для проверки статуса')];
      }
      const wakeBtn = h('button', {
        type: 'button', class: `btn wake ${sentRecently ? 'sent' : 'primary'}`,
        onclick: () => wakeDevice(d, wakeBtn),
      }, icon(sentRecently ? 'check' : 'power'), sentRecently ? 'Пакет отправлен' : 'Разбудить');
      const addr = d.ip || d.seen_ip;
      return h('article', { class: `card device-card ${state}` },
        h('div', { class: 'dc-top' },
          h('div', { class: 'dc-icon' }, icon(d.icon)),
          h('div', { class: 'dc-info' }, h('div', { class: 'dc-name', title: d.name }, d.name),
            h('div', { class: 'dc-meta' }, d.mac),
            addr ? h('div', { class: 'dc-meta' }, addr) : null),
          h('div', { class: 'dc-tools' },
            h('button', { type: 'button', class: 'icon-btn', title: 'Изменить', 'aria-label': `Изменить ${d.name}`, onclick: () => deviceModal(d, {}, load) }, icon('edit', 'sm')),
            h('button', { type: 'button', class: 'icon-btn danger', title: 'Удалить', 'aria-label': `Удалить ${d.name}`, onclick: () => deleteDevice(d) }, icon('trash', 'sm')))),
        h('div', { class: 'dc-status' }, statusEl, d.wake_ago != null ? [h('span', { class: 'sep' }, '·'), h('span', { class: 'muted' }, `разбужен ${ago(d.wake_ago)}`)] : null),
        wakeBtn);
    };

    async function wakeDevice(d, btn) {
      await busy(btn, async () => {
        try {
          await api('POST', `/api/devices/${d.id}/wake`);
          S.sent[d.id] = Date.now();
          toast(`Magic-пакет отправлен: ${d.name}`);
        } catch (e) { toast(e.message, 'err'); }
      });
      load();
      setTimeout(draw, 4200);
    }

    async function deleteDevice(d) {
      if (!await confirmDialog('Удалить устройство?', `«${d.name}» будет удалено из списка.`, 'Удалить', true)) return;
      try {
        await api('DELETE', `/api/devices/${d.id}`);
        toast('Устройство удалено');
        load();
      } catch (e) { toast(e.message, 'err'); }
    }

    async function load() {
      try {
        const r = await api('GET', '/api/devices');
        S.devices = r.devices;
        draw();
      } catch (e) {
        if (e.status !== 401) grid.replaceChildren(callout('err', 'alert', h('span', null, e.message)));
      }
    }

    onStatus(drawSummary);

    if (S.devices.length) draw();
    drawSummary();
    load();
    every(load, 5000);
  }

  function guessIcon(host) {
    const v = (host.vendor || '').toLowerCase();
    if (host.gateway) return 'router';
    if (/synology|qnap|western digital/.test(v)) return 'nas';
    if (/sony|nintendo|valve|microsoft/.test(v)) return 'console';
    if (/tcl|hisense|philips|roku|lg|samsung/.test(v)) return 'tv';
    if (/supermicro|dell|hp|lenovo/.test(v) && /server/i.test(host.name || '')) return 'server';
    if (/apple|azurewave|liteon|lite-on|intel/.test(v)) return 'laptop';
    return 'desktop';
  }

  function deviceModal(dev, prefill = {}, onSaved) {
    const d = dev || { name: '', mac: '', ip: '', target: '', port: 9, secureon: '', icon: 'desktop', ...prefill };
    const name = input({ value: d.name, maxlength: 47, placeholder: 'Например, Рабочий ПК' });
    const mac = input({ value: d.mac, class: 'input mono', placeholder: 'AA:BB:CC:DD:EE:FF', autocapitalize: 'characters' });
    const ip = input({ value: d.ip, class: 'input mono', placeholder: '192.168.1.20', inputmode: 'decimal' });
    const target = input({ value: d.target, class: 'input mono', placeholder: 'авто: 255.255.255.255' });
    const port = input({ value: d.port || 9, type: 'number', min: 1, max: 65535, class: 'input mono' });
    const secureon = input({ value: d.secureon, class: 'input mono', placeholder: 'не используется' });
    const picker = h('div', { class: 'icon-picker', role: 'radiogroup', 'aria-label': 'Иконка' },
      Object.entries(DEVICE_ICONS).map(([key, label]) => h('label', { title: label },
        h('input', { type: 'radio', name: 'icon', value: key, checked: key === (d.icon || 'desktop'), 'aria-label': label }),
        h('span', null, icon(key)))));
    const err = h('div', { class: 'error-text' });
    const submit = h('button', { type: 'submit', class: 'btn primary' }, dev ? 'Сохранить' : 'Добавить');
    let modal;
    const form = h('form', {
      class: 'form',
      onsubmit: async e => {
        e.preventDefault();
        err.textContent = '';
        const body = {
          name: name.value.trim(), mac: mac.value.trim(), ip: ip.value.trim(), target: target.value.trim(),
          port: parseInt(port.value, 10) || 9, secureon: secureon.value.trim(),
          icon: (picker.querySelector('input:checked') || {}).value || 'desktop',
        };
        await busy(submit, async () => {
          try {
            if (dev) await api('PUT', `/api/devices/${dev.id}`, body);
            else await api('POST', '/api/devices', body);
            toast(dev ? 'Изменения сохранены' : `«${body.name}» добавлен`);
            modal.close();
            if (onSaved) onSaved();
          } catch (ex) { err.textContent = ex.message; }
        });
      },
    },
    field('Название', name),
    field('MAC-адрес', mac, 'Адрес сетевой карты, на которой включён Wake-on-LAN'),
    field('IP-адрес', ip, 'Необязательно: нужен для отображения статуса «в сети»'),
    h('div', { class: 'field' }, h('span', { class: 'label' }, 'Иконка'), picker),
    h('details', { class: 'more', open: !!(d.target || d.secureon || (d.port && d.port !== 9)) },
      h('summary', null, 'Дополнительно'),
      h('div', { class: 'form' },
        field('Адрес рассылки', target, 'Широковещательный адрес другой подсети или хост для направленной отправки'),
        h('div', { class: 'form-grid' }, field('UDP-порт', port), field('Пароль SecureOn', secureon)))),
    err,
    h('div', { class: 'form-actions' }, button('Отмена', { onclick: () => modal.close() }), submit));
    modal = openModal(dev ? 'Изменить устройство' : 'Новое устройство', form);
  }

  function quickWakeModal(prefill = {}) {
    const mac = input({ value: prefill.mac || '', class: 'input mono', placeholder: 'AA:BB:CC:DD:EE:FF' });
    const target = input({ class: 'input mono', placeholder: 'авто: 255.255.255.255' });
    const port = input({ value: 9, type: 'number', min: 1, max: 65535, class: 'input mono' });
    const err = h('div', { class: 'error-text' });
    const submit = h('button', { type: 'submit', class: 'btn primary' }, icon('power'), 'Отправить');
    let modal;
    const form = h('form', {
      class: 'form',
      onsubmit: async e => {
        e.preventDefault();
        err.textContent = '';
        await busy(submit, async () => {
          try {
            await api('POST', '/api/wol', { mac: mac.value.trim(), target: target.value.trim(), port: parseInt(port.value, 10) || 9 });
            toast(`Magic-пакет отправлен на ${mac.value.trim().toUpperCase()}`);
            modal.close();
          } catch (ex) { err.textContent = ex.message; }
        });
      },
    },
    field('MAC-адрес', mac),
    h('details', { class: 'more' }, h('summary', null, 'Дополнительно'),
      h('div', { class: 'form' }, h('div', { class: 'form-grid' }, field('Адрес рассылки', target), field('UDP-порт', port)))),
    err,
    h('div', { class: 'form-actions' }, button('Отмена', { onclick: () => modal.close() }), submit));
    modal = openModal('Разбудить по MAC-адресу', form, { size: 'sm' });
  }

  /* ============================================================ network */

  function viewNetwork(root) {
    const sub = h('span', null, 'Поиск устройств в локальной сети (ARP)');
    const scanBtn = button('Сканировать', { class: 'btn primary' }, 'radar');
    const progressCard = h('div', { class: 'card hidden' });
    const search = input({ placeholder: 'Поиск по имени, IP, MAC или производителю', type: 'search' });
    const toolbar = h('div', { class: 'toolbar hidden' },
      h('div', { class: 'input-wrap search' }, icon('search', 'sm'), search));
    const listCard = h('div');
    root.append(pageHead('Локальная сеть', sub, scanBtn), progressCard, toolbar, listCard);

    let scan = null;
    let pollId = null;

    const drawProgress = () => {
      if (!scan || !scan.running) { progressCard.classList.add('hidden'); return; }
      progressCard.classList.remove('hidden');
      const sweep = scan.state === 'sweep';
      const pct = scan.total ? Math.round(scan.done / scan.total * 100) : 0;
      const bar = h('div');
      bar.style.width = `${pct}%`;
      progressCard.replaceChildren(
        h('div', { class: 'card-head' },
          h('div', null, h('h3', null, sweep ? 'Сканирование сети…' : 'Определение имён устройств…'),
            h('div', { class: 'sub' }, sweep ? `Проверено ${scan.done} из ${scan.total} адресов · найдено ${scan.hosts.length}` : `Найдено устройств: ${scan.hosts.length}`)),
          h('span', { class: 'spinner sm' })),
        h('div', { class: `progress ${sweep ? '' : 'indeterminate'}` }, bar));
    };

    const row = host => {
      const saved = host.device_id != null;
      const ico = host.self ? 'cpu' : host.gateway ? 'router' : guessIcon(host);
      const badges = [
        host.self ? h('span', { class: 'badge accent' }, 'Это устройство') : null,
        host.gateway ? h('span', { class: 'badge' }, 'Шлюз') : null,
        saved ? h('span', { class: 'badge ok' }, 'Сохранено') : null,
      ];
      const actions = host.self ? [] : [
        h('button', { type: 'button', class: 'icon-btn', title: 'Разбудить', 'aria-label': `Разбудить ${host.ip}`, onclick: e => wakeHost(host, e.currentTarget) }, icon('power', 'sm')),
        saved ? null : button('Добавить', { class: 'btn sm', onclick: () => deviceModal(null, { name: host.name || host.vendor || '', mac: host.mac, ip: host.ip, icon: ico === 'cpu' ? 'other' : ico }, () => refresh(false)) }, 'plus'),
      ];
      return h('div', { class: 'row-item' },
        h('div', { class: `avatar ${saved ? 'ok' : ''}` }, icon(ico)),
        h('div', { class: 'cell-main' },
          h('div', { class: 't1' }, h('span', null, host.name || 'Без имени'), badges),
          h('div', { class: 't2' }, host.vendor || 'Производитель неизвестен'),
          h('div', { class: 't2 mono mobile-only' }, `${host.ip} · ${host.mac}`)),
        h('div', { class: 'col-ip mono' }, host.ip),
        h('div', { class: 'col-mac mono muted small' }, host.mac),
        h('div', { class: 'cell-actions' }, actions));
    };

    const drawList = () => {
      if (!scan || (!scan.hosts.length && !scan.running)) {
        toolbar.classList.add('hidden');
        const subnet = S.status && S.status.wifi.connected ? `${S.status.wifi.ip} / ${S.status.wifi.netmask}` : '';
        listCard.replaceChildren(emptyState('radar', 'Сеть ещё не сканировалась',
          `Устройство опросит все адреса своей подсети${subnet ? ` (${subnet})` : ''} и покажет найденные компьютеры с MAC-адресами. Это занимает 10–30 секунд.`,
          button('Начать сканирование', { class: 'btn primary', onclick: start }, 'radar')));
        return;
      }
      toolbar.classList.remove('hidden');
      const q = search.value.trim().toLowerCase();
      const hosts = scan.hosts.filter(x => !q || [x.name, x.ip, x.mac, x.vendor].some(v => (v || '').toLowerCase().includes(q)));
      const list = h('div', { class: 'list' }, hosts.map(row));
      if (!hosts.length) list.append(h('div', { class: 'muted small' }, 'Ничего не найдено'));
      listCard.replaceChildren(h('div', { class: 'card' },
        h('div', { class: 'list-head' }, h('span'), h('span', null, 'Устройство'), h('span', { class: 'col-ip' }, 'IP-адрес'), h('span', { class: 'col-mac' }, 'MAC-адрес'), h('span')),
        list));
    };

    const drawSub = () => {
      if (!scan || !scan.subnet) return;
      const when = scan.finished ? `последнее сканирование ${ago(scan.now - scan.finished)}` : 'идёт сканирование';
      sub.textContent = `Подсеть ${scan.subnet} · ${when}`;
    };

    async function refresh(poll) {
      try {
        scan = await api('GET', '/api/scan');
      } catch { return; }
      drawProgress(); drawList(); drawSub();
      scanBtn.disabled = scan.running;
      if (scan.running && poll !== false && !pollId) {
        pollId = every(() => refresh(), 1000);
      } else if (!scan.running && pollId) {
        clearInterval(pollId);
        S.viewTimers = S.viewTimers.filter(x => x !== pollId);
        pollId = null;
      }
    }

    async function start() {
      try {
        await api('POST', '/api/scan');
        scanBtn.disabled = true;
        await sleep(400);
        refresh();
      } catch (e) { toast(e.message, 'err'); }
    }

    async function wakeHost(host, btn) {
      btn.disabled = true;
      try {
        await api('POST', '/api/wol', { mac: host.mac });
        toast(`Magic-пакет отправлен: ${host.name || host.ip}`);
      } catch (e) { toast(e.message, 'err'); }
      btn.disabled = false;
    }

    scanBtn.addEventListener('click', start);
    search.addEventListener('input', drawList);
    listCard.append(h('div', { class: 'card empty' }, h('span', { class: 'spinner' })));
    refresh();
  }

  /* ========================================================== tailscale */

  function viewTailscale(root) {
    const statusCard = h('div', { class: 'card' });
    const peersCard = h('div', { class: 'card' });
    root.append(pageHead('Tailscale', 'Доступ к панели из любой точки через ваш tailnet'), statusCard, peersCard);
    let peers = null;

    const drawStatus = () => {
      const st = S.status;
      if (!st) { statusCard.replaceChildren(h('span', { class: 'spinner' })); return; }
      const t = st.tailscale, ti = tsInfo(t);
      const parts = [h('div', { class: 'card-head' },
        h('div', null, h('h3', null, 'Состояние'), h('div', { class: 'sub' }, t.control)),
        h('span', { class: `badge ${ti.cls}` }, ti.short))];
      if (!t.enabled) {
        parts.push(callout('', 'info', h('span', null, 'Tailscale выключен. Включите его и укажите ключ авторизации в настройках, чтобы управлять устройством удалённо.'),
          h('div', null, button('Открыть настройки', { class: 'btn sm primary', onclick: () => { location.hash = '#/settings'; } }))));
      } else {
        if (t.state === 'needs_login' && t.auth_url) {
          parts.push(callout('warn', 'link', h('strong', null, 'Требуется вход в Tailscale'),
            h('span', null, 'Откройте ссылку и подтвердите добавление устройства в свой tailnet. Ссылкой нельзя делиться — кто откроет её первым, тот и получит устройство.'),
            h('div', null, h('a', { class: 'btn sm primary', href: t.auth_url, target: '_blank', rel: 'noopener noreferrer' }, icon('external', 'sm'), 'Войти в Tailscale'))));
        } else if (t.state === 'auth_failed') {
          parts.push(callout('err', 'alert', h('span', null, 'Сервер отклонил ключ авторизации (истёк, одноразовый уже использован или отозван). Укажите новый ключ в настройках.')));
        }
        const kv = (k, v, copy) => h('div', null, h('div', { class: 'k' }, k),
          h('div', { class: 'v mono' }, v || '—', copy && v ? h('button', { type: 'button', class: 'icon-btn', 'aria-label': 'Копировать', onclick: () => copyText(copy) }, icon('copy', 'sm')) : null));
        parts.push(h('div', { class: 'kv' },
          kv('Адрес в tailnet', t.ip, t.ip),
          kv('Имя устройства', t.hostname),
          kv('Узлов в tailnet', String(t.peers)),
          kv('Панель по Tailscale', t.ip ? `http://${t.ip}/` : '', t.ip ? `http://${t.ip}/` : '')));
      }
      statusCard.replaceChildren(...parts);
    };

    const drawPeers = () => {
      const t = S.status && S.status.tailscale;
      const head = h('div', { class: 'card-head' },
        h('div', null, h('h3', null, 'Устройства tailnet'), h('div', { class: 'sub' }, 'Узлы, известные этому устройству')),
        h('div', { class: 'row' },
          button('Обновить', { class: 'btn sm ghost', onclick: load }, 'refresh')));
      if (!t || !t.enabled) { peersCard.replaceChildren(head, h('p', { class: 'muted' }, 'Tailscale выключен')); return; }
      if (!peers) { peersCard.replaceChildren(head, h('span', { class: 'spinner' })); return; }
      if (!peers.length) { peersCard.replaceChildren(head, h('p', { class: 'muted' }, t.state === 'connected' ? 'Других устройств нет' : 'Список появится после подключения')); return; }
      const sorted = [...peers].sort((a, b) => (b.online - a.online) || a.name.localeCompare(b.name));
      peersCard.replaceChildren(head, h('div', { class: 'list' }, sorted.map(p => h('div', { class: 'row-item peer-row' },
        h('div', { class: `avatar ${p.online ? 'ok' : ''}` }, icon('globe')),
        h('div', null, h('div', { class: 't1' }, h('span', null, p.name)), h('div', { class: 't2' }, p.fqdn || ''),
          h('div', { class: 't2 mono mobile-only' }, p.ip)),
        h('div', { class: 'mono col-ip' }, p.ip),
        h('div', { class: 'cell-actions' },
          h('span', { class: `badge ${p.online ? 'ok' : ''}` }, p.online ? 'В сети' : 'Не в сети'),
          p.online ? h('span', { class: 'badge', title: p.direct ? 'Прямое соединение' : 'Через ретранслятор DERP' }, p.direct ? 'Напрямую' : 'DERP') : null)))));
    };

    const resetCard = h('div', { class: 'card' },
      h('div', { class: 'card-head' }, h('div', null, h('h3', null, 'Ключи узла'),
        h('div', { class: 'sub' }, 'Удалить ключи и зарегистрировать устройство в tailnet заново')),
      button('Сбросить', { class: 'btn danger sm', onclick: resetKeys }, 'trash')));
    root.append(resetCard);

    async function resetKeys() {
      if (!await confirmDialog('Сбросить ключи Tailscale?', 'Устройство выйдет из tailnet и зарегистрируется как новый узел с текущим ключом авторизации (или попросит вход по ссылке). Старый узел удалите в админ-панели Tailscale.', 'Сбросить', true)) return;
      try { await api('POST', '/api/tailscale/logout'); toast('Ключи удалены, переподключение…'); } catch (e) { toast(e.message, 'err'); }
    }

    async function load() {
      try {
        const r = await api('GET', '/api/tailscale/peers');
        peers = r.peers;
      } catch { /* keep old */ }
      drawPeers();
    }
    onStatus(() => { drawStatus(); drawPeers(); });

    drawStatus(); drawPeers(); load(); refreshStatus();
    every(() => { load(); refreshStatus(); }, 5000);
  }

  /* ================================================================ log */

  function viewLog(root) {
    const listCard = h('div', { class: 'card' }, h('span', { class: 'spinner' }));
    root.append(pageHead('Журнал', 'События с момента последней загрузки', button('Обновить', { onclick: () => load() }, 'refresh')), listCard);
    const LV = { info: 'info', ok: 'check', warn: 'alert', error: 'alert' };
    const fmt = new Intl.DateTimeFormat('ru-RU', { day: '2-digit', month: 'short', hour: '2-digit', minute: '2-digit', second: '2-digit' });
    async function load() {
      let r;
      try { r = await api('GET', '/api/log'); } catch (e) { listCard.replaceChildren(callout('err', 'alert', h('span', null, e.message))); return; }
      if (!r.entries.length) { listCard.replaceChildren(h('p', { class: 'muted' }, 'Событий пока нет')); return; }
      listCard.replaceChildren(...r.entries.map(e => h('div', { class: 'log-item' },
        h('div', { class: `lv ${e.level}` }, icon(LV[e.level] || 'info', 'sm')),
        h('div', { class: 'msg' }, e.msg),
        h('div', { class: 'when', title: e.wall ? fmt.format(new Date(e.wall * 1000)) : `через ${duration(e.t)} после загрузки` },
          ago(r.now - e.t)))));
    }
    load();
    every(load, 10000);
  }

  /* =========================================================== settings */

  function viewSettings(root) {
    const grid = h('div', { class: 'settings-grid' }, h('div', { class: 'card' }, h('span', { class: 'spinner' })));
    root.append(pageHead('Настройки', 'Сеть, Tailscale, безопасность и обслуживание'), grid);

    (async () => {
      let s;
      try { s = await api('GET', '/api/settings'); } catch (e) { grid.replaceChildren(callout('err', 'alert', h('span', null, e.message))); return; }
      grid.replaceChildren(deviceCard(s), securityCard(s), wifiCard(s), tailscaleCard(s), systemCard());
    })();

    function section(title, sub, ...content) {
      return h('div', { class: 'card' }, h('div', { class: 'card-head' }, h('div', null, h('h3', null, title), sub ? h('div', { class: 'sub' }, sub) : null)), ...content);
    }

    async function save(btn, body, okMsg) {
      return busy(btn, async () => {
        try {
          const r = await api('POST', '/api/settings', body);
          toast(okMsg || 'Сохранено');
          refreshStatus();
          return r;
        } catch (e) { toast(e.message, 'err'); return null; }
      });
    }

    function deviceCard(s) {
      const host = input({ value: s.hostname, autocapitalize: 'none' });
      const led = h('input', { type: 'range', min: 0, max: 255, step: 1, value: s.led_brightness });
      const ledVal = h('span', { class: 'muted small' });
      const syncLed = () => { ledVal.textContent = led.value === '0' ? 'выкл.' : `${Math.round(led.value / 2.55)}%`; };
      led.addEventListener('input', syncLed);
      syncLed();
      const sess = h('select', { class: 'input' }, [[24, '1 день'], [168, '7 дней'], [720, '30 дней'], [2160, '90 дней'], [8760, '1 год']].map(([v, l]) =>
        h('option', { value: v, selected: s.session_hours === v }, l)));
      if (![24, 168, 720, 2160, 8760].includes(s.session_hours)) sess.append(h('option', { value: s.session_hours, selected: true }, `${s.session_hours} ч`));
      const btn = h('button', { type: 'submit', class: 'btn primary' }, 'Сохранить');
      return section('Устройство', 'Имя в сети и индикатор',
        h('form', {
          class: 'form',
          onsubmit: e => {
            e.preventDefault();
            save(btn, { hostname: host.value.trim().toLowerCase(), led_brightness: parseInt(led.value, 10), session_hours: parseInt(sess.value, 10) });
          },
        },
        field('Имя устройства', host, 'DHCP, mDNS (<имя>.local) и имя в Tailscale по умолчанию'),
        h('div', { class: 'field' }, h('span', { class: 'label' }, 'Яркость светодиода ', ledVal), led),
        field('Срок действия входа «Запомнить меня»', sess),
        h('div', { class: 'form-actions' }, btn)));
    }

    function wifiCard(s) {
      const ssid = input({ value: s.wifi_ssid, id: `f${++uid}` });
      const pass = passwordInput({ placeholder: s.wifi_pass_set ? '•••••••• (не менять)' : 'Пусто для открытой сети', autocomplete: 'new-password' });
      const nets = h('div', { class: 'net-list hidden' });
      const scanBtn = button('Найти сети', { class: 'btn sm' }, 'search');
      scanBtn.addEventListener('click', () => busy(scanBtn, async () => {
        nets.classList.remove('hidden');
        nets.replaceChildren(h('div', { class: 'muted small' }, h('span', { class: 'spinner sm' }), ' Поиск…'));
        try {
          const r = await api('GET', '/api/wifi/scan');
          const list = r.networks.sort((a, b) => b.rssi - a.rssi);
          nets.replaceChildren(...list.map(n => h('button', {
            type: 'button', class: 'net-item', onclick: () => { ssid.value = n.ssid; nets.classList.add('hidden'); pass.input.focus(); },
          }, icon(n.secure ? 'lock' : 'wifi', 'sm'), h('span', { class: 'name' }, n.ssid), bars(n.rssi))));
          if (!list.length) nets.replaceChildren(h('div', { class: 'muted small' }, 'Сети не найдены'));
        } catch (e) { nets.replaceChildren(h('div', { class: 'error-text' }, e.message)); }
      }));
      const st = switchEl(s.static_ip, 'Статический IP-адрес');
      const ip = input({ value: s.ip, class: 'input mono', placeholder: '192.168.1.50' });
      const mask = input({ value: s.netmask, class: 'input mono', placeholder: '255.255.255.0' });
      const gw = input({ value: s.gateway, class: 'input mono', placeholder: '192.168.1.1' });
      const dns = input({ value: s.dns, class: 'input mono', placeholder: 'как у шлюза' });
      const staticBox = h('div', { class: 'form-grid' }, field('IP-адрес', ip), field('Маска', mask), field('Шлюз', gw), field('DNS', dns));
      const sync = () => staticBox.classList.toggle('hidden', !st.input.checked);
      st.input.addEventListener('change', sync);
      sync();
      const btn = h('button', { type: 'submit', class: 'btn primary' }, 'Применить');
      const w = S.status && S.status.wifi;
      return section('Wi-Fi', w && w.connected ? `Подключено к «${w.ssid}», ${w.ip}, ${w.rssi} dBm` : 'Нет подключения',
        h('form', {
          class: 'form',
          onsubmit: async e => {
            e.preventDefault();
            const body = { wifi_ssid: ssid.value.trim(), static_ip: st.input.checked, ip: ip.value.trim(), netmask: mask.value.trim(), gateway: gw.value.trim(), dns: dns.value.trim() };
            if (pass.input.value || body.wifi_ssid !== s.wifi_ssid) body.wifi_pass = pass.input.value;
            if (!await confirmDialog('Переподключить Wi-Fi?', 'Связь с панелью может прерваться. Если подключиться не удастся, примерно через 90 секунд включится резервная точка доступа, защищённая паролем администратора.', 'Применить')) return;
            const r = await save(btn, body, 'Настройки Wi-Fi сохранены');
            if (r && r.wifi_reconnect) toast('Переподключение к Wi-Fi…', 'info');
          },
        },
        h('div', { class: 'field' }, h('label', { for: ssid.id }, 'Сеть'), h('div', { class: 'toolbar' }, ssid, scanBtn)),
        nets,
        field('Пароль', pass),
        st, staticBox,
        h('div', { class: 'form-actions' }, btn)));
    }

    function tailscaleCard(s) {
      const en = switchEl(s.ts_enabled, 'Подключаться к Tailscale');
      const key = passwordInput({ placeholder: s.ts_authkey_set ? `${s.ts_authkey_hint} (сохранён)` : 'tskey-auth-…', class: 'input mono' });
      const clear = h('input', { type: 'checkbox' });
      const tsHost = input({ value: s.ts_hostname, placeholder: s.hostname, autocapitalize: 'none' });
      const ctrl = input({ value: s.ts_ctrl_host, class: 'input mono', placeholder: 'controlplane.tailscale.com' });
      const ctrlKey = input({ value: s.ts_ctrl_pubkey, class: 'input mono', placeholder: '64 hex-символа' });
      const btn = h('button', { type: 'submit', class: 'btn primary' }, 'Сохранить');
      return section('Tailscale', 'Удалённый доступ через tailnet',
        h('form', {
          class: 'form',
          onsubmit: async e => {
            e.preventDefault();
            const body = { ts_enabled: en.input.checked, ts_hostname: tsHost.value.trim().toLowerCase(), ts_ctrl_host: ctrl.value.trim(), ts_ctrl_pubkey: ctrlKey.value.trim() };
            if (key.input.value.trim()) body.ts_authkey = key.input.value.trim();
            else if (clear.checked) body.ts_authkey = '';
            const r = await save(btn, body, 'Настройки Tailscale сохранены');
            if (r) { key.input.value = ''; if (r.ts_restart) toast('Клиент Tailscale перезапускается…', 'info'); }
          },
        },
        en,
        field('Ключ авторизации', key, 'Новый ключ заменит сохранённый. Без ключа устройство покажет ссылку для входа на странице Tailscale.'),
        s.ts_authkey_set ? h('label', { class: 'check' }, clear, 'Удалить сохранённый ключ (вход по ссылке)') : null,
        field('Имя в tailnet', tsHost, 'Пусто — как имя устройства'),
        h('details', { class: 'more', open: !!s.ts_ctrl_host },
          h('summary', null, 'Свой сервер управления (Headscale)'),
          h('div', { class: 'form' },
            field('Адрес сервера', ctrl),
            field('Noise-ключ сервера', ctrlKey, 'Из https://<сервер>/key?v=131, без префикса mkey:'))),
        h('div', { class: 'form-actions' }, btn)));
    }

    function securityCard(s) {
      const user = input({ value: s.admin_user, autocomplete: 'username', autocapitalize: 'none' });
      const cur = passwordInput({ autocomplete: 'current-password' });
      const p1 = passwordInput({ autocomplete: 'new-password' });
      const p2 = passwordInput({ autocomplete: 'new-password' });
      const err = h('div', { class: 'error-text' });
      const btn = h('button', { type: 'submit', class: 'btn primary' }, 'Изменить пароль');
      return section('Безопасность', 'Учётная запись администратора',
        h('form', {
          class: 'form',
          onsubmit: async e => {
            e.preventDefault();
            err.textContent = '';
            if (p1.input.value.length < 8) return (err.textContent = 'Новый пароль — минимум 8 символов');
            if (p1.input.value !== p2.input.value) return (err.textContent = 'Пароли не совпадают');
            await busy(btn, async () => {
              try {
                await api('POST', '/api/password', { username: user.value.trim(), current: cur.input.value, new: p1.input.value });
                toast('Пароль изменён. Остальные сеансы завершены.');
                cur.input.value = p1.input.value = p2.input.value = '';
              } catch (ex) { err.textContent = ex.message; }
            });
          },
        },
        field('Имя пользователя', user),
        field('Текущий пароль', cur),
        h('div', { class: 'form-grid' }, field('Новый пароль', p1), field('Повтор', p2)),
        h('p', { class: 'muted small' }, 'Новый пароль также станет паролем резервной точки доступа.'),
        err,
        h('div', { class: 'form-actions' }, btn)));
    }

    function systemCard() {
      const info = h('div', { class: 'kv' });
      const drawInfo = () => {
        const st = S.status;
        if (!st) return;
        const d = st.device, w = st.wifi;
        const kv = (k, v) => h('div', null, h('div', { class: 'k' }, k), h('div', { class: 'v', title: v }, v));
        info.replaceChildren(
          kv('Прошивка', d.version), kv('Сборка', d.built), kv('ESP-IDF', d.idf),
          kv('Время работы', duration(d.uptime)), kv('Свободно RAM', `${bytes(d.heap_free)} (мин. ${bytes(d.heap_min)})`),
          kv('PSRAM', `${bytes(d.psram_free)} из ${bytes(d.psram_total)}`), kv('Раздел', d.partition),
          kv('MAC', w.mac), kv('IP-адрес', w.ip || '—'), kv('Шлюз', w.gateway || '—'));
      };
      drawInfo();
      onStatus(drawInfo);

      const file = h('input', { type: 'file', accept: '.bin,application/octet-stream', class: 'input' });
      const prog = h('div', { class: 'progress hidden' }, h('div'));
      const upBtn = button('Загрузить прошивку', { class: 'btn primary' }, 'upload');
      upBtn.addEventListener('click', async () => {
        const f = file.files[0];
        if (!f) return toast('Выберите файл .bin', 'warn');
        if (!await confirmDialog('Обновить прошивку?', `Файл ${f.name} (${bytes(f.size)}) будет записан, после чего устройство перезагрузится. Если новая прошивка не сможет подключиться к сети, устройство вернётся к текущей.`, 'Обновить')) return;
        upBtn.disabled = true;
        prog.classList.remove('hidden');
        const bar = prog.firstChild;
        const xhr = new XMLHttpRequest();
        xhr.open('POST', '/api/ota');
        xhr.setRequestHeader('X-Requested-With', 'wol');
        xhr.setRequestHeader('Content-Type', 'application/octet-stream');
        xhr.upload.onprogress = e => { if (e.lengthComputable) bar.style.width = `${Math.round(e.loaded / e.total * 100)}%`; };
        xhr.onload = () => {
          let msg = '';
          try { msg = JSON.parse(xhr.responseText).error || ''; } catch { /* ignore */ }
          if (xhr.status === 200) { toast('Прошивка загружена, перезагрузка…'); waitReboot(); }
          else { toast(msg || `Ошибка ${xhr.status}`, 'err'); upBtn.disabled = false; prog.classList.add('hidden'); }
        };
        xhr.onerror = () => { toast('Ошибка передачи', 'err'); upBtn.disabled = false; prog.classList.add('hidden'); };
        xhr.send(f);
      });

      const reboot = button('Перезагрузить', {}, 'refresh');
      reboot.addEventListener('click', async () => {
        if (!await confirmDialog('Перезагрузить устройство?', 'Панель будет недоступна около 15 секунд.', 'Перезагрузить')) return;
        try { await api('POST', '/api/reboot'); toast('Перезагрузка…', 'info'); waitReboot(); } catch (e) { toast(e.message, 'err'); }
      });
      const reset = button('Сброс к заводским', { class: 'btn danger' }, 'trash');
      reset.addEventListener('click', () => factoryResetModal());

      return h('div', { class: 'card span2' },
        h('div', { class: 'card-head' }, h('div', null, h('h3', null, 'Система'), h('div', { class: 'sub' }, 'Информация и обслуживание'))),
        h('div', { class: 'form' },
          info,
          h('div', { class: 'field' }, h('span', { class: 'label' }, 'Обновление прошивки (файл build/esp32wol.bin)'),
            h('div', { class: 'toolbar' }, file, upBtn), prog),
          h('div', { class: 'form-actions' }, reboot, reset)));
    }

    function factoryResetModal() {
      const pass = passwordInput({ autocomplete: 'current-password' });
      const err = h('div', { class: 'error-text' });
      const submit = h('button', { type: 'submit', class: 'btn danger' }, 'Стереть всё');
      let modal;
      modal = openModal('Сброс к заводским настройкам', h('form', {
        class: 'form',
        onsubmit: async e => {
          e.preventDefault();
          await busy(submit, async () => {
            try {
              await api('POST', '/api/factory-reset', { password: pass.input.value });
              modal.close();
              clearAll();
              app.replaceChildren(h('div', { class: 'auth-wrap' }, h('div', { class: 'card auth-card' },
                h('div', { class: 'auth-head' }, brandLogo(), h('h2', null, 'Настройки стёрты')),
                h('p', { class: 'muted' }, 'Устройство перезагружается. Подключитесь к открытой точке доступа ESP32-WOL-XXXX и пройдите настройку заново.'))));
            } catch (ex) { err.textContent = ex.message; }
          });
        },
      },
      h('p', { class: 'muted' }, 'Будут удалены учётная запись, Wi-Fi, список устройств и ключи Tailscale. Узел в tailnet придётся добавить заново.'),
      field('Пароль администратора', pass),
      err,
      h('div', { class: 'form-actions' }, button('Отмена', { onclick: () => modal.close() }), submit)), { size: 'sm' });
    }
  }

  async function waitReboot() {
    clearAll();
    app.replaceChildren(h('div', { class: 'auth-wrap' }, h('div', { class: 'card auth-card' },
      h('div', { class: 'big-status' }, h('div', { class: 'spinner' }), h('h3', null, 'Перезагрузка…'),
        h('p', { class: 'muted' }, 'Страница обновится автоматически, когда устройство снова будет в сети.')))));
    await sleep(5000);
    for (let i = 0; i < 60; i++) {
      try {
        const r = await fetch('/api/session', { cache: 'no-store' });
        if (r.ok) { location.reload(); return; }
      } catch { /* still rebooting */ }
      await sleep(2000);
    }
    location.reload();
  }

  boot();
})();
