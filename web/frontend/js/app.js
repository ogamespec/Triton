// Тритон web — application logic: auth, lobby, station dock, the long timed
// dive ("swim"), the Callisto bar (chat), leaderboards and the archive.
'use strict';

import { startBackground, paintDiveScene, updateDiveScene, spriteCanvas } from './render.js';

// ---------------------------------------------------------------------------
// tiny helpers
// ---------------------------------------------------------------------------
const $ = (sel) => document.querySelector(sel);
const $$ = (sel) => [...document.querySelectorAll(sel)];
const esc = (s) => String(s ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const fmt = (n) => Number(n || 0).toLocaleString('ru-RU');
const mmss = (ms) => {
  const s = Math.max(0, Math.floor(ms / 1000));
  return `${String(Math.floor(s / 60)).padStart(2, '0')}:${String(s % 60).padStart(2, '0')}`;
};
const hhmm = (ms) => {
  const m = Math.max(0, Math.round(ms / 60000));
  return m >= 60 ? `${Math.floor(m / 60)} ч ${m % 60} мин` : `${m} мин`;
};

// ---------------------------------------------------------------------------
// global app state
// ---------------------------------------------------------------------------
const app = {
  token: localStorage.getItem('triton_token') || null,
  meta: null,       // public game definitions from /api/meta
  state: null,      // personal state from /api/state
  skew: 0,          // serverNow - Date.now() for countdowns
  tab: 'lobby',
  divePoll: null,   // local interpolation timer
  diveAnim: { lastFrame: 0 },
  shownDiveId: 0,   // last reported dive shown in a modal
  chat: { es: null, lastId: 0, unread: 0 },
  launcher: { shuttle: 0, target: 1, abyssal: false },
  dockShuttle: 0,
  board: 'tritium',
  sub: 'lore',
  dockSub: 'systems',
  lastHash: {},
};

// the last chosen shuttle (and route) survives page reloads — a stale default
// must not send the player into a dive on the wrong hull
function restoreSelection() {
  try {
    const saved = JSON.parse(localStorage.getItem('triton_launcher') || 'null');
    if (saved) {
      if (Number.isInteger(saved.shuttle)) app.launcher.shuttle = saved.shuttle;
      if (Number.isInteger(saved.target)) app.launcher.target = saved.target;
      app.launcher.abyssal = !!saved.abyssal;
    }
    const dock = Number(localStorage.getItem('triton_dock_shuttle'));
    if (Number.isInteger(dock)) app.dockShuttle = dock;
  } catch { /* повреждённый localStorage — стартуем с дефолтов */ }
}
function saveSelection() {
  localStorage.setItem('triton_launcher', JSON.stringify(app.launcher));
  localStorage.setItem('triton_dock_shuttle', String(app.dockShuttle));
}
restoreSelection();

async function api(path, body, method = body ? 'POST' : 'GET') {
  const res = await fetch(path, {
    method,
    headers: {
      'Content-Type': 'application/json',
      ...(app.token ? { Authorization: `Bearer ${app.token}` } : {}),
    },
    body: body ? JSON.stringify(body) : undefined,
  });
  const data = await res.json().catch(() => ({}));
  if (res.status === 401 && path !== '/api/login' && path !== '/api/register') {
    logoutLocal();
    throw new Error('Сессия истекла');
  }
  if (!res.ok) throw new Error(data.error || 'Ошибка связи со станцией');
  return data;
}

// ---------------------------------------------------------------------------
// toasts & modal
// ---------------------------------------------------------------------------
function toast(head, text) {
  const el = document.createElement('div');
  el.className = 'toast';
  el.innerHTML = `<div class="t-head">${esc(head)}</div><div>${esc(text)}</div>`;
  $('#toasts').appendChild(el);
  setTimeout(() => el.remove(), 6000);
}

function showModal(html) {
  $('#modal-content').innerHTML = html;
  $('#modal').classList.remove('hidden');
}
const hideModal = () => $('#modal').classList.add('hidden');

// ---------------------------------------------------------------------------
// boot
// ---------------------------------------------------------------------------
startBackground($('#bg-canvas'));

async function boot() {
  $('#auth-error').textContent = '';
  if (app.token) {
    // токен есть: мета и состояние — параллельно, чтобы не показывать форму
    // входа зря; обложкой в этот миг служит анимированный фон океана
    try {
      const [meta] = await Promise.all([api('/api/meta'), refreshState()]);
      app.meta = meta;
      enterApp();
      return;
    } catch { /* протухший токен — падаем на форму входа */ }
  }
  app.meta = await api('/api/meta');
  $('#screen-auth').classList.remove('hidden');
}

setInterval(async () => {
  if (!app.token || document.hidden) return;
  try {
    await refreshState();
    renderFrame();
  } catch { /* transient */ }
}, 4000);

setInterval(() => {
  $('#footer-clock').textContent = new Date().toLocaleTimeString('ru-RU');
}, 1000);

async function refreshState() {
  const s = await api('/api/state');
  s.serverNow = s.serverNow ?? Date.now();
  app.skew = s.serverNow - Date.now();
  const prev = app.state;
  app.state = s;
  detectNewResults(prev, s);
}

function detectNewResults(prev, s) {
  if (!s.lastResult) return;
  if (s.lastResult.diveId !== app.shownDiveId && (!prev || !prev.lastResult || prev.lastResult.diveId !== s.lastResult.diveId)) {
    if (app.shownDiveId !== 0 || s.lastResult.at > Date.now() + app.skew - 120000) {
      app.shownDiveId = s.lastResult.diveId;
      showReport(s.lastResult);
    } else {
      app.shownDiveId = s.lastResult.diveId;
    }
  }
  for (const id of s.lastResult.achievements || []) {
    const a = app.meta.achievements.find((x) => x.id === id);
    if (a) toast('ДОСТИЖЕНИЕ', `${a.name} — ${a.desc} (+${a.score})`);
  }
  for (const name of s.lastResult.unlocked || []) toast('КОРПУС ОТКРЫТ', `${name} доступен в доке станции.`);
}

// ---------------------------------------------------------------------------
// auth
// ---------------------------------------------------------------------------
$('#auth-login-btn').addEventListener('click', (e) => { e.preventDefault(); doAuth('/api/login'); });
$('#auth-register-btn').addEventListener('click', (e) => { e.preventDefault(); doAuth('/api/register'); });

async function doAuth(path) {
  const btns = [$('#auth-login-btn'), $('#auth-register-btn')];
  btns.forEach((b) => (b.disabled = true));
  $('#auth-error').textContent = '';
  try {
    const r = await api(path, { login: $('#auth-login').value.trim(), password: $('#auth-pass').value });
    app.token = r.token;
    localStorage.setItem('triton_token', r.token);
    await refreshState();
    enterApp();
  } catch (err) {
    $('#auth-error').textContent = err.message;
  } finally {
    btns.forEach((b) => (b.disabled = false));
  }
}

function logoutLocal() {
  localStorage.removeItem('triton_token');
  app.token = null;
  location.reload();
}
$('#btn-logout').addEventListener('click', () => api('/api/logout', {}).catch(() => {}).then(logoutLocal));

function enterApp() {
  $('#screen-auth').classList.add('hidden');
  $('#app').classList.remove('hidden');
  switchTab('lobby');
  renderFrame();
}

// ---------------------------------------------------------------------------
// tabs
// ---------------------------------------------------------------------------
$$('.tab').forEach((b) => b.addEventListener('click', () => switchTab(b.dataset.tab)));

function switchTab(tab) {
  app.tab = tab;
  $$('.tab').forEach((b) => b.classList.toggle('active', b.dataset.tab === tab));
  $$('.tab-page').forEach((p) => p.classList.add('hidden'));
  $(`#tab-${tab}`).classList.remove('hidden');
  if (tab === 'bar') { connectChat(); app.chat.unread = 0; updateBarBadge(); }
  else if (tab === 'ratings') loadRatings();
  else if (tab === 'archive') loadArchive();
  renderFrame(true);
}

const hash = (v) => JSON.stringify(v);
function needRender(key, value) {
  const h = hash(value);
  if (app.lastHash[key] === h) return false;
  app.lastHash[key] = h;
  return true;
}

// ---------------------------------------------------------------------------
// main frame render (called on poll / tab switch)
// ---------------------------------------------------------------------------
function renderFrame(force = false) {
  const s = app.state;
  if (!s) return;
  renderTopbar(s);
  if (s.dive) startDiveAnim(); else stopDiveAnim();
  if (app.tab === 'lobby' && (force || needRender('lobby', [s.tritium, s.station, s.events, s.online, s.maxTarget, s.dive?.id || 0, s.lastResult?.diveId]))) renderLobby(s);
  if (app.tab === 'dock' && (force || needRender('dock', [s.tritium, s.station, s.buildings, s.shuttles, s.consumables, s.artifacts, s.artifactLevels]))) renderDock(s);
  if (app.tab === 'dive') renderDiveTab(s);
}

function renderTopbar(s) {
  $('#topbar-tritium').textContent = `◆ ${fmt(s.tritium)} / ${fmt(s.cap)}`;
  $('#topbar-station').innerHTML = `«КАЛЛИСТО-II» <span style="color:${s.station.tierColor}">${s.station.tierName} · ${s.station.integrity}%</span>`;
  $('#topbar-player').textContent = s.user.login;
}

// ---------------------------------------------------------------------------
// lobby
// ---------------------------------------------------------------------------
function renderLobby(s) {
  const now = Date.now() + app.skew;
  const banners = [];
  const launchBtn = $('#btn-launch');
  launchBtn.disabled = !!s.dive;
  launchBtn.textContent = s.dive ? 'ПОГРУЖЕНИЕ ИДЁТ' : 'НОВОЕ ПОГРУЖЕНИЕ';

  const c = s.events.convoy;
  const cActive = c.active && c.startMs <= now && now < c.endMs;
  banners.push(cActive
    ? `<div class="banner active"><span class="b-title" style="color:var(--amber)">ТРАНСПОРТНЫЙ КОНВОЙ В ДОКУ</span>
        <span class="small dim">приёмка трития по фрахту ×1.3 (лимит 500)</span>
        <span class="b-count" data-end="${c.endMs}">${mmss(c.endMs - now)}</span></div>`
    : `<div class="banner"><span class="b-title dim">ТРАНСПОРТНЫЙ КОНВОЙ</span>
        <span class="small dim">приёмка трития по фрахту ×1.3 · ежедневно ${String(app.meta.convoy.hour).padStart(2, '0')}:${String(app.meta.convoy.minute).padStart(2, '0')} (${app.meta.convoy.minutes} мин)</span>
        <span class="b-count">${hhmm(c.nextMs - now)}</span></div>`);

  const st = s.events.storm;
  const sActive = st.active && st.startMs <= now && now < st.endMs;
  banners.push(sActive
    ? `<div class="banner active"><span class="b-title" style="color:var(--cyan)">ТРИТИЕВЫЙ ШТОРМ ×${st.mult}</span>
        <span class="small dim">экстрактор работает с перегрузкой</span>
        <span class="b-count" data-end="${st.endMs}">${mmss(st.endMs - now)}</span></div>`
    : `<div class="banner"><span class="b-title dim">ТРИТИЕВЫЙ ШТОРМ</span>
        <span class="small dim">глобальный буст добычи ×${st.mult} на 20 минут</span>
        <span class="b-count">${hhmm(st.nextStartMs - now)}</span></div>`);

  const abReady = now >= s.abyssalReadyAt;
  banners.push(abReady
    ? `<div class="banner active"><span class="b-title" style="color:#53d6c4">АБИССАЛЬ ДОСТУПНА</span>
        <span class="small dim">мёртвая равнина ждёт — кулдаун ${Math.round(s.events.abyssalCooldownSec / 60)} мин после заплыва</span>
        <span class="b-count ready">ГОТОВО</span></div>`
    : `<div class="banner"><span class="b-title dim">АБИССАЛЬ</span>
        <span class="small dim">равнина дышит после прошлого заплыва</span>
        <span class="b-count">${hhmm(s.abyssalReadyAt - now)}</span></div>`);

  $('#events-banners').innerHTML = banners.join('');

  const prod = s.productionPerHour;
  $('#lobby-summary').innerHTML = `
    <div class="stat-line"><span>Тритий на складе</span><span class="v">◆ ${fmt(s.tritium)} / ${fmt(s.cap)}</span></div>
    <div class="stat-line"><span>Добыча экстрактора</span><span class="v">${prod > 0 ? `+${fmt(prod)} / час` : 'нет экстрактора'}</span></div>
    <div class="stat-line"><span>Целостность станции</span><span class="v" style="color:${s.station.tierColor}">${s.station.integrity}% · ${s.station.tierName}</span></div>
    <div class="stat-line"><span>Заплывы (успешных)</span><span class="v">${fmt(s.stats.dives_total)} (${fmt(s.stats.dives_done)})</span></div>
    <div class="stat-line"><span>Трития собрано за всё время</span><span class="v">◆ ${fmt(s.stats.mined_total)}</span></div>
    <div class="stat-line"><span>Фауны уничтожено</span><span class="v">${fmt(s.stats.kills_total)}</span></div>
    <div class="stat-line"><span>Лучший сектор</span><span class="v">${s.stats.best_sector ? `0${s.stats.best_sector}`.slice(-2) : '—'}</span></div>
    <div class="stat-line"><span>Хроники И’Тарров</span><span class="v">${s.stats.loreCount} / ${app.meta.lore.length}</span></div>
    <div class="stat-line"><span>Артефакты Древних</span><span class="v">${(s.artifacts || []).length} / ${app.meta.artifacts?.length || 32}</span></div>
    <div class="stat-line"><span>Достижения</span><span class="v">${fmt(s.stats.achScore)} очков</span></div>`;

  $('#lobby-online-count').textContent = `· ${s.online.count} в сети`;
  $('#lobby-online').innerHTML = s.online.list.length
    ? s.online.list.map((u) => `<div class="online-row"><span><span class="online-dot">●</span> ${esc(u.login)}</span>
        <span class="dim small">сектор ${u.best_sector || '—'} · заплывов ${u.dives_done}</span></div>`).join('')
    : '<div class="dim small">Пока никого. Бар открыт, стулья тёплые.</div>';

  const lr = s.lastResult;
  $('#lobby-last-result').innerHTML = lr ? reportBrief(lr) : 'Журнал погружений пуст.';

  // convoy sell panel
  const box = $('#lobby-convoy');
  if (cActive) {
    box.classList.remove('hidden');
    box.innerHTML = `<div class="row gap wrap mt">
      <span class="small dim">Ставка на приёмку:</span>
      <button class="btn small-btn convoy-sell" data-amount="50">◆ 50</button>
      <button class="btn small-btn convoy-sell" data-amount="200">◆ 200</button>
      <button class="btn small-btn convoy-sell" data-amount="${Math.min(500, s.tritium)}">ВСЁ (${Math.min(500, s.tritium)})</button>
      <span class="small dim" style="align-self:center">→ ×1.3</span></div>`;
    $$('.convoy-sell').forEach((b) => b.addEventListener('click', async () => {
      try {
        const r = await api('/api/convoy/sell', { amount: Number(b.dataset.amount) });
        toast('ФРАХТ ПРИНЯТ', `Сдано ◆${r.sold}, получено ◆${r.gained}.`);
        await refreshState(); renderFrame(true);
      } catch (err) { toast('КОНВОЙ', err.message); }
    }));
  } else {
    box.classList.add('hidden');
  }
}

// countdown ticker for banners
setInterval(() => {
  const now = Date.now() + app.skew;
  $$('[data-end]').forEach((el) => {
    el.textContent = mmss(Number(el.dataset.end) - now);
  });
}, 1000);

// ---------------------------------------------------------------------------
// dock (station systems, shuttle upgrades, armory)
// ---------------------------------------------------------------------------
function renderDock(s) {
  $('#station-line').textContent = `${s.station.tierName} · эффект: ${s.station.oxygenDelta >= 0 ? '+' : ''}${s.station.oxygenDelta} кислорода`;
  const repairBtn = `<button id="btn-repair" class="btn small-btn" ${s.tritium < 3 || s.station.integrity >= 100 ? 'disabled' : ''}>РЕМОНТ +10% · 30 ◆</button>`;
  $('#station-box').innerHTML = `
    <div class="row gap spread"><span class="small">ЦЕЛОСТНОСТЬ</span><span style="color:${s.station.tierColor}" class="small">${s.station.integrity}%</span></div>
    <div class="integrity-bar"><div class="fill hull" style="width:${s.station.integrity}%; background:linear-gradient(90deg, #235, ${s.station.tierColor})"></div></div>
    <div class="row gap">${repairBtn}<span class="small dim">3 трития = +1% · износ за заплыв: 5 + сектор (+3 за гибель)</span></div>
    ${s.buildings.map((b) => `
      <div class="station-row">
        <div><div class="b-name">${esc(b.name)}</div><div class="b-desc">${esc(b.desc)}</div></div>
        <div class="dim small">${esc(b.spec || '')}${b.prod !== undefined ? ` · сейчас: ${fmt(b.prod)}/ч` : ''}${b.capValue !== undefined ? ` · ёмкость: ${fmt(b.capValue)}` : ''}</div>
        <div class="lvl">УР. ${b.level}/${b.max}</div>
        ${b.cost === null ? '<span class="cost dim">МАКС</span>'
          : `<button class="btn small-btn upg-building" data-id="${b.id}" ${s.tritium < b.cost ? 'disabled' : ''}>${fmt(b.cost)} ◆</button>`}
      </div>`).join('')}`;

  $('#shuttle-tabs').innerHTML = s.shuttles.map((sh) => `
    <button class="shuttle-tab ${sh.id === app.dockShuttle ? 'active' : ''} ${sh.unlocked ? '' : 'locked'}" data-id="${sh.id}">
      ${esc(sh.name)} ${sh.unlocked ? `· ур. ${Object.values(sh.levels).reduce((a, b) => a + b, 0)}` : '· ЗАКРЫТ'}
    </button>`).join('');
  $$('.shuttle-tab').forEach((b) => b.addEventListener('click', () => {
    const sh = s.shuttles[Number(b.dataset.id)];
    if (!sh.unlocked) { toast('КОРПУС ЗАКРЫТ', sh.unlockDesc); return; }
    app.dockShuttle = Number(b.dataset.id);
    saveSelection();
    renderDock(app.state);
  }));

  const sh = s.shuttles[app.dockShuttle] || s.shuttles[0];
  $('#shuttle-info').innerHTML = sh.unlocked
    ? `<b style="color:${sh.accent}">${esc(sh.name)}</b> — ${esc(sh.role)}. ${esc(sh.desc)}<br>
       ${sh.bonuses.map((x) => `· ${esc(x)}`).join('<br>')}<br>
       <span class="dim">Корпус ${sh.preview.hullMax} · Гарпун ${sh.preview.harpoon} · O₂ ${sh.preview.oxygenMax} · Спасается при гибели ${sh.preview.salvagePct}%</span>`
    : `Закрыт: ${esc(sh.unlockDesc)}.`;

  $('#shuttle-upgrades').innerHTML = app.meta.upgrades.map((u) => {
    const lvl = sh.levels[u.id];
    const cost = sh.costs[u.id];
    const pips = Array.from({ length: u.max }, (_, i) => `<span class="pip ${i < lvl ? 'on' : ''}"></span>`).join('');
    return `<div class="upg-row">
      <div><div class="b-name">${esc(u.name)}</div><div class="b-desc">${esc(u.desc)}</div></div>
      <div><span class="pips">${pips}</span></div>
      <div class="lvl">УР. ${lvl}/${u.max}</div>
      ${cost === null ? '<span class="cost dim">МАКС</span>'
        : `<button class="btn small-btn upg-shuttle" data-u="${u.id}" ${s.tritium < cost || !sh.unlocked ? 'disabled' : ''}>${fmt(cost)} ◆</button>`}
    </div>`;
  }).join('');

  $('#armory').innerHTML = `
    <div class="row gap spread mb"><span class="small dim">Запас склада переживает заплывы и гибели. В отсек берётся: до 6 модулей и до 3 баллонов.</span></div>
    ${app.meta.items.map((it) => `
      <div class="armory-row">
        <div><div class="b-name">${esc(it.name)}</div><div class="b-desc">${esc(it.desc)}</div></div>
        <div class="lvl">СКЛАД: ${s.consumables[it.id]}</div>
        <button class="btn small-btn buy-item" data-id="${it.id}" data-qty="1" ${s.tritium < it.cost ? 'disabled' : ''}>×1 · ${it.cost} ◆</button>
        <button class="btn small-btn buy-item" data-id="${it.id}" data-qty="5" ${s.tritium < it.cost * 5 ? 'disabled' : ''}>×5 · ${it.cost * 5} ◆</button>
      </div>`).join('')}`;

  $('#btn-repair').addEventListener('click', () => act('/api/station/repair', { steps: 10 }, 'РЕМОНТ'));
  $$('.upg-building').forEach((b) => b.addEventListener('click', () => act('/api/building/upgrade', { id: b.dataset.id }, 'МОДЕРНИЗАЦИЯ')));
  $$('.upg-shuttle').forEach((b) => b.addEventListener('click', () => act('/api/shuttle/upgrade', { shuttle: app.dockShuttle, upgrade: b.dataset.u }, 'МОДЕРНИЗАЦИЯ')));
  $$('.buy-item').forEach((b) => b.addEventListener('click', () => act('/api/item/buy', { id: Number(b.dataset.id), qty: Number(b.dataset.qty) }, 'СКЛАД')));
  renderArtifacts(s);
}

// ---------------------------------------------------------------------------
// dock: ancient artifacts collection and the per-shuttle 3-slot loadout
// ---------------------------------------------------------------------------
function artifactEffectSummary(fx) {
  if (!fx) return '';
  const parts = [];
  const flat = (v, label) => { if (v) parts.push(`${v > 0 ? '+' : ''}${v} ${label}`); };
  flat(fx.hullMax, 'корпус');
  flat(fx.oxygenMax, 'O₂');
  flat(fx.harpoon, 'гарпун');
  flat(fx.armor, 'броня');
  flat(fx.scannerLevels, 'сканер');
  flat(fx.nodeFlat, 'к залежи');
  flat(fx.repairBonus, 'ремонт');
  flat(fx.healOnKill, 'за убийство');
  flat(fx.oxygenRefillBonus, 'O₂ баллона');
  flat(fx.hazardResist, 'защита от опасностей');
  flat(fx.acidResist, 'защита от кислоты');
  flat(fx.oxygenLeakResist, 'защита утечек');
  if (fx.durationPct) parts.push(`цикл ${Math.round(fx.durationPct * 100)}%`);
  if (fx.damageTakenPct) parts.push(`входящий урон ${Math.round(fx.damageTakenPct * 100)}%`);
  if (fx.tritiumPct) parts.push(`тритий +${Math.round(fx.tritiumPct * 100)}%`);
  if (fx.critChance) parts.push(`крит +${Math.round(fx.critChance * 100)}%`);
  if (fx.critEvery) parts.push(`крит каждый ${fx.critEvery}-й бой`);
  if (fx.itemDropChance) parts.push(`дроп элиты +${Math.round(fx.itemDropChance * 100)}%`);
  if (fx.startShield) parts.push(`щит ${fx.startShield} на ${fx.startShieldEvents} соб.`);
  if (fx.regenEvery) parts.push(`регенерация каждые ${fx.regenEvery} соб.`);
  return parts.join(' · ');
}

// Mirror of the backend scaleArtifactEffect: levels multiply every base bonus;
// the «every N-th event» perks get more frequent (interval is divided).
function scaledArtifactEffect(effect, level) {
  const lvl = Math.max(1, Math.floor(Number(level) || 1));
  const out = {};
  for (const [key, value] of Object.entries(effect || {})) {
    if (typeof value !== 'number') continue;
    if (lvl === 1) out[key] = value;
    else if (key === 'critEvery' || key === 'regenEvery') out[key] = Math.max(1, Math.round(value / lvl));
    else out[key] = Math.round(value * lvl * 1e6) / 1e6;
  }
  return out;
}

function renderArtifacts(s) {
  const defs = app.meta.artifacts || [];
  const sh = s.shuttles[app.dockShuttle] || s.shuttles[0];
  const owned = new Set(s.artifacts || []);
  const levels = s.artifactLevels || [];
  const levelOf = (id) => (owned.has(id) ? Math.max(1, Number(levels[id]) || 1) : 0);
  const slots = sh.artifactSlots || [0, 0, 0];
  $('#artifact-progress').textContent = `· СОБРАНО ${owned.size} / ${defs.length}`;
  const effectLine = artifactEffectSummary(sh.artifactEffects);
  $('#artifact-current').innerHTML = `Челнок <b style="color:${sh.accent}">${esc(sh.name)}</b> ·
    слотов занято ${slots.filter((v) => v > 0).length} / ${app.meta.artifactSlots || 3}
    ${effectLine ? `<span class="dim"> · ${esc(effectLine)}</span>` : '<span class="dim"> · артефакты не экипированы</span>'}`;

  const slotHtml = [0, 1, 2].map((slot) => {
    const stored = slots[slot] || 0;
    const def = stored > 0 ? defs[stored - 1] : null;
    if (!def) {
      return `<div class="artifact-slot empty"><span class="artifact-slot-num">СЛОТ ${slot + 1}</span>
        <span class="dim">ПУСТО</span></div>`;
    }
    const spr = spriteCanvas(`artifact${def.id}`, 2);
    const lvl = levelOf(def.id) || 1;
    return `<button class="artifact-slot filled" data-art-slot="${slot}" style="--art-color:${def.color}"
      title="Снять артефакт">
      <span class="artifact-slot-num">СЛОТ ${slot + 1}</span>
      ${spr ? `<img class="artifact-sprite" src="${spr.toDataURL()}" alt="">` : ''}
      <span class="artifact-slot-name">${esc(def.name)} <span class="artifact-lvl">УР. ${lvl}</span></span>
      <span class="artifact-slot-hint dim">нажмите, чтобы снять</span>
    </button>`;
  }).join('');
  $('#artifact-slots').innerHTML = slotHtml;

  $('#artifact-grid').innerHTML = defs.map((def) => {
    const has = owned.has(def.id);
    const lvl = levelOf(def.id) || 1;
    const slot = slots.indexOf(def.id + 1);
    const equipped = slot >= 0;
    const spr = spriteCanvas(`artifact${def.id}`, 2);
    const img = spr ? `<img class="artifact-sprite" src="${spr.toDataURL()}" alt="">` : '';
    const scaled = has ? artifactEffectSummary(scaledArtifactEffect(def.effect, lvl)) : '';
    return `<button class="artifact-card ${has ? 'owned' : 'locked'} ${equipped ? 'equipped' : ''}"
      data-artifact="${def.id}" style="--art-color:${def.color}" ${has ? '' : 'disabled'}>
      <span class="artifact-card-top">${img}
        <span class="artifact-name">${has ? esc(def.name) : 'НЕ НАЙДЕН'}</span>
        ${has ? `<span class="artifact-lvl">УР. ${lvl}</span>` : ''}
      </span>
      <span class="artifact-desc">${has ? esc(def.desc) : 'Боссы и элитная фауна иногда оставляют их после себя; осколки встречаются в пещерах и ковчегах.'}</span>
      ${has && lvl > 1 && scaled ? `<span class="artifact-scaled">БОНУСЫ ×${lvl}: ${esc(scaled)}</span>` : ''}
      <span class="artifact-state">${equipped ? `СЛОТ ${slot + 1} · СНЯТЬ` : (has ? 'НАДЕТЬ' : '')}</span>
    </button>`;
  }).join('');
  renderArtifactFuse(owned, levels, defs.length);

  $$('#artifact-slots .artifact-slot.filled').forEach((el) => el.addEventListener('click', () => {
    artifactAction('/api/artifact/unequip', { shuttle: app.dockShuttle, slot: Number(el.dataset.artSlot) });
  }));
  $$('#artifact-grid .artifact-card').forEach((el) => el.addEventListener('click', () => {
    const id = Number(el.dataset.artifact);
    const nowSlots = (s.shuttles[app.dockShuttle]?.artifactSlots) || [];
    if (nowSlots.includes(id + 1)) artifactAction('/api/artifact/unequip', { shuttle: app.dockShuttle, artifact: id });
    else artifactAction('/api/artifact/equip', { shuttle: app.dockShuttle, artifact: id });
  }));
}

function renderArtifactFuse(owned, levels, total) {
  const box = $('#artifact-fuse');
  if (!box) return;
  const lvlOf = (id) => Math.max(1, Number(levels[id]) || 1);
  const full = owned.size === total;
  let lowest = 0;
  let lowestCount = 0;
  if (owned.size) {
    lowest = Infinity;
    for (const id of owned) lowest = Math.min(lowest, lvlOf(id));
    for (const id of owned) if (lvlOf(id) === lowest) lowestCount++;
  }
  const maxLevel = app.meta.artifactMaxLevel || 99;
  if (full && lowest > 0 && lowest < maxLevel) {
    box.innerHTML = `<div class="artifact-fuse-row">
      <button id="btn-artifact-fuse" class="btn primary">СЛИТЬ АРТЕФАКТЫ</button>
      <span class="small dim">Слияние: ${lowestCount} арт. ур. ${lowest} → 1 случайный артефакт ур. ${lowest + 1}.
        Артефакты более высоких уровней сохраняются.</span></div>`;
    $('#btn-artifact-fuse').addEventListener('click', fuseArtifactsAction);
  } else {
    const why = !full
      ? `Для слияния нужна полная коллекция артефактов: ${owned.size} / ${total}.`
      : 'Достигнут максимальный уровень артефактов.';
    box.innerHTML = `<div class="artifact-fuse-row">
      <button id="btn-artifact-fuse" class="btn primary" disabled>СЛИТЬ АРТЕФАКТЫ</button>
      <span class="small dim">${esc(why)}</span></div>`;
  }
}

async function fuseArtifactsAction() {
  try {
    const r = await api('/api/artifact/fuse', {});
    await refreshState();
    renderFrame(true);
    for (const id of r.achievements || []) {
      const a = app.meta.achievements.find((x) => x.id === id);
      if (a) toast('ДОСТИЖЕНИЕ', `${a.name} — ${a.desc} (+${a.score})`);
    }
    showFusionResult(r);
  } catch (err) {
    toast('АРТЕФАКТЫ ДРЕВНИХ', err.message);
  }
}

function showFusionResult(r) {
  const def = app.meta.artifacts?.[r.artifact];
  if (!def) return;
  const spr = spriteCanvas(`artifact${def.id}`, 4);
  const img = spr ? `<img class="artifact-sprite fusion-sprite" src="${spr.toDataURL()}" alt="">` : '';
  const summary = artifactEffectSummary(scaledArtifactEffect(def.effect, r.level));
  showModal(`
    <div class="report-title" style="color:${def.color}">СЛИЯНИЕ ЗАВЕРШЕНО</div>
    <div class="dim small mb">АРТЕФАКТЫ ДРЕВНИХ // РЕЗУЛЬТАТ СЛИЯНИЯ</div>
    <div class="fusion-result">
      ${img}
      <div class="fusion-text">
        <div class="fusion-name" style="color:${def.color}">${esc(def.name)}</div>
        <div class="fusion-level">УРОВЕНЬ ${r.level}</div>
        <div class="small dim">${esc(def.desc)}</div>
        ${summary ? `<div class="small fusion-bonus">БОНУСЫ ×${r.level}: ${esc(summary)}</div>` : ''}
      </div>
    </div>
    <div class="small dim mt">Уничтожено артефактов: ${r.destroyed} · сохранено артефактов высших уровней: ${r.preserved}.</div>
    <div class="row gap mt"><button class="btn primary" id="btn-fusion-ok">ПРИНЯТЬ</button></div>
  `);
  $('#btn-fusion-ok').addEventListener('click', hideModal);
}

async function artifactAction(path, body) {
  try {
    const r = await api(path, body);
    const def = app.meta.artifacts?.[r.artifact];
    const sh = app.state.shuttles[r.shuttle];
    await refreshState();
    renderFrame(true);
    for (const id of r.achievements || []) {
      const a = app.meta.achievements.find((x) => x.id === id);
      if (a) toast('ДОСТИЖЕНИЕ', `${a.name} — ${a.desc} (+${a.score})`);
    }
    if (r.equipped) toast('АРТЕФАКТ', `${def?.name || 'Артефакт'} экипирован на «${sh?.name || 'челнок'}» (слот ${r.slot + 1}).`);
    else if (def) toast('АРТЕФАКТ', `${def.name} снят с «${sh?.name || 'челнок'}».`);
  } catch (err) {
    toast('АРТЕФАКТЫ ДРЕВНИХ', err.message);
  }
}

async function act(path, body, head) {
  try {
    const r = await api(path, body);
    for (const id of r.achievements || []) {
      const a = app.meta.achievements.find((x) => x.id === id);
      if (a) toast('ДОСТИЖЕНИЕ', `${a.name} — ${a.desc} (+${a.score})`);
    }
    await refreshState();
    renderFrame(true);
    return r;
  } catch (err) {
    toast(head, err.message);
  }
}

// ---------------------------------------------------------------------------
// dive tab
// ---------------------------------------------------------------------------
$('#btn-launch').addEventListener('click', () => { if (!app.state?.dive) switchTab('dive'); });
$('#btn-launch-go').addEventListener('click', launchDive);
$('#btn-recall').addEventListener('click', async () => {
  if (!confirm('Аварийное всплытие сохранит только 70% добытого груза. Подтвердить?')) return;
  try {
    const r = await api('/api/dive/recall', {});
    app.shownDiveId = r.result.diveId ?? app.shownDiveId;
    showReport(r.result);
    await refreshState();
    renderFrame(true);
  } catch (err) { toast('ВСПЛЫТИЕ', err.message); }
});

function renderDiveTab(s, force = false) {
  const active = !!s.dive;
  $('#dive-launcher').classList.toggle('hidden', active);
  $('#dive-active').classList.toggle('hidden', !active);
  if (active) { renderDiveActive(s); return; }

  // launcher
  if (force || needRender('launcher', [s.shuttles, s.maxTarget, s.abyssalReadyAt, s.station, s.tritium])) {
    const abReady = Date.now() + app.skew >= s.abyssalReadyAt;
    // восстановленный из localStorage выбор мог устареть (корпус закрыт,
    // сектор не открыт, абиссаль на кулдауне) — тихо откатываем к доступному
    if (!s.shuttles[app.launcher.shuttle]?.unlocked) app.launcher.shuttle = 0;
    if (app.launcher.abyssal && !abReady) app.launcher.abyssal = false;
    if (app.launcher.target > s.maxTarget) app.launcher.target = s.maxTarget;
    $('#launcher-shuttles').innerHTML = s.shuttles.map((sh) => {
      const spr = spriteCanvas(sh.key, 3);
      const img = spr ? `<img class="sprite" src="${spr.toDataURL()}" alt="">` : '';
      return `
      <div class="sh-card ${sh.id === app.launcher.shuttle ? 'active' : ''} ${sh.unlocked ? '' : 'locked'}" data-id="${sh.id}" style="border-color:${sh.id === app.launcher.shuttle ? sh.accent : ''}">
        <div class="sh-name" style="color:${sh.accent}">${esc(sh.name)}</div>
        ${img}
        <div class="small dim">${sh.unlocked ? esc(sh.role) : 'ЗАКРЫТ'}</div>
        ${sh.unlocked ? `<div class="small dim">К:${sh.preview.hullMax} Г:${sh.preview.harpoon} O₂:${sh.preview.oxygenMax}</div>` : `<div class="small" style="color:var(--text-muted)">${esc(sh.unlockDesc)}</div>`}
      </div>`;
    }).join('');
    $$('#launcher-shuttles .sh-card').forEach((card) => card.addEventListener('click', () => {
      const sh = s.shuttles[Number(card.dataset.id)];
      if (!sh.unlocked) { toast('КОРПУС ЗАКРЫТ', sh.unlockDesc); return; }
      app.launcher.shuttle = Number(card.dataset.id);
      saveSelection();
      renderDiveTab(app.state, true);
    }));

    const targets = [];
    for (let t = 1; t <= Math.max(1, s.maxTarget); t++) {
      const biome = app.meta.biomes[t - 1];
      const locked = t > s.maxTarget;
      targets.push(`<button class="target-btn ${app.launcher.target === t && !app.launcher.abyssal ? 'active' : ''} ${locked ? 'locked' : ''}" data-t="${t}">
        СЕКТОР ${String(t).padStart(2, '0')}<br><span class="small dim">${biome.chapter}</span><br><span class="small dim">${biome.depthLabel}</span></button>`);
    }
    targets.push(`<button class="target-btn abyssal ${app.launcher.abyssal ? 'active' : ''} ${abReady ? '' : 'locked'}" data-t="10">
      АБИССАЛЬ<br><span class="small dim">МЁРТВАЯ РАВНИНА · 60 мин</span><br><span class="small dim">${abReady ? 'доступна' : 'кулдаун ' + hhmm(s.abyssalReadyAt - Date.now() - app.skew)}</span></button>`);
    $('#launcher-targets').innerHTML = targets.join('');
    $$('#launcher-targets .target-btn').forEach((b) => b.addEventListener('click', () => {
      const t = Number(b.dataset.t);
      if (t === 10 && Date.now() + app.skew < s.abyssalReadyAt) { toast('АБИССАЛЬ', 'Равнина ещё дышит после прошлого заплыва.'); return; }
      if (t !== 10 && t > s.maxTarget) { toast('ГЛУБИНА ЗАКРЫТА', `Сначала завершите заплыв до сектора ${s.maxTarget}.`); return; }
      app.launcher.abyssal = t === 10;
      if (t !== 10) app.launcher.target = t;
      saveSelection();
      renderDiveTab(app.state, true);
    }));

    const sh = s.shuttles[app.launcher.shuttle];
    const mode = app.launcher.abyssal ? 'АБИССАЛЬ' : `СЕКТОР ${String(app.launcher.target).padStart(2, '0')}`;
    const speed = sh?.unlocked ? (sh.id === 1 ? 0.9 : 1) : 1;
    const minutes = (app.launcher.abyssal ? 60 : 20 + 12 * app.launcher.target) * speed *
      (sh?.preview?.durationMult || 1) / (app.meta.timeScale || 1);
    $('#launcher-summary').innerHTML = `Маршрут: <b>${mode}</b> на «${esc(sh?.name || '')}» · расчётное время: ~${hhmm(minutes * 60000)} ·
      исход (успех / аварийное всплытие / гибель) определится по ходу погружения.`;
    $('#btn-launch-go').disabled = !(sh?.unlocked);
  }
}

async function launchDive() {
  try {
    $('#btn-launch-go').disabled = true;
    await api('/api/dive/start', {
      shuttle: app.launcher.shuttle,
      target: app.launcher.target,
      mode: app.launcher.abyssal ? 'abyssal' : 'dive',
    });
    await refreshState();
    renderFrame(true);
  } catch (err) {
    toast('ПУСКОВАЯ ПАЛУБА', err.message);
  } finally {
    $('#btn-launch-go').disabled = false;
  }
}

// live dive view: interpolation between polls
function startDiveAnim() {
  if (app.divePoll) return;
  app.divePoll = setInterval(() => {
    if (app.tab === 'dive') tickDiveAnim();
  }, 1000);
  if (!diveRafRunning) {
    diveRafRunning = true;
    requestAnimationFrame(diveLoop);
  }
}

function stopDiveAnim() {
  if (app.divePoll) { clearInterval(app.divePoll); app.divePoll = null; }
}

let diveRafRunning = false;
function diveLoop(ts) {
  if (!app.state?.dive) { diveRafRunning = false; return; }
  const dt = Math.min(200, ts - (app.diveAnim.lastFrame || ts));
  app.diveAnim.lastFrame = ts;
  paintDiveScene($('#dive-canvas'), dt);
  requestAnimationFrame(diveLoop);
}

function tickDiveAnim() {
  const s = app.state;
  if (!s?.dive) return;
  renderDiveActive(s);
}

function renderDiveActive(s) {
  const p = s.dive;
  const biome = app.meta.biomes[p.target === 10 ? 8 : p.target - 1] || app.meta.biomes[0];
  const pal = p.target === 10 ? { water1: '#10202a', water2: '#142a34', floor: '#0a141a', accent: '#53d6c4' } : biome.palette;
  const now = Date.now();
  const remain = p.endsAt - now - app.skew;
  const phaseName = { descent: 'ПОГРУЖЕНИЕ', bottom: 'РАБОТА НА ГРУНТЕ', ascent: 'ПОДЪЁМ' }[p.phase] || '';
  const placeName = p.target === 10 ? 'АБИССАЛЬ // МЁРТВАЯ РАВНИНА' : (biome.sector || `СЕКТОР ${String(p.target).padStart(2, '0')}`);

  $('#dive-headline').innerHTML =
    `<span>${esc(placeName)}</span>
     <span style="color:var(--amber)">${phaseName} · ${mmss(remain)}</span>`;

  const hullPct = Math.max(0, (p.hull / p.hullMax) * 100);
  const o2Pct = Math.max(0, (p.oxygen / p.oxygenMax) * 100);
  $('#gauge-hull').style.width = `${hullPct}%`;
  $('#gauge-hull-v').textContent = `${Math.round(p.hull)}/${p.hullMax}`;
  $('#gauge-o2').style.width = `${o2Pct}%`;
  $('#gauge-o2-v').textContent = `${Math.round(p.oxygen)}/${p.oxygenMax}`;
  $('#gauge-depth').style.width = `${(p.pct * 100).toFixed(1)}%`;
  $('#gauge-depth-v').textContent = `${fmt(Math.round(p.depth))} м`;
  $('#dive-progress-fill').style.width = `${(p.pct * 100).toFixed(1)}%`;

  const lost = p.hull <= 0 || p.events.some((e) => e.k === 'death');
  const recall = $('#btn-recall');
  recall.disabled = lost;
  recall.textContent = lost ? 'КОРПУС РАЗРУШЕН' : 'АВАРИЙНОЕ ВСПЛЫТИЕ (70%)';

  if (needRender('diveLog', p.events.map((e) => e.t))) {
    $('#dive-log').innerHTML = p.events.map((e) => `
      <div class="log-line k-${esc(e.k)}">
        <span class="t">-${mmss(p.durationMs - e.t)}</span>
        <span class="ic">${logIcon(e.k)}</span>
        <span class="tx">${esc(e.tx)}${e.tr ? ` <span class="dim">[◆ ${fmt(e.tr)}]</span>` : ''}</span>
      </div>`).join('');
    $('#dive-log').scrollTop = $('#dive-log').scrollHeight;
  }

  const shKey = ['bath', 'dragonfly', 'nautilus', 'symbiont', 'geyser'][p.shuttle] || 'bath';
  const depthMax = p.target === 10 ? 12500 : (app.meta.biomes[p.target - 1]?.depth || 12000);
  updateDiveScene({ progress: p, shuttleKey: shKey, palette: pal, depthMax });
  if (!diveRafRunning) { diveRafRunning = true; requestAnimationFrame(diveLoop); }
}

function logIcon(k) {
  return { log: '…', tritium: '◆', enemy: '✖', kill: '†', boss: '☠', hazard: '⚠', oxygen: 'O₂', item: '✚', lore: '▣', artifact: '✦', status: '!', death: '☠', surface: '▲' }[k] || '·';
}

// ---------------------------------------------------------------------------
// dive report
// ---------------------------------------------------------------------------
function reportBrief(r) {
  const style = r.outcome === 'success' ? 'var(--green)' : r.outcome === 'recall' ? 'var(--amber)' : 'var(--crimson)';
  const name = r.outcome === 'success' ? 'УСПЕХ' : r.outcome === 'recall' ? 'АВАРИЙНОЕ ВСПЛЫТИЕ' : 'ЧЕЛНОК ПОТЕРЯН';
  return `<span style="color:${style}"><b>${name}</b></span> · сектор ${r.mode === 'abyssal' ? 'АБИССАЛЬ' : String(r.target).padStart(2, '0')} ·
    добыто ◆${fmt(r.mined)}, на склад передано ◆${fmt(r.kept)}, фауны ${fmt(r.killsTotal)}.`;
}

function showReport(r) {
  const style = r.outcome === 'success' ? 'var(--green)' : r.outcome === 'recall' ? 'var(--amber)' : 'var(--crimson)';
  const title = r.outcome === 'success' ? 'ВСПЛЫТИЕ УСПЕШНО' : r.outcome === 'recall' ? 'АВАРИЙНОЕ ВСПЛЫТИЕ' : 'ЧЕЛНОК ПОТЕРЯН';
  const killsHtml = Object.entries(r.kills || {}).map(([sp, n]) => {
    const e = app.meta.enemies.find((x) => x.id === sp);
    return `<div class="stat-line"><span>${esc(e ? e.name : sp)}</span><span class="v">×${n}</span></div>`;
  }).join('') || '<div class="dim small">Фауна разошлась без потерь.</div>';
  const loreHtml = (r.lore || []).length
    ? `Найдены хроники: ${(r.lore || []).map((i) => `«${esc(app.meta.lore[i]?.title || i)}»`).join(', ')} — см. Архив.`
    : '';
  const achHtml = (r.achievements || []).length
    ? `Достижения: ${(r.achievements || []).map((id) => app.meta.achievements.find((a) => a.id === id)?.name || id).join(', ')}.`
    : '';
  const unlockHtml = (r.unlocked || []).length ? `Открыты корпуса: ${(r.unlocked || []).join(', ')}.` : '';
  const artFound = r.artifactsFound || [];
  const artKept = r.artifactsKept || [];
  const artName = (id) => app.meta.artifacts?.[id]?.name || `артефакт #${id}`;
  const artifactHtml = artFound.length
    ? (artKept.length
      ? `<div class="small mt" style="color:var(--amber)">Артефакты Древних в коллекцию: ${artFound.map(artName).map(esc).join(', ')}.</div>`
      : `<div class="small mt" style="color:var(--crimson)">Найденные артефакты потеряны: ${artFound.map(artName).map(esc).join(', ')}.</div>`)
    : '';
  showModal(`
    <div class="report-title" style="color:${style}">${title}</div>
    <div class="dim small mb">${r.mode === 'abyssal' ? 'АБИССАЛЬ' : 'СЕКТОР ' + String(r.target).padStart(2, '0')} // бортовой отчёт</div>
    <div class="stat-line"><span>Добыто трития</span><span class="v">◆ ${fmt(r.mined)}</span></div>
    <div class="stat-line"><span>Передано на склад (${Math.round((r.salvageMult || (r.outcome === 'success' ? 1 : 0.7)) * 100)}%)</span><span class="v">◆ ${fmt(r.kept)}</span></div>
    <div class="stat-line"><span>Фауна уничтожена</span><span class="v">${fmt(r.killsTotal)}</span></div>
    ${killsHtml}
    ${loreHtml ? `<div class="small mt" style="color:var(--magenta)">${loreHtml}</div>` : ''}
    ${artifactHtml}
    ${achHtml ? `<div class="small mt" style="color:var(--amber)">${achHtml}</div>` : ''}
    ${unlockHtml ? `<div class="small mt" style="color:var(--green)">${unlockHtml}</div>` : ''}
    <div class="row gap mt"><button class="btn primary" onclick="document.getElementById('modal').classList.add('hidden')">ПРИНЯТЬ</button></div>
  `);
  api('/api/ratings?board=tritium').catch(() => {}); // warm the leaderboards cache
}

// ---------------------------------------------------------------------------
// bar (chat)
// ---------------------------------------------------------------------------
function updateBarBadge() {
  $('#bar-badge').classList.toggle('hidden', app.chat.unread <= 0);
}

function connectChat() {
  if (!app.chat.es) {
    const es = new EventSource(`/api/chat/stream?token=${app.token}`);
    es.onmessage = (m) => {
      try {
        const { message } = JSON.parse(m.data);
        if (message) { appendChat(message); }
      } catch { /* ignore */ }
    };
    es.onerror = () => { /* EventSource auto-reconnects */ };
    app.chat.es = es;
  }
  api(`/api/chat`).then((r) => {
    $('#chat-box').innerHTML = '';
    r.messages.forEach(appendChat);
  }).catch(() => {});
}

function appendChat(m) {
  const box = $('#chat-box');
  if (box.querySelector(`[data-mid="${m.id}"]`)) return;
  const el = document.createElement('div');
  el.className = `chat-line ${m.system ? 'system' : ''}`;
  el.dataset.mid = m.id;
  const t = new Date(m.ts).toLocaleTimeString('ru-RU', { hour: '2-digit', minute: '2-digit' });
  el.innerHTML = `<span class="ts">${t}</span><span class="who">${m.system ? '⚓' : ''} ${esc(m.name)}:</span> <span class="txt">${esc(m.text)}</span>`;
  box.appendChild(el);
  box.scrollTop = box.scrollHeight;
  if (m.id > app.chat.lastId) {
    app.chat.lastId = m.id;
    if (app.tab !== 'bar' && !m.system) { app.chat.unread++; updateBarBadge(); }
  }
}

$('#auth-form').addEventListener('submit', (e) => e.preventDefault());

$('#chat-form').addEventListener('submit', async (e) => {
  e.preventDefault();
  $('#chat-error').textContent = '';
  const text = $('#chat-input').value.trim();
  if (!text) return;
  try {
    const r = await api('/api/chat', { text });
    $('#chat-input').value = '';
    appendChat(r.message);
    for (const id of r.achievements || []) {
      const a = app.meta.achievements.find((x) => x.id === id);
      if (a) toast('ДОСТИЖЕНИЕ', `${a.name} — ${a.desc} (+${a.score})`);
    }
  } catch (err) {
    $('#chat-error').textContent = err.message;
  }
});

// ---------------------------------------------------------------------------
// station (dock) subpages — same pattern as the ratings/archive tabs
// ---------------------------------------------------------------------------
const DOCK_SUBS = ['systems', 'shuttles', 'artifacts', 'armory'];

$$('#dock-tabs .tab-btn').forEach((b) => b.addEventListener('click', () => {
  app.dockSub = b.dataset.sub;
  $$('#dock-tabs .tab-btn').forEach((x) => x.classList.toggle('active', x === b));
  DOCK_SUBS.forEach((k) => $(`#dock-${k}`).classList.toggle('hidden', k !== app.dockSub));
  renderFrame(true); // перерисовать видимую секцию по свежему состоянию
}));

// ---------------------------------------------------------------------------
// ratings
// ---------------------------------------------------------------------------
$$('#ratings-tabs .tab-btn').forEach((b) => b.addEventListener('click', () => {
  app.board = b.dataset.board;
  $$('#ratings-tabs .tab-btn').forEach((x) => x.classList.toggle('active', x === b));
  loadRatings();
}));

async function loadRatings() {
  const r = await api(`/api/ratings?board=${app.board}`);
  $('#ratings-title').textContent = `ЛИДЕРЫ // ${r.board.toUpperCase()}`;
  const unit = { 'Тритий': '◆', 'Фауна': '†', 'Заплывы': '⌛', 'Глубина': 'с.', 'Достижения': 'оч.' }[r.board] || '';
  $('#ratings-table tbody').innerHTML = r.rows.length
    ? r.rows.map((row, i) => `<tr class="${i === 0 ? 'top1' : ''}"><td>${row.rank}</td><td>${esc(row.name)}</td><td class="num">${fmt(row.v)} ${unit}</td></tr>`).join('')
    : '<tr><td colspan="3" class="dim">Пока пусто. Будьте первым.</td></tr>';
  $('#ratings-totals').textContent = `Исследователей: ${fmt(r.totals.players)} · собрано трития: ◆${fmt(r.totals.tritium)} · уничтожено фауны: ${fmt(r.totals.fauna)}`;
  const names = Object.fromEntries(app.meta.enemies.map((e) => [e.id, e.name]));
  $('#bestiary-global tbody').innerHTML = r.bestiary.length
    ? r.bestiary.map((b) => `<tr><td>${esc(names[b.species] || b.species)}</td><td class="num">${fmt(b.v)}</td></tr>`).join('')
    : '<tr><td colspan="2" class="dim">Фауна пока переживает всех.</td></tr>';
}

// ---------------------------------------------------------------------------
// archive (lore / bestiary / achievements)
// ---------------------------------------------------------------------------
$$('#archive-tabs .tab-btn').forEach((b) => b.addEventListener('click', () => {
  app.sub = b.dataset.sub;
  $$('#archive-tabs .tab-btn').forEach((x) => x.classList.toggle('active', x === b));
  $('#archive-lore').classList.toggle('hidden', app.sub !== 'lore');
  $('#archive-bestiary').classList.toggle('hidden', app.sub !== 'bestiary');
  $('#archive-achievements').classList.toggle('hidden', app.sub !== 'achievements');
  loadArchive();
}));

async function loadArchive() {
  if (app.sub === 'lore') {
    const r = await api('/api/lore');
    $('#archive-lore').innerHTML = `
      <div class="dim small">Открыто ${r.discovered} из ${r.total}. Терминалы И’Тарров встречаются в глубинах — читайте и переживайте.</div>
      ${r.entries.map((e) => e.locked
        ? `<div class="card locked"><h4>▒▒▒▒▒▒▒▒</h4><div class="src">ЗАПИСЬ НЕ ВОССТАНОВЛЕНА</div><div class="txt">Сигнал потерян. Возможно, терминал ждёт вас в одной из следующих глубин.</div></div>`
        : `<div class="card"><h4>${esc(e.title)}</h4><div class="src">${esc(e.source)}</div><div class="txt">${esc(e.text)}</div></div>`).join('')}`;
  } else if (app.sub === 'bestiary') {
    const r = await api('/api/bestiary');
    $('#archive-bestiary').innerHTML = app.meta.enemies.map((e) => {
      const spr = spriteCanvas(e.id, e.id === 'abyssmaw' ? 0.75 : 3);
      const img = spr ? `<img class="sprite" src="${spr.toDataURL()}" alt="">` : '';
      return `<div class="card">
        ${img}
        <h4>${esc(e.name)}</h4>
        <div class="src">${esc(e.role)} · ${esc(e.habitat)}</div>
        <div class="txt">${esc(e.desc)}</div>
        <div class="small dim mt">Корпус: ${e.hp} · Урон: ${e.dmg} · Броня: ${e.armor} · Тритий: ${e.tritium}</div>
        <div class="kills-line">Вами: ${fmt(r.mine[e.id] || 0)} · всеми: ${fmt(r.global[e.id] || 0)}</div>
      </div>`;
    }).join('');
  } else {
    const s = app.state;
    const have = s.achievements || {};
    $('#archive-achievements').innerHTML = app.meta.achievements.map((a) => `
      <div class="card ach-card ${have[a.id] ? 'done' : 'locked'}">
        <span class="score">+${a.score}</span>
        <h4>${have[a.id] ? '✔' : '🔒'} ${esc(a.name)}</h4>
        <div class="txt">${esc(a.desc)}</div>
      </div>`).join('');
  }
}

// ---------------------------------------------------------------------------
// go
// ---------------------------------------------------------------------------
boot().catch((err) => {
  $('#auth-error').textContent = `Станция не отвечает: ${err.message}`;
  $('#screen-auth').classList.remove('hidden');
});
