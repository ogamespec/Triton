// REST API: registration, personal state, dock modernization, dive control,
// timed events (convoy / storm / abyssal), leaderboards, bestiary, bar chat.
'use strict';

import { config } from './config.js';
import { q, one, all, j, pj, now } from './db.js';
import * as auth from './auth.js';
import * as chat from './chat.js';
import {
  ENEMIES, BIOMES, SHUTTLES, UPGRADES, BUILDINGS, ITEMS, LORE, ACHIEVEMENTS,
  ARTIFACTS, upgradeCost, buildingCost, warehouseCap, ENEMY_BY_ID,
} from './data.js';
import {
  tickProfile, profileOf, buildings, shuttleLevels, stationTier,
  stationOxygenDelta, repairStation, convoyWindow, stormWindow, convoySell,
  evaluateUnlocks, maxTargetSector,
} from './economy.js';
import { buildSim, activeDive, recallDive, progressOf } from './sim.js';
import { checkAchievements } from './achievements.js';
import {
  ARTIFACT_COUNT, ARTIFACT_SLOTS, ARTIFACT_MAX_LEVEL, artifactLoadout, artifactEffectsForShuttle,
  saveArtifactLoadout, fuseArtifacts,
} from './artifacts.js';

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------
const json = (res, code, obj) => {
  const body = JSON.stringify(obj);
  res.writeHead(code, { 'Content-Type': 'application/json; charset=utf-8', 'Cache-Control': 'no-store' });
  res.end(body);
};

const bearer = (req, query) => {
  const h = req.headers.authorization || '';
  if (h.startsWith('Bearer ')) return h.slice(7);
  // EventSource cannot send headers — allow the SSE stream to take a token
  // from the query string as a fallback.
  return query ? query.get('token') : null;
};

// Brute-force throttle keyed by ip+login (NAT-friendly: a lobby full of
// players behind one address can still register in parallel).
const authAttempts = new Map();
function authThrottled(ip, login) {
  const key = `${ip}:${login || ''}`;
  const last = authAttempts.get(key) || 0;
  if (now() - last < 300) return true;
  authAttempts.set(key, now());
  return false;
}

// ---------------------------------------------------------------------------
// payload builders
// ---------------------------------------------------------------------------
function publicMeta() {
  return {
    enemies: ENEMIES.map((e) => ({
      id: e.id, name: e.name, role: e.role, desc: e.desc, habitat: e.habitat,
      hp: e.hp, dmg: e.dmg, armor: e.armor, tritium: e.tritium,
      boss: e.boss, mech: e.mech, poison: e.poison, glow: e.glow,
    })),
    biomes: BIOMES,
    shuttles: SHUTTLES,
    upgrades: UPGRADES,
    buildings: BUILDINGS.map((b) => ({ id: b.id, name: b.name, desc: b.desc, base: b.base, mult: b.mult, max: b.max, spec: b.spec })),
    items: ITEMS,
    lore: LORE.map(([title, source], i) => ({ id: i, title, source })),
    achievements: ACHIEVEMENTS,
    artifacts: ARTIFACTS.map((a) => ({ id: a.id, name: a.name, desc: a.desc, color: a.color, effect: a.effect })),
    artifactSlots: ARTIFACT_SLOTS,
    artifactMaxLevel: ARTIFACT_MAX_LEVEL,
    abyssalCooldownSec: config.abyssalCooldownSec,
    timeScale: config.timeScale,
    convoy: { hour: config.convoyHour, minute: config.convoyMinute, minutes: config.convoyMinutes },
  };
}

