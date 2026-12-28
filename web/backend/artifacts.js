// Ancient artifacts (ported from the SDL version, issue #10; levels and fusion
// from issue #11).
//
// A profile owns a collection of the 32 artifacts and may equip up to three
// of them on every shuttle.  The effects are additive and are folded into the
// idle dive at launch.  `artifact_slots` uses the same encoding as the SDL
// save: 0 means empty, otherwise `artifact id + 1`.  `artifact_levels` is an
// array of 32 levels (0 = not owned, 1..ARTIFACT_MAX_LEVEL = owned); the level
// linearly scales the base bonuses of the artifact.
'use strict';

import { q, j, pj } from './db.js';
import { ARTIFACTS, SHUTTLES } from './data.js';
import { profileOf } from './economy.js';

export const ARTIFACT_COUNT = ARTIFACTS.length;
export const ARTIFACT_SLOTS = 3;
export const SHUTTLE_COUNT = SHUTTLES.length;
export const ARTIFACT_MAX_LEVEL = 99;

const EFFECT_KEYS = [
  'hullMax', 'oxygenMax', 'harpoon', 'armor', 'scannerLevels', 'nodeFlat',
  'repairBonus', 'durationPct', 'hazardResist', 'critEvery', 'healOnKill',
  'startShield', 'startShieldEvents', 'regenEvery', 'damageTakenPct',
  'oxygenLeakResist', 'tritiumPct', 'critChance', 'itemDropChance',
  'acidResist', 'oxygenRefillBonus',
];

/** An all-zero effect bundle; every key is always present. */
export function emptyArtifactEffect() {
  const out = {};
  for (const key of EFFECT_KEYS) out[key] = 0;
  return out;
}

export function emptyArtifactSlots() {
  return Array.from({ length: SHUTTLE_COUNT }, () => Array(ARTIFACT_SLOTS).fill(0));
}

/**
 * Base artifact effect scaled by the artifact level (1 = base, 2 = double...).
 * Every number is multiplied by the level.  The two «every N-th event» perks
 * get *more frequent* instead of slower with the level, so their interval is
 * divided by the level (never below 1).
 */
