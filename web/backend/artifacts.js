// Ancient artifacts (ported from the SDL version, issue #10).
//
// A profile owns a collection of the 32 artifacts and may equip up to three
// of them on every shuttle.  The effects are additive and are folded into the
// idle dive at launch.  `artifact_slots` uses the same encoding as the SDL
// save: 0 means empty, otherwise `artifact id + 1`.
'use strict';

import { q, j, pj } from './db.js';
import { ARTIFACTS, SHUTTLES } from './data.js';
import { profileOf } from './economy.js';

export const ARTIFACT_COUNT = ARTIFACTS.length;
export const ARTIFACT_SLOTS = 3;
export const SHUTTLE_COUNT = SHUTTLES.length;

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

const cleanOwned = (raw) => {
  if (!Array.isArray(raw)) return [];
  const ids = new Set();
  for (const value of raw) {
    const id = Number(value);
    if (Number.isInteger(id) && id >= 0 && id < ARTIFACT_COUNT) ids.add(id);
  }
  return [...ids].sort((a, b) => a - b);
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

/** Read the profile's collection and clean the per-shuttle loadout. */
export function artifactLoadout(profile) {
  const owned = cleanOwned(pj(profile.artifacts, []));
  const slots = cleanSlots(pj(profile.artifact_slots, []), owned);
  return { owned, slots };
}

/** Sum all equipped artifact effects for one shuttle. */
export function artifactEffectsForShuttle(profile, shuttleId) {
  const total = emptyArtifactEffect();
  const { owned, slots } = artifactLoadout(profile);
  if (!Number.isInteger(shuttleId) || shuttleId < 0 || shuttleId >= SHUTTLE_COUNT) return total;
  const ownedSet = new Set(owned);
  for (const stored of slots[shuttleId]) {
    if (stored <= 0) continue;
    const def = ARTIFACTS[stored - 1];
    if (!def || !ownedSet.has(stored - 1)) continue;
    for (const [key, value] of Object.entries(def.effect || {})) {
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
 * Pick a random artifact not owned and not already waiting for extraction.
 * Returns its id, or -1 when the collection is complete for this run.
 */
export function grantRandomUnownedArtifact(ownedSet, pendingSet, rng) {
  const pool = [];
  for (let id = 0; id < ARTIFACT_COUNT; id++) {
    if (!ownedSet.has(id) && !pendingSet.has(id)) pool.push(id);
  }
  if (!pool.length) return -1;
  const id = pool[Math.floor(rng() * pool.length)];
  pendingSet.add(id);
  return id;
}

/** Move successfully extracted artifacts into the persistent collection. */
export function commitArtifacts(userId, ids) {
  if (!ids.length) return [];
  const p = profileOf(userId);
  const owned = new Set(cleanOwned(pj(p.artifacts, [])));
  for (const id of ids) {
    if (Number.isInteger(id) && id >= 0 && id < ARTIFACT_COUNT) owned.add(id);
  }
  const sorted = [...owned].sort((a, b) => a - b);
  q('UPDATE profiles SET artifacts = ? WHERE user_id = ?', j(sorted), userId);
  return sorted;
}

/** Persist a sanitized collection + loadout (used by the equip endpoints). */
export function saveArtifactLoadout(userId, loadout) {
  q('UPDATE profiles SET artifacts = ?, artifact_slots = ? WHERE user_id = ?',
    j(loadout.owned), j(loadout.slots), userId);
}