function statePayload(user) {
  tickProfile(user.id);
  // activeDive finalizes lazily and mutates the profile — re-read after it.
  const dive = activeDive(user.id);
  const p = profileOf(user.id);
  const b = buildings(p);
  const lv = shuttleLevels(p);
  const stats = pj(p.stats, {});
  const unlocked = pj(p.unlocked, [0]);
  const art = artifactLoadout(p);
  const tier = stationTier(p.station_integrity);
  const extractor = BUILDINGS.find((x) => x.id === 'extractor');
  const cap = warehouseCap(b.warehouse || 0);

  const lastDone = one(
    `SELECT id, mode, shuttle, target, started_at, result FROM dives
     WHERE user_id = ? AND status = 'done' ORDER BY id DESC LIMIT 1`,
    user.id);

  return {
    user: { id: user.id, login: user.login },
    tritium: p.tritium, cap,
    productionPerHour: extractor.prod(b.extractor || 0),
    station: {
      integrity: Math.round(p.station_integrity),
      tier: tier.key, tierName: tier.name, tierColor: tier.color,
      oxygenDelta: stationOxygenDelta(p.station_integrity),
      repairCost: 3,
    },
    buildings: BUILDINGS.map((def) => {
      const level = b[def.id] || 0;
      return {
        id: def.id, name: def.name, desc: def.desc, spec: def.spec,
        level, max: def.max,
        cost: level >= def.max ? null : buildingCost(def, level),
        prod: def.id === 'extractor' ? extractor.prod(level) : undefined,
        capValue: def.id === 'warehouse' ? cap : undefined,
      };
    }),
    shuttles: SHUTTLES.map((sh) => {
      const l = lv[sh.id];
      const fx = artifactEffectsForShuttle(p, sh.id);
      return {
        id: sh.id, name: sh.name, role: sh.role, desc: sh.desc, bonuses: sh.bonuses,
        unlocked: unlocked.includes(sh.id), unlockDesc: sh.unlockDesc, accent: sh.accent,
        levels: l,
        costs: Object.fromEntries(UPGRADES.map((u) => [u.id, l[u.id] >= u.max ? null : upgradeCost(u, l[u.id])])),
        artifactSlots: art.slots[sh.id],
        artifactEffects: fx,
        preview: {
          hullMax: Math.max(25, 60 + 12 * l.hull + sh.hp + fx.hullMax),
          harpoon: Math.max(2, 4 + l.harpoon + sh.dmg + fx.harpoon),
          oxygenMax: Math.max(40, 100 + 6 * b.refinery + sh.oxygen +
            stationOxygenDelta(p.station_integrity) + fx.oxygenMax),
          salvagePct: Math.min(85, 25 + 10 * l.salvage + (sh.salvage || 0)),
          durationMult: Math.max(0.5, 1 + fx.durationPct),
        },
      };
    }),
    consumables: pj(p.consumables, [0, 0, 0, 0]),
    artifacts: art.owned,
    artifactLevels: art.levels,
    artifactSlots: art.slots,
    artifactCount: art.owned.length,
    artifactTotal: ARTIFACT_COUNT,
    stats: {
      ...stats,
      loreCount: (stats.lore || []).length,
      artifactCount: art.owned.length,
      artifactTotal: ARTIFACT_COUNT,
      achScore: one('SELECT ach_score AS v FROM users WHERE id = ?', user.id).v,
    },
    achievements: pj(p.achievements, {}),
    unlocked: unlocked,
    abyssalReadyAt: p.abyssal_ready_at,
    maxTarget: maxTargetSector(stats),
    dive: dive && !dive.done ? dive.progress : null,
    lastResult: lastDone ? { diveId: lastDone.id, target: lastDone.target, mode: lastDone.mode, shuttle: lastDone.shuttle, ...pj(lastDone.result, {}) } : null,
    events: {
      convoy: convoyWindow(),
      storm: stormWindow(),
      abyssalCooldownSec: config.abyssalCooldownSec,
    },
    online: { count: auth.onlineCount(), list: auth.onlineList(10) },
    serverNow: now(),
  };
}

// ---------------------------------------------------------------------------
// route handlers
// ---------------------------------------------------------------------------
const routes = [];
const route = (method, path, handler, opts = {}) => routes.push({ method, path, handler, opts });

route('POST', '/api/register', (ctx) => {
  if (authThrottled(ctx.ip, ctx.body.login)) return json(ctx.res, 429, { error: 'Слишком часто. Подождите секунду.' });
  const r = auth.register(ctx.body.login, ctx.body.password);
  if (r.error) return json(ctx.res, 400, r);
  json(ctx.res, 200, { ok: true, token: r.token, login: r.login });
  chat.system(`В бар «Каллисто-II» поднялся новый исследователь — ${r.login}.`);
}, { public: true });

