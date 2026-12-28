// Storage layer: a single SQLite database (node:sqlite, zero dependencies).
// All gameplay state is computed lazily from timestamps, so the server needs
// no background timers and stays cheap under the 200-player load target.
'use strict';

import fs from 'node:fs';
import path from 'node:path';
import { DatabaseSync } from 'node:sqlite';
import { config } from './config.js';

fs.mkdirSync(config.dataDir, { recursive: true });

export const db = new DatabaseSync(config.dbFile);

db.exec('PRAGMA journal_mode = WAL');
db.exec('PRAGMA busy_timeout = 5000');
db.exec('PRAGMA synchronous = NORMAL');

db.exec(`
CREATE TABLE IF NOT EXISTS users (
  id            INTEGER PRIMARY KEY AUTOINCREMENT,
  login         TEXT NOT NULL UNIQUE,
  pass_hash     TEXT NOT NULL,
  created_at    INTEGER NOT NULL,
  -- Rating columns kept denormalized for cheap ORDER BY leaderboards.
  tritium_total INTEGER NOT NULL DEFAULT 0,  -- lifetime collected (dives + production)
  kills_total   INTEGER NOT NULL DEFAULT 0,  -- fauna destroyed
  dives_done    INTEGER NOT NULL DEFAULT 0,  -- completed (survived) dives
  dives_total   INTEGER NOT NULL DEFAULT 0,
  best_sector   INTEGER NOT NULL DEFAULT 0,
  ach_score     INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE IF NOT EXISTS sessions (
  token_hash TEXT PRIMARY KEY,
  user_id    INTEGER NOT NULL REFERENCES users(id),
  created_at INTEGER NOT NULL,
  last_seen  INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_sessions_user ON sessions(user_id);
CREATE INDEX IF NOT EXISTS idx_sessions_seen ON sessions(last_seen);

CREATE TABLE IF NOT EXISTS profiles (
  user_id            INTEGER PRIMARY KEY REFERENCES users(id),
  tritium            INTEGER NOT NULL DEFAULT 30,   -- bank (capped by warehouse)
  station_integrity  INTEGER NOT NULL DEFAULT 35,
  buildings          TEXT NOT NULL DEFAULT '{}',    -- {"extractor": lvl, ...}
  shuttle_levels     TEXT NOT NULL DEFAULT '{}',    -- {"0": {"hull":0, ...}, ...}
  unlocked           TEXT NOT NULL DEFAULT '[0]',   -- unlocked shuttle ids
  consumables        TEXT NOT NULL DEFAULT '[0,0,0,0]', -- dock stock: repair, cell, antidote, oxygen
  stats              TEXT NOT NULL DEFAULT '{}',    -- mined_total, kills{sp}, lore[ids], ...
  achievements       TEXT NOT NULL DEFAULT '{}',    -- {"id": unlocked_at}
  artifacts          TEXT NOT NULL DEFAULT '[]',    -- owned ancient artifact ids
  artifact_levels    TEXT NOT NULL DEFAULT '[]',    -- 32 levels indexed by artifact id; 0 = not owned
  artifact_slots     TEXT NOT NULL DEFAULT '[]',    -- 5 shuttles × 3 slots; 0 = empty, id+1 = equipped
  abyssal_ready_at   INTEGER NOT NULL DEFAULT 0,    -- abyssal cooldown marker
  last_tick          INTEGER NOT NULL               -- last economy tick (ms epoch)
);

CREATE TABLE IF NOT EXISTS dives (
  id          INTEGER PRIMARY KEY AUTOINCREMENT,
  user_id     INTEGER NOT NULL REFERENCES users(id),
  mode        TEXT NOT NULL DEFAULT 'dive',   -- 'dive' | 'abyssal'
  shuttle     INTEGER NOT NULL,
  target      INTEGER NOT NULL,               -- target sector (1..9), 10 for abyssal
  started_at  INTEGER NOT NULL,
  ends_at     INTEGER NOT NULL,
  status      TEXT NOT NULL DEFAULT 'active', -- 'active' | 'done'
  sim         TEXT NOT NULL,                  -- full deterministic event log (JSON)
  result      TEXT                            -- outcome (JSON), set on finalize
);
CREATE INDEX IF NOT EXISTS idx_dives_user ON dives(user_id, status);

CREATE TABLE IF NOT EXISTS user_kills (
  user_id   INTEGER NOT NULL REFERENCES users(id),
  species   TEXT NOT NULL,
  kills     INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY (user_id, species)
);

CREATE TABLE IF NOT EXISTS chat (
  id      INTEGER PRIMARY KEY AUTOINCREMENT,
  ts      INTEGER NOT NULL,
  user_id INTEGER,
  name    TEXT NOT NULL,
  text    TEXT NOT NULL,
  system  INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX IF NOT EXISTS idx_chat_ts ON chat(ts);
`);

export const now = () => Date.now();

export function q(sql, ...params) {
  return db.prepare(sql).run(...params);
}

export function one(sql, ...params) {
  return db.prepare(sql).get(...params);
}

export function all(sql, ...params) {
  return db.prepare(sql).all(...params);
}

export function insert(sql, ...params) {
  const info = db.prepare(sql).run(...params);
  return Number(info.lastInsertRowid);
}

/** Compact JSON helpers (profiles store nested state as TEXT columns). */
export const j = (v) => JSON.stringify(v);
export const pj = (s, fallback) => {
  try {
    return s == null ? fallback : JSON.parse(s);
  } catch {
    return fallback;
  }
};

// In-place migration for databases created before the artifacts were added
// (the live volume is intentionally preserved between releases).
const profileColumns = new Set(db.prepare('PRAGMA table_info(profiles)').all().map((c) => c.name));
if (!profileColumns.has('artifacts')) {
  db.exec("ALTER TABLE profiles ADD COLUMN artifacts TEXT NOT NULL DEFAULT '[]'");
}
if (!profileColumns.has('artifact_slots')) {
  db.exec("ALTER TABLE profiles ADD COLUMN artifact_slots TEXT NOT NULL DEFAULT '[]'");
}
if (!profileColumns.has('artifact_levels')) {
  db.exec("ALTER TABLE profiles ADD COLUMN artifact_levels TEXT NOT NULL DEFAULT '[]'");
}
