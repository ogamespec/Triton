// Idle economy, station condition and timed events.
//
// Everything is "lazy": no timers. Each profile stores last_tick and every
// state-changing request first folds elapsed real time into resources
// (tritium production, repair drones). This keeps 200 players cheap — work
// is proportional to requests, not to the number of simulated machines.
'use strict';

import { config } from './config.js';
import { q, one, j, pj } from './db.js';
import { BUILDINGS, warehouseCap, SHUTTLES } from './data.js';

export const MIN_INTEGRITY = 1; // the station never fully collapses in the web version

export function profileOf(userId) {
  let p = one('SELECT * FROM profiles WHERE user_id = ?', userId);
  if (!p) {
    q(`INSERT INTO profiles (user_id, last_tick, buildings, shuttle_levels, stats) VALUES (?, ?, '{}', '{}', '{}')`,
      userId, Date.now());
    p = one('SELECT * FROM profiles WHERE user_id = ?', userId);
  }
  return p;
}

export const buildings = (p) => {
  const b = pj(p.buildings, {});
  for (const def of BUILDINGS) if (typeof b[def.id] !== 'number') b[def.id] = 0;
  return b;
};
export const shuttleLevels = (p) => {
  const s = pj(p.shuttle_levels, {});
  for (const sh of SHUTTLES) {
    if (!s[sh.id]) s[sh.id] = { hull: 0, harpoon: 0, reactor: 0, salvage: 0, scanner: 0 };
  }
  return s;
};

/** Fold elapsed time into a profile: tritium production + repair drones. */
export function tickProfile(userId) {
  const p = profileOf(userId);
  const b = buildings(p);
  const nowMs = Date.now();
  const hours = (nowMs - p.last_tick) / 3.6e6;
  if (hours <= 0) return p;

  let tritium = p.tritium;
  let integrity = p.station_integrity;
  let dirty = false;

  const prod = BUILDINGS.find((x) => x.id === 'extractor').prod(b.extractor || 0);
  if (prod > 0) {
    const cap = warehouseCap(b.warehouse || 0);
    // storm windows boost production ×mult for exactly the overlapped time
    const stormHours = (stormOverlapMs(p.last_tick, nowMs) / 3.6e6) * (stormWindow().mult - 1);
    const gained = Math.min(prod * (hours + stormHours), Math.max(0, cap - tritium));
    if (gained >= 1) {
      tritium += Math.floor(gained);
      dirty = true;
    }
  }
  if (b.drones > 0 && integrity < 100) {
    integrity = Math.min(100, integrity + b.drones * hours);
    dirty = true;
  }

  if (dirty) {
    q('UPDATE profiles SET tritium = ?, station_integrity = ?, last_tick = ? WHERE user_id = ?',
      Math.floor(tritium), Math.round(integrity * 100) / 100, nowMs, userId);
  } else {
    q('UPDATE profiles SET last_tick = ? WHERE user_id = ?', nowMs, userId);
  }
  return one('SELECT * FROM profiles WHERE user_id = ?', userId);
}

export function addTritium(userId, amount) {
  const p = profileOf(userId);
  const cap = warehouseCap(buildings(p).warehouse || 0);
  const v = Math.max(0, Math.min(cap, p.tritium + amount));
  q('UPDATE profiles SET tritium = ? WHERE user_id = ?', v, userId);
  return v;
}

// ---- Station condition (meta timer, adapted for multiplayer: floors at 1%) ----
export function stationTier(integrity) {
  if (integrity <= 0) return { key: 'collapsed', name: 'КОЛЛАПС', color: '#bc2c4e' };
  if (integrity < 25) return { key: 'critical', name: 'КРИТИЧЕСКИЙ РЕЖИМ', color: '#ff5c6e' };
  if (integrity < 50) return { key: 'emergency', name: 'АВАРИЙНЫЙ РЕЖИМ', color: '#ffbe5c' };
  if (integrity < 75) return { key: 'working', name: 'РАБОЧИЙ РЕЖИМ', color: '#4fe3e0' };
  return { key: 'stable', name: 'ШТАТНЫЙ РЕЖИМ', color: '#45d68d' };
}

export function stationOxygenDelta(integrity) {
  const t = stationTier(integrity).key;
  if (t === 'stable') return 10;
  if (t === 'emergency') return -15;
  if (t === 'critical') return -30;
  return 0;
}

export const stationWear = (sector, died) => 5 + Math.min(Math.max(sector, 1), 9) + (died ? 3 : 0);

export function wearStation(userId, sector, died) {
  const p = profileOf(userId);
  const v = Math.max(MIN_INTEGRITY, Math.round((p.station_integrity - stationWear(sector, died)) * 100) / 100);
  q('UPDATE profiles SET station_integrity = ? WHERE user_id = ?', v, userId);
  return v;
}