export function scaleArtifactEffect(effect, level) {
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

const cleanOwned = (raw) => {
  if (!Array.isArray(raw)) return [];
  const ids = new Set();
  for (const value of raw) {
    const id = Number(value);
    if (Number.isInteger(id) && id >= 0 && id < ARTIFACT_COUNT) ids.add(id);
  }
  return [...ids].sort((a, b) => a - b);
};

/** Clean the per-artifact levels and keep them in sync with the owned ids. */
const cleanLevels = (raw, owned) => {
  const out = Array.from({ length: ARTIFACT_COUNT }, () => 0);
  const levels = raw && typeof raw === 'object' && !Array.isArray(raw) ? raw : null;
  for (const id of owned) {
    let value = Number.NaN;
    if (Array.isArray(raw)) value = Number(raw[id]);
    else if (levels) value = Number(levels[id] ?? levels[String(id)]);
    const level = Number.isFinite(value) && value >= 1 ? Math.floor(value) : 1;
    out[id] = Math.min(ARTIFACT_MAX_LEVEL, level);
  }
  return out;
};

const cleanSlots = (raw, owned) => {
  const out = emptyArtifactSlots();
  const ownedSet = new Set(owned);
  if (Array.isArray(raw)) {
    for (let sh = 0; sh < SHUTTLE_COUNT; sh++) {
      const row = raw[sh];
      if (!Array.isArray(row)) continue;
      for (let slot = 0; slot < ARTIFACT_SLOTS; slot++) {
        const stored = Number(row[slot]);
        out[sh][slot] = Number.isInteger(stored) ? stored : 0;
      }
    }
  } else if (raw && typeof raw === 'object') {
    // Tolerate an object-shaped loadout as well; writes always use the array.
    for (let sh = 0; sh < SHUTTLE_COUNT; sh++) {
      const row = raw[sh] ?? raw[String(sh)];
      if (!Array.isArray(row)) continue;
      for (let slot = 0; slot < ARTIFACT_SLOTS; slot++) {
        const stored = Number(row[slot]);
        out[sh][slot] = Number.isInteger(stored) ? stored : 0;
      }
    }
  }

  // Drop unknown/foreign artifacts, broken ids and duplicates, like the SDL
  // sanitizeArtifactLoadout guard. A shuttle cannot wear the same artifact twice.
  for (let sh = 0; sh < SHUTTLE_COUNT; sh++) {
    const used = new Set();
    for (let slot = 0; slot < ARTIFACT_SLOTS; slot++) {
      const stored = out[sh][slot];
      const id = stored - 1;
      if (stored <= 0 || id < 0 || id >= ARTIFACT_COUNT || !ownedSet.has(id) || used.has(id)) {
        out[sh][slot] = 0;
      } else {
        used.add(id);
      }
    }
  }
  return out;
};

/** Read the profile's collection, levels and cleaned per-shuttle loadout. */
export function artifactLoadout(profile) {
  const owned = cleanOwned(pj(profile.artifacts, []));
  const slots = cleanSlots(pj(profile.artifact_slots, []), owned);
  const levels = cleanLevels(pj(profile.artifact_levels, []), owned);
  return { owned, slots, levels };
}

/** Sum all equipped artifact effects (scaled by level) for one shuttle. */
export function artifactEffectsForShuttle(profile, shuttleId) {
  const total = emptyArtifactEffect();
  const { owned, slots, levels } = artifactLoadout(profile);
  if (!Number.isInteger(shuttleId) || shuttleId < 0 || shuttleId >= SHUTTLE_COUNT) return total;
  const ownedSet = new Set(owned);
  for (const stored of slots[shuttleId]) {
    if (stored <= 0) continue;
    const def = ARTIFACTS[stored - 1];
    if (!def || !ownedSet.has(stored - 1)) continue;
    const scaled = scaleArtifactEffect(def.effect || {}, levels[stored - 1] || 1);
    for (const [key, value] of Object.entries(scaled)) {
      if (!(key in total) || typeof value !== 'number') continue;
      if (key === 'startShieldEvents') {
        // The longest-lived shield covers the whole stacked shield pool.
        total[key] = Math.max(total[key], value);
      } else if (key === 'critEvery' || key === 'regenEvery') {
        // Several "every N-th" perks never stack into a slower cadence.
        total[key] = total[key] > 0 ? Math.min(total[key], value) : value;
      } else {
        total[key] += value;
      }
    }
  }
  return total;
}

/**
 * Pick one random artifact id from the full pool (uniform over all 32) and
 * report whether it is a new find.  An artifact that is already owned or is
 * pending earlier in the same dive is a lost roll — there is no reroll for
 * another artifact.  `pending` is not modified: the caller decides whether to
 * keep the find (it only survives a successful surfacing).
 */
export function rollArtifactDrop(ownedSet, pendingSet, rng) {
  const id = Math.min(ARTIFACT_COUNT - 1, Math.max(0, Math.floor(rng() * ARTIFACT_COUNT)));
  const granted = !ownedSet.has(id) && !pendingSet.has(id);
  return { id, granted };
}

/** True when every artifact is owned or already pending in this dive. */
export function artifactCollectionFull(ownedSet, pendingSet) {
  for (let id = 0; id < ARTIFACT_COUNT; id++) {
    if (!ownedSet.has(id) && !pendingSet.has(id)) return false;
  }
  return true;
}

/** Move successfully extracted artifacts into the persistent collection. */
export function commitArtifacts(userId, ids) {
  if (!ids.length) return [];
  const p = profileOf(userId);
  const loadout = artifactLoadout(p);
  const owned = new Set(loadout.owned);
  const levels = loadout.levels;
  for (const id of ids) {
    if (!Number.isInteger(id) || id < 0 || id >= ARTIFACT_COUNT) continue;
    if (!owned.has(id)) {
      owned.add(id);
      levels[id] = 1;
    }
  }
  const sorted = [...owned].sort((a, b) => a - b);
  q('UPDATE profiles SET artifacts = ?, artifact_levels = ? WHERE user_id = ?', j(sorted), j(levels), userId);
  return sorted;
}

/** Persist a sanitized collection + levels + loadout (equip endpoints). */
export function saveArtifactLoadout(userId, loadout) {
  q('UPDATE profiles SET artifacts = ?, artifact_levels = ?, artifact_slots = ? WHERE user_id = ?',
    j(loadout.owned), j(loadout.levels), j(loadout.slots), userId);
}

/**
 * Fusion is available only for a complete collection (all 32 artifacts) and
 * while the lowest tier is below the level cap.
 */
export function canFuseArtifacts(profile) {
  const { owned, levels } = artifactLoadout(profile);
  if (owned.length !== ARTIFACT_COUNT) return false;
  let lowest = ARTIFACT_MAX_LEVEL + 1;
  for (const id of owned) lowest = Math.min(lowest, levels[id] || 1);
  return lowest >= 1 && lowest < ARTIFACT_MAX_LEVEL;
}

/**
 * Fuse every owned artifact of the lowest level into one random artifact of
 * the next level.  Artifacts that already sit on higher levels are preserved
 * (the new one is «another» artifact, never an overwrite of an existing
 * higher-level item); all other artifacts of the fused tier are destroyed and
 * leave the shuttle loadouts.  Does not touch the database: the caller
 * persists `owned` / `levels` / `slots` from the returned result.
 */
export function fuseArtifacts(profile, rng = Math.random) {
  const { owned, levels } = artifactLoadout(profile);
  if (owned.length !== ARTIFACT_COUNT) {
    return {
      ok: false,
      error: `Для слияния нужна полная коллекция артефактов: ${owned.length} / ${ARTIFACT_COUNT}.`,
    };
  }
  let lowest = ARTIFACT_MAX_LEVEL + 1;
  for (const id of owned) lowest = Math.min(lowest, levels[id] || 1);
  if (lowest >= ARTIFACT_MAX_LEVEL) {
    return { ok: false, error: 'Достигнут максимальный уровень артефактов.' };
  }
  const candidates = owned.filter((id) => (levels[id] || 1) === lowest);
  const pick = candidates[Math.min(candidates.length - 1, Math.floor(rng() * candidates.length))];
  const nextLevels = levels.slice();
  let destroyed = 0;
  let preserved = 0;
  for (const id of owned) {
    if (id === pick) continue;
    if ((levels[id] || 1) === lowest) {
      nextLevels[id] = 0;
      destroyed++;
    } else {
      preserved++;
    }
  }
  nextLevels[pick] = lowest + 1;
  const newOwned = owned.filter((id) => nextLevels[id] > 0);
  const slots = cleanSlots(pj(profile.artifact_slots, []), newOwned);
  return {
    ok: true,
    artifactId: pick,
    fromLevel: lowest,
    level: lowest + 1,
    destroyed,
    preserved,
    owned: newOwned,
    levels: nextLevels,
    slots,
    effect: scaleArtifactEffect(ARTIFACTS[pick].effect, nextLevels[pick]),
  };
}