route('POST', '/api/login', (ctx) => {
  if (authThrottled(ctx.ip, ctx.body.login)) return json(ctx.res, 429, { error: 'Слишком часто. Подождите секунду.' });
  const r = auth.login(ctx.body.login, ctx.body.password);
  if (r.error) return json(ctx.res, 400, r);
  json(ctx.res, 200, { ok: true, token: r.token, login: r.login });
}, { public: true });

route('POST', '/api/logout', (ctx) => {
  auth.logout(bearer(ctx.req, ctx.query));
  json(ctx.res, 200, { ok: true });
}, { public: true });

route('GET', '/api/meta', (ctx) => json(ctx.res, 200, publicMeta()), { public: true });

route('GET', '/api/state', (ctx) => json(ctx.res, 200, statePayload(ctx.user)));

route('POST', '/api/dive/start', (ctx) => {
  const user = ctx.user;
  const cur = activeDive(user.id);
  if (cur && !cur.done) return json(ctx.res, 400, { error: 'Челнок уже в воде. Дождитесь всплытия или дайте команду аварийного всплытия.' });

  const p = tickProfile(user.id);
  const stats = pj(p.stats, {});
  const unlocked = pj(p.unlocked, [0]);
  const mode = ctx.body.mode === 'abyssal' ? 'abyssal' : 'dive';
  const shuttleId = Number(ctx.body.shuttle ?? 0);
  const sh = SHUTTLES.find((s) => s.id === shuttleId);
  if (!sh) return json(ctx.res, 400, { error: 'Нет такого корпуса.' });
  if (!unlocked.includes(shuttleId)) return json(ctx.res, 400, { error: `Корпус «${sh.name}» ещё не открыт: ${sh.unlockDesc}.` });

  let target;
  if (mode === 'abyssal') {
    target = 10;
    if (now() < p.abyssal_ready_at) {
      const wait = Math.ceil((p.abyssal_ready_at - now()) / 60000);
      return json(ctx.res, 400, { error: `Абиссаль откроется через ${wait} мин — равнина ещё дышит после прошлого заплыва.` });
    }
  } else {
    target = Math.round(Number(ctx.body.target ?? 1));
    if (!Number.isInteger(target) || target < 1) return json(ctx.res, 400, { error: 'Неверная глубина.' });
    if (target > maxTargetSector(stats)) {
      return json(ctx.res, 400, { error: `Глубина закрыта: сначала завершите заплыв до сектора ${maxTargetSector(stats)}.` });
    }
  }

  // load the kit from dock stock (unused amounts come back after the dive)
  const stock = pj(profileOf(user.id).consumables, [0, 0, 0, 0]);
  const loaded = [Math.min(6, stock[0]), Math.min(6, stock[1]), Math.min(6, stock[2]), Math.min(3, stock[3])];
  const seed = (Number(user.id) * 1000003 + now() + Math.floor(Math.random() * 1e9)) >>> 0;
  const startedAt = now();
  const sim = buildSim({ userId: user.id, shuttleId, target, mode, seed, startedAt });
  q('UPDATE profiles SET consumables = ? WHERE user_id = ?',
    j(stock.map((v, i) => Math.max(0, v - loaded[i]))), user.id);

  const endsAt = startedAt + sim.durationMs;
  const info = q(
    `INSERT INTO dives (user_id, mode, shuttle, target, started_at, ends_at, status, sim)
     VALUES (?, ?, ?, ?, ?, ?, 'active', ?)`,
    user.id, mode, shuttleId, target, startedAt, endsAt, j(sim));
  const fresh = one('SELECT * FROM dives WHERE id = ?', Number(info.lastInsertRowid));
  json(ctx.res, 200, { ok: true, dive: progressOf(fresh, startedAt) });
});

route('POST', '/api/dive/recall', (ctx) => {
  const r = recallDive(ctx.user.id);
  if (r.error) return json(ctx.res, 400, r);
  json(ctx.res, 200, { ok: true, result: r.result });
});