export function repairStation(userId, steps) {
  const p = profileOf(userId);
  const costPer = 3;
  const want = Math.min(Math.floor(steps), 10);
  const maxByTritium = Math.floor(p.tritium / costPer);
  const maxByIntegrity = Math.ceil(100 - p.station_integrity);
  const n = Math.max(0, Math.min(want, maxByTritium, maxByIntegrity));
  if (n <= 0) return { repaired: 0, spent: 0 };
  const v = Math.min(100, p.station_integrity + n);
  q('UPDATE profiles SET tritium = tritium - ?, station_integrity = ? WHERE user_id = ?',
    n * costPer, Math.round(v * 100) / 100, userId);
  return { repaired: n, spent: n * costPer };
}

// ---- Timed events -------------------------------------------------------------
/** Transport convoy: daily [convoyHour:convoyMinute, +convoyMinutes) local time. */
export function convoyWindow(ref = new Date()) {
  const start = new Date(ref);
  start.setHours(config.convoyHour, config.convoyMinute, 0, 0);
  let startMs = start.getTime();
  if (startMs > ref.getTime()) startMs -= 86400000; // today's window not yet open — yesterday's may be active
  const endMs = startMs + config.convoyMinutes * 60000;
  const nextMs = endMs <= ref.getTime() ? startMs + 86400000 : startMs;
  return { active: endMs > ref.getTime() && startMs <= ref.getTime(), startMs, endMs, nextMs };
}

/** Tritium storm: epoch-aligned global boost window. */
export function stormWindow(nowMs = Date.now()) {
  const period = config.stormPeriodHours * 3600000;
  const window = config.stormWindowMinutes * 60000;
  const phase = Math.floor(nowMs / period);
  const startMs = phase * period;
  const endMs = startMs + window;
  const active = nowMs < endMs;
  return {
    active, startMs, endMs, phase,
    nextStartMs: active ? startMs + period : startMs + period,
    mult: 2,
  };
}

/** Total storm-window overlap (ms) inside [t0, t1] — for exact lazy production. */
export function stormOverlapMs(t0, t1) {
  const period = config.stormPeriodHours * 3600000;
  const window = config.stormWindowMinutes * 60000;
  if (t1 <= t0) return 0;
  let total = 0;
  const first = Math.floor(t0 / period);
  const last = Math.ceil(t1 / period);
  for (let k = first; k <= last; k++) {
    const s = k * period;
    const e = s + window;
    total += Math.max(0, Math.min(t1, e) - Math.max(t0, s));
  }
  return total;
}

/** Sell tritium to the convoy at a premium (freight payment). */
export function convoySell(userId, amount) {
  const w = convoyWindow();
  if (!w.active) return { error: 'Конвой не в доке. Окно приёмки: ежедневно ' +
    String(config.convoyHour).padStart(2, '0') + ':' + String(config.convoyMinute).padStart(2, '0') + '.' };
  const p = profileOf(userId);
  const n = Math.min(Math.floor(amount), Math.floor(p.tritium), 500);
  if (n <= 0) return { error: 'Нечего ставить на приёмку (лимит партии — 500).' };
  const gained = Math.round(n * 1.3);
  q('UPDATE profiles SET tritium = tritium - ? WHERE user_id = ?', n, userId);
  const cap = warehouseCap(buildings(p).warehouse || 0);
  const back = Math.min(cap, p.tritium - n + gained);
  q('UPDATE profiles SET tritium = ? WHERE user_id = ?', back, userId);
  // Freight income counts toward the "tritium collected" leaderboard too.
  q('UPDATE users SET tritium_total = tritium_total + ? WHERE id = ?', gained - n, userId);
  return { sold: n, gained, rate: 1.3 };
}

// ---- Shuttle unlocks -----------------------------------------------------------
export function loreDiscovered(stats) {
  return stats.lore || [];
}

export function evaluateUnlocks(userId) {
  const p = profileOf(userId);
  const stats = pj(p.stats, {});
  const unlocked = new Set(pj(p.unlocked, [0]));
  const reason = {};
  for (const sh of SHUTTLES) {
    if (unlocked.has(sh.id)) continue;
    const { kind, value } = sh.unlock;
    let ok = false;
    if (kind === 'always') ok = true;
    if (kind === 'sector') ok = (stats.best_sector || 0) >= value;
    if (kind === 'lore') ok = loreDiscovered(stats).length >= value;
    if (kind === 'dives') ok = (stats.dives_done || 0) >= value;
    if (kind === 'abyssal') ok = !!stats.abyssal_survived;
    if (ok) { unlocked.add(sh.id); reason[sh.id] = sh.name; }
  }
  if (Object.keys(reason).length) {
    q('UPDATE profiles SET unlocked = ? WHERE user_id = ?', j([...unlocked]), userId);
  }
  return { unlocked: [...unlocked], newly: Object.values(reason) };
}

/** Highest sector a player may target: best completed + 1 (Abyssal handled separately). */
export function maxTargetSector(stats) {
  return Math.min(9, (stats.best_sector || 0) + 1);
}
