// The "swim" — Triton's idle take on a dive. Players do not steer the shuttle
// in real time; a dive is a long timed event with an outcome. The whole run is
// simulated deterministically at launch (seeded RNG), producing a chronological
// event log with absolute timestamps and cumulative hull/oxygen/tritium state.
// Clients replay the revealed slice of that log, and rewards are folded into
// the profile when the clock passes the outcome. No background timers needed.
'use strict';

import { config } from './config.js';
import { q, one, j, pj } from './db.js';
import { ENEMY_BY_ID, biomeFor, LORE, SHUTTLES, ARTIFACTS } from './data.js';
import {
  profileOf, buildings, shuttleLevels, stationOxygenDelta, wearStation,
  addTritium, stormWindow, evaluateUnlocks, loreDiscovered, maxTargetSector,
} from './economy.js';
import { checkAchievements } from './achievements.js';
import {
  artifactLoadout, artifactEffectsForShuttle, rollArtifactDrop, artifactCollectionFull, commitArtifacts,
} from './artifacts.js';

// Deterministic PRNG (mulberry32) so a dive log can be trusted and replayed.
function mulberry32(seed) {
  let a = seed >>> 0;
  return () => {
    a |= 0; a = (a + 0x6D2B79F5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

const pick = (rng, arr) => arr[Math.floor(rng() * arr.length)];
const range = (rng, lo, hi) => lo + rng() * (hi - lo);
const irange = (rng, lo, hi) => Math.round(range(rng, lo, hi));

// Boss fights are gated by harpoon power — a clear upgrade goal between dives.
const BOSS_GATE = {
  scorpion: { need: 5,  dmg: 12 },
  keeper:   { need: 6,  dmg: 18 },
  crypto:   { need: 7,  dmg: 20 },
  maw:      { need: 8,  dmg: 25 },
  abyssmaw: { need: 10, dmg: 30 },
};

// Same two elite species as `.elite = true` in src/data.cpp. Bosses are
// handled separately by the BOSS_GATE branches.
const ELITE_SPECIES = new Set(['scorpion', 'weaver']);

export const diveMinutes = (target, mode, speedMult = 1) => {
  const base = mode === 'abyssal' ? 60 : 20 + 12 * target;
  return base * speedMult;
};

/**
 * Generate the full deterministic event log for a dive.
 * Returns { durationMs, events, meta } — stored as the dive's `sim` column.
 */
export function buildSim({ userId, shuttleId, target, mode, seed, startedAt }) {
  const p = profileOf(userId);
  const b = buildings(p);
  const lv = shuttleLevels(p)[shuttleId] || {};
  const sh = SHUTTLES.find((s) => s.id === shuttleId) || SHUTTLES[0];
  const stats = pj(p.stats, {});
  const stock = pj(p.consumables, [0, 0, 0, 0]);

  const rng = mulberry32(seed);
  const biome = biomeFor(target);
  const isAbyssal = mode === 'abyssal';
  const artifactFx = artifactEffectsForShuttle(p, shuttleId);
  const fx = (key) => Number(artifactFx[key]) || 0;
  const ownedArtifacts = new Set(artifactLoadout(p).owned);
  const pendingArtifacts = new Set();

  // --- shuttle/kit parameters -------------------------------------------------
  const hullMax = Math.max(25, 60 + 12 * (lv.hull || 0) + (sh.hp || 0) + fx('hullMax'));
  let harpoon = Math.max(2, 4 + (lv.harpoon || 0) + (sh.dmg || 0) + fx('harpoon'));
  const harpoonStart = harpoon;
  const oxygenMax = Math.max(40, 100 + 6 * (b.refinery || 0) + (sh.oxygen || 0) +
    stationOxygenDelta(p.station_integrity) + fx('oxygenMax'));
  const armorFlat = Math.max(0, -(sh.armorTaken || 0)) + fx('armor');
  const scannerMult = Math.pow(0.94, (lv.scanner || 0) + fx('scannerLevels'));
  const damageScale = Math.max(0.25, 1 + fx('damageTakenPct'));
  const stealthMult = sh.stealth || 1;
  const aggroMult = sh.aggro || 1;
  const speedMult = sh.speed || 1;
  const durationFactor = Math.max(0.5, 1 + fx('durationPct'));
  const tritiumBonus = (amount) => Math.max(1, Math.round(amount * (1 + fx('tritiumPct'))));
  const critChance = Math.min(0.95, Math.max(0, 0.12 + fx('critChance')));
  const critEvery = Math.max(0, Math.trunc(fx('critEvery')));
  const eliteArtifactChance = Math.min(1, 0.30 + fx('itemDropChance'));
  const loaded = {
    repair: Math.min(6, stock[0] || 0),
    cell: Math.min(6, stock[1] || 0),
    antidote: Math.min(6, stock[2] || 0),
    oxygen: Math.min(3, stock[3] || 0),
  };
  const kit = { ...loaded, antidote: loaded.antidote + (sh.id === 3 ? 1 : 0) };
  const used = { repair: 0, cell: 0, antidote: 0, oxygen: 0 };
  const use = (item) => { if (kit[item] > 0) { kit[item]--; used[item]++; return true; } return false; };

  // --- timeline ----------------------------------------------------------------
  const minutes = diveMinutes(target, mode, speedMult) * durationFactor;
  const durationMs = Math.round(minutes * 60000 / config.timeScale);
  const T = (frac) => Math.round(durationMs * frac);

  const depthMax = biome.depth;
  const depthAt = (t) => {
    const f = Math.min(1, Math.max(0, t / durationMs));
    if (f < 0.4) { const u = f / 0.4; return depthMax * (u * u * (3 - 2 * u)); }
    if (f < 0.65) return depthMax;
    const u = (f - 0.65) / 0.35; return depthMax * (1 - u * u * (3 - 2 * u));
  };

  // Scheduled actions, then strict chronological processing. Each action either
  // produces an event or stays silent; hull/oxygen/tritium accumulate in order.
  const actions = [];
  const times = (count, from, to) => {
    const arr = [];
    for (let i = 0; i < count; i++) arr.push(range(rng, from, to));
    return arr.sort((x, y) => x - y);
  };

  const scanDmg = (v) => Math.max(0, Math.round(v * scannerMult * damageScale) - armorFlat);

  for (const f of times(Math.round((4 + target * 1.2) * aggroMult), 0.05, 0.95)) actions.push({ f, kind: 'fight' });
  for (const f of times(Math.max(3, Math.round(biome.nodes * 0.6)), 0.04, 0.96)) actions.push({ f, kind: 'node' });
  for (const f of times(2 + Math.floor(target / 2), 0.08, 0.92)) actions.push({ f, kind: 'hazard' });
  if (biome.boss && !isAbyssal) actions.push({ f: 0.52, kind: 'boss', sp: biome.boss });
  if (isAbyssal) { actions.push({ f: 0.35, kind: 'boss', sp: 'abyssmaw' }); actions.push({ f: 0.75, kind: 'boss', sp: 'abyssmaw' }); }
  const known = new Set(loreDiscovered(stats));
  const unknownLore = LORE.map((_, i) => i).filter((i) => !known.has(i));
  if (unknownLore.length && rng() < 0.6) actions.push({ f: 0.6 + rng() * 0.2, kind: 'lore', li: pick(rng, unknownLore) });
  // Relic shards in caves/arks: the idle analogue of SDL's ObjType::Artifact.
  // They always temper the harpoon (+1 for the rest of this dive) and, if the
  // collection has room, carry a random unowned artifact home.
  const relicChance = isAbyssal ? 0.65 : target >= 9 ? 0.30 : 0.40;
  for (let i = 0, n = isAbyssal ? 2 : 1; i < n; i++) {
    if (rng() < relicChance) actions.push({ f: range(rng, 0.27, 0.88), kind: 'relic' });
  }
  for (const f of times(kit.repair, 0.3, 0.95)) actions.push({ f, kind: 'repair' });
  for (const f of times(6, 0.1, 0.9)) actions.push({ f, kind: 'o2check' });
  actions.sort((a, b2) => a.f - b2.f);

  const events = [];
  let hull = hullMax, o2 = oxygenMax, tritium = 0, mined = 0;
  const kills = {};
  let hypoxiaLogged = false, dead = false, deathT = null;

  const push = (f, k, tx, extra = {}) => {
    const t = T(f);
    events.push({ t, k, tx, d: Math.round(depthAt(t)), h: Math.round(hull), o: Math.round(o2), tr: Math.round(tritium), ...extra });
  };

  // Artifact damage absorption. The shield eats damage until its points or
  // its dangerous-event budget run out (whichever comes first).
  let shield = Math.max(0, Math.round(fx('startShield')));
  let shieldEvents = shield > 0 ? Math.max(0, Math.round(fx('startShieldEvents'))) : 0;
  if (shield > 0 && shieldEvents === 0) shieldEvents = 999;
  const absorbDamage = (incoming) => {
    let dmg = Math.max(0, incoming);
    let absorbed = 0;
    if (dmg > 0 && shield > 0 && shieldEvents > 0) {
      absorbed = Math.min(shield, dmg);
      shield -= absorbed;
      dmg -= absorbed;
      shieldEvents--;
    }
    return { dmg, absorbed };
  };
  const healHull = (amount) => {
    if (amount <= 0 || hull <= 0) return 0;
    const before = hull;
    hull = Math.min(hullMax, hull + amount);
    return Math.round(hull - before);
  };
  let fightNo = 0;
  const rollCrit = () => {
    fightNo++;
    const forced = critEvery > 0 && fightNo % critEvery === 0;
    return forced || rng() < critChance;
  };

  push(0, 'log', isAbyssal ? biome.enterLog : `${biome.sector} — ${biome.chapter}. ${biome.enterLog}`);

  let actionNo = 0;
  for (const act of actions) {
    if (dead) break;
    const f = act.f;
    actionNo++;

    if (act.kind === 'fight') {
      const e = ENEMY_BY_ID[pick(rng, biome.pool)];
      const eDmg = Math.max(1, Math.round(e.dmg * (1 + 0.12 * (target - 1)) * range(rng, 0.85, 1.15)));
      const gain = tritiumBonus(Math.max(1, Math.round(e.tritium * (1 + 0.15 * (target - 1)) * range(rng, 0.8, 1.3))));
      if (e.dmg === 0 || e.aggro === 0) {
        tritium += gain; mined += gain;
        kills[e.id] = (kills[e.id] || 0) + 1;
        push(f, 'tritium', `${e.name}: собран тритий из пульсирующего купола (+${gain}).`);
        const harvested = healHull(fx('healOnKill'));
        if (harvested > 0) push(f, 'item', `Жатва эха: корпус +${harvested}.`);
      } else {
        const crit = rollCrit();
        let note = '';
        const power = Math.max(1, harpoon) * (crit ? 1.5 : 1);
        let dmgTaken = Math.round((Math.max(1, Math.ceil(e.hp / Math.max(1, power))) - 1) * eDmg * stealthMult * aggroMult);
        if (e.poison && kit.antidote > 0 && use('antidote')) { dmgTaken = Math.round(dmgTaken * 0.4); note += 'Психический укол снят антидотом. '; }
        if (eDmg >= 6 && kit.cell > 0 && use('cell')) { dmgTaken = 0; note += 'Разряд энергоячейки оглушил хищника. '; }
        dmgTaken = scanDmg(dmgTaken);
        const hit = absorbDamage(dmgTaken);
        hull -= hit.dmg;
        o2 = Math.max(0, o2 - 5);
        tritium += gain; mined += gain;
        kills[e.id] = (kills[e.id] || 0) + 1;
        const body = hit.dmg > 0 ? `Урон: −${hit.dmg}.` : 'Без повреждений.';
        const critNote = crit ? ' Критический удар!' : '';
        const shieldNote = hit.absorbed > 0 ? ` Щит поглотил ${hit.absorbed}.` : '';
        const harvested = healHull(fx('healOnKill'));
        const harvestNote = harvested > 0 ? ` Жатва: корпус +${harvested}.` : '';
        const extra = { sp: e.id };
        if (crit) extra.crit = 1;
        push(f, hit.dmg > 0 ? 'enemy' : 'kill',
          `${e.name} уничтожен гарпуном.${critNote} ${note}${body}${shieldNote} Тритий: +${gain}.${harvestNote}`, extra);

        // Artifacts are the prize of elite fauna (30% + the «Дар глубин» bonus).
        // The roll is uniform over all 32 artifacts; a roll of something that
        // is already owned (or already pending in this dive) yields nothing —
        // there is no reroll for another artifact.
        if (ELITE_SPECIES.has(e.id) && rng() < eliteArtifactChance) {
          const drop = rollArtifactDrop(ownedArtifacts, pendingArtifacts, rng);
          if (drop.granted) {
            pendingArtifacts.add(drop.id);
            push(f, 'artifact', `Артефакт древних: ${ARTIFACTS[drop.id].name}. Вынесите его наверх, чтобы сохранить.`,
              { aid: drop.id, source: 'elite' });
          } else if (artifactCollectionFull(ownedArtifacts, pendingArtifacts)) {
            const bonus = tritiumBonus(6);
            tritium += bonus; mined += bonus;
            push(f, 'tritium', `Коллекция артефактов полна: +${bonus} трития.`, { collectionFull: 1 });
          } else {
            push(f, 'artifact',
              `Артефакт древних: ${ARTIFACTS[drop.id].name} уже в коллекции — осколок не даёт новой находки.`,
              { duplicate: 1, source: 'elite' });
          }
        }
      }
    } else if (act.kind === 'node') {
      let amount = (3 + 2 * target) * biome.tritiumYield * range(rng, 0.8, 1.3) * (1 + 0.25 * (lv.reactor || 0));
      amount += fx('nodeFlat');
      const tAbs = startedAt + T(f);
      if (stormWindow(tAbs).active) amount *= 1.25; // tritium storm bonus
      amount = tritiumBonus(Math.max(1, Math.round(amount)));
      tritium += amount; mined += amount;
      push(f, 'tritium', `Залежь трития изъята буровым снарядом (+${amount}).`);
    } else if (act.kind === 'hazard') {
      const roll = rng();
      if (roll < 0.45) {
        const raw = Math.max(0, irange(rng, 4, 9 + target) - fx('acidResist') - fx('hazardResist'));
        const hit = absorbDamage(scanDmg(raw));
        hull -= hit.dmg;
        const shieldNote = hit.absorbed > 0 ? ` Щит поглотил ${hit.absorbed}.` : '';
        const damageNote = hit.dmg > 0 ? `(−${hit.dmg})` : '(броня выдержала)';
        push(f, 'hazard', `Кислотный карман: коррозия обшивки ${damageNote}.${shieldNote}`);
      } else if (roll < 0.75) {
        const raw = Math.max(0, irange(rng, 3, 7) - fx('hazardResist'));
        const hit = absorbDamage(scanDmg(raw));
        hull -= hit.dmg;
        const shieldNote = hit.absorbed > 0 ? ` Щит поглотил ${hit.absorbed}.` : '';
        const damageNote = hit.dmg > 0 ? `(−${hit.dmg})` : '(броня выдержала)';
        push(f, 'hazard', `Термальное жерло выбросило пар ${damageNote}.${shieldNote}`);
      } else {
        const leak = Math.max(0, irange(rng, 8, 16) - fx('oxygenLeakResist'));
        o2 = Math.max(0, o2 - leak);
        push(f, 'oxygen', `Утечка кислородного контура (−${leak} O₂). Аварийная заделка швов.`);
      }
    } else if (act.kind === 'boss') {
      const e = ENEMY_BY_ID[act.sp];
      const gate = BOSS_GATE[act.sp];
      if (harpoon >= gate.need) {
        const crit = rollCrit();
        const hit = absorbDamage(scanDmg(Math.round(gate.dmg * (crit ? 0.75 : 1))));
        hull -= hit.dmg;
        o2 = Math.max(0, o2 - 8);
        const gain = tritiumBonus(Math.round(e.tritium * (1 + 0.1 * target) * range(rng, 0.9, 1.2)));
        tritium += gain; mined += gain;
        kills[act.sp] = (kills[act.sp] || 0) + 1;
        const critNote = crit ? ' Критический удар!' : '';
        const shieldNote = hit.absorbed > 0 ? ` Щит поглотил ${hit.absorbed}.` : '';
        const damageNote = hit.dmg > 0 ? `Урон: −${hit.dmg}.` : 'Урон поглощён щитом.';
        push(f, 'boss', `${e.name} повержен заряженным выстрелом!${critNote} ${damageNote}${shieldNote} Тритий: +${gain}.`,
          { sp: act.sp, boss: 1, ...(crit ? { crit: 1 } : {}) });

        // Bosses always roll an artifact, but the uniform roll is lost when it
        // lands on an artifact that is already owned or pending in this dive.
        const drop = rollArtifactDrop(ownedArtifacts, pendingArtifacts, rng);
        if (drop.granted) {
          pendingArtifacts.add(drop.id);
          push(f, 'artifact', `Артефакт древних: ${ARTIFACTS[drop.id].name}. Вынесите его наверх, чтобы сохранить.`,
            { aid: drop.id, source: 'boss' });
        } else if (artifactCollectionFull(ownedArtifacts, pendingArtifacts)) {
          const bonus = tritiumBonus(6);
          tritium += bonus; mined += bonus;
          push(f, 'tritium', `Коллекция артефактов полна: +${bonus} трития.`, { collectionFull: 1 });
        } else {
          push(f, 'artifact',
            `Артефакт древних: ${ARTIFACTS[drop.id].name} уже в коллекции — осколок не даёт новой находки.`,
            { duplicate: 1, source: 'boss' });
        }
      } else {
        const hit = absorbDamage(scanDmg(Math.round(gate.dmg * 1.6)));
        hull -= hit.dmg;
        o2 = Math.max(0, o2 - 8);
        const shieldNote = hit.absorbed > 0 ? ` Щит поглотил ${hit.absorbed}.` : '';
        const damageNote = hit.dmg > 0 ? `Урон: −${hit.dmg}.` : 'Урон поглощён щитом.';
        push(f, 'boss', `${e.name} оказался слишком силён (гарпун ${harpoon} из ${gate.need}). Челнок ушёл из зоны боя. ${damageNote}${shieldNote}`,
          { sp: act.sp, boss: 1, fled: 1 });
      }
    } else if (act.kind === 'lore') {
      push(f, 'lore', `Терминал И’Тарров оживил хронику «${LORE[act.li][0]}» — запись занесена в архив.`, { li: act.li });
    } else if (act.kind === 'relic') {
      harpoon += 1;
      const drop = rollArtifactDrop(ownedArtifacts, pendingArtifacts, rng);
      if (drop.granted) {
        pendingArtifacts.add(drop.id);
        push(f, 'artifact',
          `Осколок И’Тарров вживляется в гарпун: урон +1 до конца погружения. Найден древний артефакт: ${ARTIFACTS[drop.id].name}. Он попадёт в коллекцию после успешного всплытия.`,
          { aid: drop.id, source: 'relic', shard: 1 });
      } else {
        push(f, 'artifact', 'Осколок И’Тарров вживляется в гарпун: урон +1 до конца погружения.',
          { source: 'relic', shard: 1 });
      }
    } else if (act.kind === 'repair') {
      const before = hull;
      hull = Math.min(hullMax, hull + 30 + fx('repairBonus'));
      if (hullMax - before > 5) push(f, 'item', `Ремкомплект задействован: корпус +${Math.round(hull - before)}.`);
      else hull = before; // no need to waste it (kit untouched)
    } else if (act.kind === 'o2check') {
      if (o2 < oxygenMax * 0.3 && kit.oxygen > 0 && use('oxygen')) {
        const before = o2;
        o2 = Math.min(oxygenMax, o2 + 35 + fx('oxygenRefillBonus'));
        push(f, 'item', `Автоматический ввод кислородного баллона (+${Math.round(o2 - before)} O₂).`);
      }
    }

    // suffocation when the tank is empty
    if (o2 <= 0 && !hypoxiaLogged) {
      hypoxiaLogged = true;
      push(f, 'status', 'ГИПОКСИЯ: баллоны пусты, корпус страдает от удушья.');
    }
    if (o2 <= 0) {
      const hit = absorbDamage(scanDmg(4));
      hull -= hit.dmg;
      if (hull <= 0) {
        const salvage = Math.min(85, Math.round(100 * (0.25 + 0.10 * (lv.salvage || 0) + (sh.salvage || 0) / 100)));
        dead = true; deathT = f;
        push(f, 'death', `КОРПУС РАЗРУШЕН на глубине ${Math.round(depthAt(T(f)))} м. Аварийный контейнер спас ${salvage}% груза.`);
        break;
      }
    } else if (hull <= 0) {
      const salvage = Math.min(85, Math.round(100 * (0.25 + 0.10 * (lv.salvage || 0) + (sh.salvage || 0) / 100)));
      dead = true; deathT = f;
      push(f, 'death', `КОРПУС РАЗРУШЕН на глубине ${Math.round(depthAt(T(f)))} м. Аварийный контейнер спас ${salvage}% груза.`);
      break;
    }

    // Кристалл регенерации: one hull point per N processed actions.
    const regenEvery = Math.max(0, Math.trunc(fx('regenEvery')));
    if (regenEvery > 0 && actionNo % regenEvery === 0) {
      const healed = healHull(1);
      if (healed > 0) push(f, 'item', `Кристалл регенерации: корпус +${healed}.`);
    }
  }

  if (!dead) {
    push(1, 'surface', 'Всплытие завершено. Груз передан на склад «Каллисто-II».');
  }

  events.sort((a, b2) => a.t - b2.t);
  const outcomeHint = events[events.length - 1].k === 'death' ? 'death' : 'success';
  // A destroyed hull ends the run at the death event instead of letting the
  // planned dive run to completion.
  const endMs = events.find((e) => e.k === 'death')?.t ?? durationMs;

  return {
    durationMs: endMs,
    events,
    meta: {
      hullMax, oxygenMax, harpoon: harpoonStart, depthMax, shuttle: shuttleId, target, mode,
      durationFactor,
      biome: biome.id, outcomeHint,
      kit: loaded, kitUsed: used,
      artifactFx,
    },
  };
}

/** Duration of a dive; supports older saved sims whose death was not trimmed. */
function effectiveDurationMs(sim) {
  const planned = Number(sim?.durationMs) || 0;
  const death = Array.isArray(sim?.events) ? sim.events.find((e) => e.k === 'death') : null;
  return death && death.t < planned ? death.t : planned;
}

function diveEndAt(dive) {
  const sim = pj(dive.sim, null);
  return sim ? dive.started_at + effectiveDurationMs(sim) : dive.ends_at;
}

/** Revealed slice + live gauges for an active dive. */
export function progressOf(dive, nowMs = Date.now()) {
  const sim = pj(dive.sim, null);
  if (!sim) return null;
  const meta = sim.meta;
  const durationMs = effectiveDurationMs(sim);
  const elapsed = Math.min(durationMs, Math.max(0, nowMs - dive.started_at));
  const biome = biomeFor(dive.target);
  const revealed = [];
  let last = null;
  for (const ev of sim.events) {
    if (ev.t <= elapsed) { revealed.push(ev); last = ev; } else break;
  }
  const f = Math.min(1, elapsed / durationMs);
  const phase = f < 0.4 ? 'descent' : f < 0.65 ? 'bottom' : 'ascent';
  return {
    id: dive.id, mode: dive.mode, target: dive.target,
    shuttle: dive.shuttle, startedAt: dive.started_at, endsAt: dive.started_at + durationMs,
    durationMs, elapsed, pct: f, phase,
    depth: last ? last.d : 0,
    depthLabel: biome.depthLabel,
    hull: last ? last.h : meta.hullMax,
    oxygen: last ? last.o : meta.oxygenMax,
    tritium: last ? last.tr : 0,
    hullMax: meta.hullMax, oxygenMax: meta.oxygenMax,
    outcomeHint: meta.outcomeHint,
    events: revealed.slice(-40),
  };
}

/**
 * Apply the outcome of a finished dive (success / death / voluntary recall)
 * and update every derived record: bank, stats, bestiary, chronicles,
 * station wear, shuttle unlocks, Abyssal cooldown, achievements.
 */
export function finalizeDive(userId, dive, atMs, overrideOutcome = null) {
  const p = profileOf(userId);
  const stats = pj(p.stats, {});
  const lv = shuttleLevels(p)[dive.shuttle] || {};
  const sh = SHUTTLES.find((s) => s.id === dive.shuttle) || SHUTTLES[0];
  const sim = pj(dive.sim, null);
  if (!sim) return null;

  const hint = sim.meta.outcomeHint;
  const outcome = overrideOutcome || (hint === 'death' ? 'death' : 'success');
  const cut = outcome === 'recall' ? Math.max(0, atMs - dive.started_at) : sim.durationMs;
  const cutT = outcome === 'recall' ? cut : (outcome === 'death'
    ? (sim.events.find((e) => e.k === 'death')?.t ?? sim.durationMs)
    : sim.durationMs);

  let minedAtCut = 0;
  let deathEv = null;
  for (const ev of sim.events) {
    if (ev.k === 'death') { deathEv = ev; minedAtCut = ev.tr; break; }
    if (ev.t <= cutT) minedAtCut = ev.tr;
  }

  const salvageMult =
    outcome === 'success' ? 1 :
    outcome === 'recall' ? Math.min(1, 0.7 + (sh.salvage || 0) / 100) :
    Math.min(0.85, 0.25 + 0.10 * (lv.salvage || 0) + (sh.salvage || 0) / 100);
  const kept = Math.round(minedAtCut * salvageMult);

  // tally kills and chronicles found before the cut (or the death point)
  const kills = {};
  let killsTotal = 0;
  const newLoreIds = [];
  const foundArtifacts = new Set();
  for (const ev of sim.events) {
    if (ev.t > cutT) break;
    if ((ev.k === 'enemy' || ev.k === 'kill' || ev.k === 'boss') && ev.sp) {
      kills[ev.sp] = (kills[ev.sp] || 0) + 1;
      killsTotal++;
    }
    if (ev.k === 'lore' && typeof ev.li === 'number') newLoreIds.push(ev.li);
    if (ev.k === 'artifact' && Number.isInteger(ev.aid)) foundArtifacts.add(ev.aid);
  }
  const artifactsFound = [...foundArtifacts].sort((a, b) => a - b);
  // Like the SDL profile save: only a successful extraction (or an emergency
  // recall that brings the shuttle home) commits the finds. Death loses them.
  const artifactsKept = outcome === 'death' ? [] : artifactsFound;
  if (artifactsKept.length) commitArtifacts(userId, artifactsKept);

  // --- fold into profile --------------------------------------------------------
  addTritium(userId, kept);
  // unused dock stock survives the dive (same rule as the original armory)
  const kitLoaded = sim.meta.kit || { repair: 0, cell: 0, antidote: 0, oxygen: 0 };
  const kitUsed = sim.meta.kitUsed || { repair: 0, cell: 0, antidote: 0, oxygen: 0 };
  const refund = [kitLoaded.repair - kitUsed.repair, kitLoaded.cell - kitUsed.cell,
    kitLoaded.antidote - kitUsed.antidote, kitLoaded.oxygen - kitUsed.oxygen];
  if (refund.some((v) => v > 0)) {
    const cur = pj(profileOf(userId).consumables, [0, 0, 0, 0]);
    const back = cur.map((v, i) => Math.max(0, v + Math.max(0, refund[i])));
    q('UPDATE profiles SET consumables = ? WHERE user_id = ?', j(back), userId);
  }
  const success = outcome === 'success';
  stats.mined_total = (stats.mined_total || 0) + kept;
  stats.kills_total = (stats.kills_total || 0) + killsTotal;
  stats.dives_total = (stats.dives_total || 0) + 1;
  stats.last_outcome = outcome;
  stats.last_mined = kept;
  if (success) {
    stats.dives_done = (stats.dives_done || 0) + 1;
    if (dive.mode !== 'abyssal') stats.best_sector = Math.max(stats.best_sector || 0, dive.target);
  }
  if (dive.mode === 'abyssal') {
    stats.abyssal_dives = (stats.abyssal_dives || 0) + 1;
    if (success) stats.abyssal_survived = true;
  }
  const known = new Set(stats.lore || []);
  for (const li of newLoreIds) known.add(li);
  stats.lore = [...known].sort((a, b) => a - b);

  for (const [sp, n] of Object.entries(kills)) {
    q(`INSERT INTO user_kills (user_id, species, kills) VALUES (?, ?, ?)
       ON CONFLICT (user_id, species) DO UPDATE SET kills = kills + excluded.kills`, userId, sp, n);
  }

  // the abyssal cooldown starts when the run leaves the plain
  const abyssalReadyAt = dive.mode === 'abyssal'
    ? Math.max(atMs, Date.now()) + config.abyssalCooldownSec * 1000 / config.timeScale
    : null;

  wearStation(userId, dive.mode === 'abyssal' ? 9 : dive.target, outcome === 'death');

  q(`UPDATE dives SET status = 'done', result = ? WHERE id = ?`, j({
    outcome, mined: minedAtCut, kept, salvageMult, kills, killsTotal,
    lore: newLoreIds, artifactsFound, artifactsKept,
    at: Math.round(atMs), target: dive.target, mode: dive.mode,
  }), dive.id);
  q(`UPDATE profiles SET stats = ?, abyssal_ready_at = ? WHERE user_id = ?`,
    j(stats), abyssalReadyAt ?? p.abyssal_ready_at, userId);
  q(`UPDATE users SET
       tritium_total = tritium_total + ?,
       kills_total = kills_total + ?,
       dives_total = dives_total + 1,
       dives_done = dives_done + ?,
       best_sector = MAX(best_sector, ?)
     WHERE id = ?`,
    kept, killsTotal, success ? 1 : 0,
    success && dive.mode !== 'abyssal' ? dive.target : 0, userId);

  const unlocks = evaluateUnlocks(userId);
  const ach = checkAchievements(userId);

  return {
    diveId: dive.id, outcome, mined: minedAtCut, kept, salvageMult, kills, killsTotal,
    lore: newLoreIds, artifactsFound, artifactsKept,
    unlocked: unlocks.newly, achievements: ach.newly,
  };
}

/** Active dive of a user (if any); finalizes lazily once the clock passed the end. */
export function activeDive(userId, nowMs = Date.now()) {
  const dive = one(`SELECT * FROM dives WHERE user_id = ? AND status = 'active' ORDER BY id DESC LIMIT 1`, userId);
  if (!dive) return null;
  const endsAt = diveEndAt(dive);
  if (nowMs >= endsAt) {
    return { done: true, result: finalizeDive(userId, dive, endsAt) };
  }
  return { done: false, progress: progressOf(dive, nowMs) };
}

/** Voluntary emergency surfacing (keeps a share of the cargo, like the original). */
export function recallDive(userId, nowMs = Date.now()) {
  const dive = one(`SELECT * FROM dives WHERE user_id = ? AND status = 'active' ORDER BY id DESC LIMIT 1`, userId);
  if (!dive) return { error: 'Нет активного заплыва.' };
  const endsAt = diveEndAt(dive);
  if (nowMs >= endsAt) {
    finalizeDive(userId, dive, endsAt);
    return { error: 'Заплыв уже завершён.' };
  }
  const elapsed = nowMs - dive.started_at;
  if (elapsed < 60000 / config.timeScale) {
    return { error: 'Слишком рано: челнок ещё выходит из дока (минута на манёвр).' };
  }
  const result = finalizeDive(userId, dive, nowMs, 'recall');
  return { done: true, result };
}

export { maxTargetSector };