route('POST', '/api/building/upgrade', (ctx) => {
  const p = tickProfile(ctx.user.id);
  const def = BUILDINGS.find((x) => x.id === ctx.body.id);
  if (!def) return json(ctx.res, 400, { error: 'Нет такой системы станции.' });
  const b = buildings(p);
  const level = b[def.id] || 0;
  if (level >= def.max) return json(ctx.res, 400, { error: 'Достигнут максимальный уровень.' });
  const cost = buildingCost(def, level);
  if (p.tritium < cost) return json(ctx.res, 400, { error: `Не хватает трития: нужно ${cost}.` });
  q('UPDATE profiles SET tritium = tritium - ?, buildings = ? WHERE user_id = ?',
    cost, j({ ...b, [def.id]: level + 1 }), ctx.user.id);
  json(ctx.res, 200, { ok: true, level: level + 1 });
});

route('POST', '/api/shuttle/upgrade', (ctx) => {
  const p = tickProfile(ctx.user.id);
  const sh = SHUTTLES.find((s) => s.id === Number(ctx.body.shuttle));
  const def = UPGRADES.find((u) => u.id === ctx.body.upgrade);
  if (!sh || !def) return json(ctx.res, 400, { error: 'Неверный контур модернизации.' });
  if (!pj(p.unlocked, [0]).includes(sh.id)) return json(ctx.res, 400, { error: 'Корпус не открыт.' });
  const lv = shuttleLevels(p);
  const l = lv[sh.id];
  if (l[def.id] >= def.max) return json(ctx.res, 400, { error: 'Достигнут максимальный уровень.' });
  const cost = upgradeCost(def, l[def.id]);
  if (p.tritium < cost) return json(ctx.res, 400, { error: `Не хватает трития: нужно ${cost}.` });
  l[def.id]++;
  q('UPDATE profiles SET tritium = tritium - ?, shuttle_levels = ? WHERE user_id = ?',
    cost, j(lv), ctx.user.id);
  json(ctx.res, 200, { ok: true, levels: l });
});

// ---- ancient artifacts: collection loadout (three slots per shuttle) ---------
route('POST', '/api/artifact/equip', (ctx) => {
  const p = tickProfile(ctx.user.id);
  const shuttleId = Number(ctx.body.shuttle);
  const sh = SHUTTLES.find((s) => s.id === shuttleId);
  if (!sh) return json(ctx.res, 400, { error: 'Нет такого корпуса.' });
  if (!pj(p.unlocked, [0]).includes(shuttleId)) {
    return json(ctx.res, 400, { error: `Корпус «${sh.name}» ещё не открыт: ${sh.unlockDesc}.` });
  }
  const artifactId = Number(ctx.body.artifact);
  if (!Number.isInteger(artifactId) || artifactId < 0 || artifactId >= ARTIFACT_COUNT) {
    return json(ctx.res, 400, { error: 'Нет такого артефакта.' });
  }
  const loadout = artifactLoadout(p);
  if (!loadout.owned.includes(artifactId)) {
    return json(ctx.res, 400, { error: 'Этот артефакт ещё не найден.' });
  }
  const slots = loadout.slots[shuttleId];
  const stored = artifactId + 1;
  let slot = slots.indexOf(stored);
  if (slot < 0) {
    slot = slots.indexOf(0);
    if (slot < 0) {
      return json(ctx.res, 400, { error: 'Все три слота заняты — снимите один артефакт.' });
    }
    slots[slot] = stored;
    saveArtifactLoadout(ctx.user.id, loadout);
  }
  const ach = checkAchievements(ctx.user.id);
  json(ctx.res, 200, {
    ok: true, equipped: true, slot, slots, artifact: artifactId, shuttle: shuttleId,
    achievements: ach.newly,
  });
});

