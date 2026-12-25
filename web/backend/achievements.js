// Achievements: rechecked after every meaningful state change. Score feeds the
// corresponding leaderboard and unlocks nothing by itself — it's bragging
// rights in the bar and a leaderboard column.
'use strict';

import { q, one, j, pj } from './db.js';
import { ACHIEVEMENTS, LORE, SHUTTLES } from './data.js';
import { profileOf } from './economy.js';
import { artifactLoadout, ARTIFACT_COUNT, ARTIFACT_SLOTS } from './artifacts.js';

const conditions = {
  first_dive:   (s) => (s.dives_done || 0) >= 1,
  tritium_1k:   (s) => (s.mined_total || 0) >= 1000,
  tritium_25k:  (s) => (s.mined_total || 0) >= 25000,
  kills_100:    (s) => (s.kills_total || 0) >= 100,
  kills_1000:   (s) => (s.kills_total || 0) >= 1000,
  kill_scorpion:(s, k) => (k.scorpion || 0) >= 1,
  kill_keeper:  (s, k) => (k.keeper || 0) >= 1,
  kill_crypto:  (s, k) => (k.crypto || 0) >= 1,
  kill_maw:     (s, k) => (k.maw || 0) >= 1,
  kill_worm:    (s, k) => (k.abyssmaw || 0) >= 1,
  sector9:      (s) => (s.best_sector || 0) >= 9,
  abyssal_back: (s) => !!s.abyssal_survived,
  station_full: () => (profileOf(runUserId).station_integrity ?? 0) >= 100,
  voice:        (s) => !!s.spoke_in_bar,
  lore_8:       (s) => (s.lore || []).length >= 8,
  lore_all:     (s) => (s.lore || []).length >= LORE.length,
  all_shuttles: (s, k, unlocked) => unlocked.length >= SHUTTLES.length,
  artifact_first: (s, k, u, a) => a.owned >= 1,
  artifacts_8:    (s, k, u, a) => a.owned >= 8,
  artifacts_16:   (s, k, u, a) => a.owned >= 16,
  artifacts_all:  (s, k, u, a) => a.owned >= ARTIFACT_COUNT,
  artifact_triad: (s, k, u, a) => a.maxEquipped >= ARTIFACT_SLOTS,
};

// module-local so station_full can read it without extra plumbing
let runUserId = null;

/**
 * Re-evaluate all achievements for a user. Returns { score, newly } with the
 * list of freshly unlocked achievement ids (for toasts / reports).
 */
export function checkAchievements(userId) {
  runUserId = userId;
  const p = profileOf(userId);
  const stats = pj(p.stats, {});
  const killsRows = one(
    `SELECT COALESCE(SUM(CASE WHEN species = 'scorpion' THEN kills END), 0) AS scorpion,
            COALESCE(SUM(CASE WHEN species = 'keeper' THEN kills END), 0) AS keeper,
            COALESCE(SUM(CASE WHEN species = 'crypto' THEN kills END), 0) AS crypto,
            COALESCE(SUM(CASE WHEN species = 'maw' THEN kills END), 0) AS maw,
            COALESCE(SUM(CASE WHEN species = 'abyssmaw' THEN kills END), 0) AS abyssmaw
     FROM user_kills WHERE user_id = ?`, userId);
  const unlockedShuttles = pj(p.unlocked, [0]);
  const loadout = artifactLoadout(p);
  const artifactStats = {
    owned: loadout.owned.length,
    maxEquipped: Math.max(0, ...loadout.slots.map((row) => row.filter((v) => v > 0).length)),
  };

  const have = pj(p.achievements, {});
  const newly = [];
  for (const a of ACHIEVEMENTS) {
    if (have[a.id]) continue;
    const fn = conditions[a.id];
    if (!fn) continue;
    let ok = false;
    try { ok = !!fn(stats, killsRows, unlockedShuttles, artifactStats); } catch { ok = false; }
    if (ok) { have[a.id] = Date.now(); newly.push(a.id); }
  }
  const score = ACHIEVEMENTS.reduce((sum, a) => sum + (have[a.id] ? a.score : 0), 0);
  if (newly.length) q('UPDATE profiles SET achievements = ? WHERE user_id = ?', j(have), userId);
  q('UPDATE users SET ach_score = ? WHERE id = ?', score, userId);
  return { score, newly };
}

/** Mark the "voice" achievement after a first chat message. */
export function markBarVoice(userId) {
  const p = profileOf(userId);
  const stats = pj(p.stats, {});
  if (!stats.spoke_in_bar) {
    stats.spoke_in_bar = true;
    q('UPDATE profiles SET stats = ? WHERE user_id = ?', j(stats), userId);
    return checkAchievements(userId);
  }
  return null;
}