route('POST', '/api/artifact/unequip', (ctx) => {
  const p = tickProfile(ctx.user.id);
  const shuttleId = Number(ctx.body.shuttle);
  const sh = SHUTTLES.find((s) => s.id === shuttleId);
  if (!sh) return json(ctx.res, 400, { error: 'Нет такого корпуса.' });
  const loadout = artifactLoadout(p);
  const slots = loadout.slots[shuttleId];
  let slot = -1;
  if (ctx.body.slot !== undefined) {
    slot = Number(ctx.body.slot);
    if (!Number.isInteger(slot) || slot < 0 || slot >= ARTIFACT_SLOTS) {
      return json(ctx.res, 400, { error: 'Нет такого слота артефакта.' });
    }
    if (slots[slot] <= 0) return json(ctx.res, 400, { error: 'Слот уже пуст.' });
  } else if (ctx.body.artifact !== undefined) {
    const artifactId = Number(ctx.body.artifact);
    slot = Number.isInteger(artifactId) ? slots.indexOf(artifactId + 1) : -1;
    if (slot < 0) return json(ctx.res, 400, { error: 'Этот артефакт не экипирован на выбранном челноке.' });
  } else {
    return json(ctx.res, 400, { error: 'Укажите слот или артефакт.' });
  }
  const artifactId = slots[slot] - 1;
  slots[slot] = 0;
  saveArtifactLoadout(ctx.user.id, loadout);
  const ach = checkAchievements(ctx.user.id);
  json(ctx.res, 200, {
    ok: true, equipped: false, slot, slots, artifact: artifactId, shuttle: shuttleId,
    achievements: ach.newly,
  });
});

// ---- ancient artifacts: fuse the lowest tier into one artifact +1 level ----
route('POST', '/api/artifact/fuse', (ctx) => {
  const p = tickProfile(ctx.user.id);
  // Full-collection achievements are checked before fusion shrinks the
  // collection back down.
  const pre = checkAchievements(ctx.user.id);
  const result = fuseArtifacts(p, Math.random);
  if (!result.ok) return json(ctx.res, 400, { error: result.error });
  q('UPDATE profiles SET artifacts = ?, artifact_levels = ?, artifact_slots = ? WHERE user_id = ?',
    j(result.owned), j(result.levels), j(result.slots), ctx.user.id);
  const ach = checkAchievements(ctx.user.id);
  const newly = [...new Set([...pre.newly, ...ach.newly])];
  json(ctx.res, 200, {
    ok: true, artifact: result.artifactId, level: result.level, fromLevel: result.fromLevel,
    destroyed: result.destroyed, preserved: result.preserved, effect: result.effect,
    artifacts: result.owned, artifactLevels: result.levels, artifactSlots: result.slots,
    achievements: newly,
  });
});

route('POST', '/api/item/buy', (ctx) => {
  const p = tickProfile(ctx.user.id);
  const item = ITEMS.find((i) => i.id === Number(ctx.body.id));
  if (!item) return json(ctx.res, 400, { error: 'Нет такого снаряжения.' });
  const qty = Math.max(1, Math.min(20, Math.round(Number(ctx.body.qty ?? 1))));
  const cost = item.cost * qty;
  if (p.tritium < cost) return json(ctx.res, 400, { error: `Не хватает трития: нужно ${cost}.` });
  const cur = pj(p.consumables, [0, 0, 0, 0]);
  cur[item.id] += qty;
  q('UPDATE profiles SET tritium = tritium - ?, consumables = ? WHERE user_id = ?', cost, j(cur), ctx.user.id);
  json(ctx.res, 200, { ok: true, consumables: cur });
});

route('POST', '/api/station/repair', (ctx) => {
  tickProfile(ctx.user.id);
  const r = repairStation(ctx.user.id, Number(ctx.body.steps ?? 10));
  if (r.repaired <= 0) return json(ctx.res, 400, { error: 'Ремонт не требуется или нет трития на оплату (3 трития за 1%).' });
  const ach = checkAchievements(ctx.user.id);
  json(ctx.res, 200, { ok: true, ...r, achievements: ach.newly });
});

route('POST', '/api/convoy/sell', (ctx) => {
  tickProfile(ctx.user.id);
  const r = convoySell(ctx.user.id, Number(ctx.body.amount ?? 100));
  if (r.error) return json(ctx.res, 400, r);
  json(ctx.res, 200, { ok: true, ...r });
});

// ---- leaderboards -----------------------------------------------------------
const BOARDS = {
  tritium: { label: 'Тритий', sql: 'SELECT login AS name, tritium_total AS v FROM users ORDER BY v DESC, login LIMIT 20' },
  fauna: { label: 'Фауна', sql: 'SELECT login AS name, kills_total AS v FROM users ORDER BY v DESC, login LIMIT 20' },
  dives: { label: 'Заплывы', sql: 'SELECT login AS name, dives_done AS v FROM users ORDER BY v DESC, login LIMIT 20' },
  depth: { label: 'Глубина', sql: 'SELECT login AS name, best_sector AS v FROM users ORDER BY v DESC, dives_done DESC, login LIMIT 20' },
  achievements: { label: 'Достижения', sql: 'SELECT login AS name, ach_score AS v FROM users ORDER BY v DESC, login LIMIT 20' },
};

route('GET', '/api/ratings', (ctx) => {
  const board = BOARDS[ctx.query.get('board')] || BOARDS.tritium;
  const rows = all(board.sql).map((r, i) => ({ rank: i + 1, ...r }));
  const totals = one('SELECT COUNT(*) AS players, COALESCE(SUM(tritium_total),0) AS tritium, COALESCE(SUM(kills_total),0) AS fauna FROM users');
  const bestiary = all('SELECT species, SUM(kills) AS v FROM user_kills GROUP BY species ORDER BY v DESC');
  json(ctx.res, 200, { ok: true, board: board.label, rows, totals, bestiary });
}, { public: true });

route('GET', '/api/bestiary', (ctx) => {
  const mine = Object.fromEntries(all('SELECT species, kills FROM user_kills WHERE user_id = ?', ctx.user.id).map((r) => [r.species, r.kills]));
  const global = Object.fromEntries(all('SELECT species, SUM(kills) AS v FROM user_kills GROUP BY species').map((r) => [r.species, r.v]));
  json(ctx.res, 200, { ok: true, mine, global });
});

route('GET', '/api/lore', (ctx) => {
  const p = profileOf(ctx.user.id);
  const stats = pj(p.stats, {});
  const known = stats.lore || [];
  json(ctx.res, 200, {
    ok: true,
    discovered: known.length,
    total: LORE.length,
    entries: LORE.map(([title, source, text], i) => known.includes(i) ? { id: i, title, source, text } : { id: i, locked: true }),
  });
});

// ---- bar chat ----------------------------------------------------------------
route('GET', '/api/chat', (ctx) => {
  const sinceId = Number(ctx.query.get('since') || 0);
  json(ctx.res, 200, { ok: true, messages: chat.chatHistory(sinceId, 60) });
}, { public: true });

route('POST', '/api/chat', (ctx) => {
  const r = chat.postChat(ctx.user, ctx.body.text);
  if (r.error) return json(ctx.res, 400, r);
  json(ctx.res, 200, { ok: true, ...r });
});

route('GET', '/api/chat/stream', (ctx) => {
  const c = chat.addClient(ctx.res, ctx.user.id, ctx.user.login);
  ctx.res.on('close', () => chat.removeClient(c));
});

// ---------------------------------------------------------------------------
// dispatcher
// ---------------------------------------------------------------------------
export function handleApi(req, res, url, body) {
  const matched = routes.find((r) => r.method === req.method && r.path === url.pathname);
  if (!matched) return json(res, 404, { error: 'Маршрут не найден.' });

  const token = bearer(req, url.searchParams);
  const user = auth.userByToken(token);
  if (!matched.opts.public && !user) return json(res, 401, { error: 'auth' });

  const ctx = {
    req, res, body: body || {}, query: url.searchParams,
    user, ip: req.socket.remoteAddress || 'local',
  };
  try {
    matched.handler(ctx);
  } catch (err) {
    console.error(`[api] ${req.method} ${url.pathname} failed:`, err);
    if (!res.headersSent) json(res, 500, { error: 'Внутренняя ошибка станции. Инженеры уже смотрят.' });
  }
}
