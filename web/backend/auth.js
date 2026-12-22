// Registration and sessions: scrypt password hashing (node:crypto), opaque
// bearer tokens stored as SHA-256 digests, presence via sessions.last_seen.
'use strict';

import crypto from 'node:crypto';
import { config } from './config.js';
import { q, one, all, now } from './db.js';

const LOGIN_RE = /^[A-Za-zА-Яа-яЁё0-9_\-. ]{3,20}$/;

function hashPassword(password, salt = crypto.randomBytes(16).toString('hex')) {
  const hash = crypto.scryptSync(password, salt, 32).toString('hex');
  return `${salt}:${hash}`;
}

function verifyPassword(password, stored) {
  const [salt, hash] = String(stored).split(':');
  if (!salt || !hash) return false;
  const candidate = crypto.scryptSync(password, salt, 32);
  const expected = Buffer.from(hash, 'hex');
  return candidate.length === expected.length && crypto.timingSafeEqual(candidate, expected);
}

const tokenDigest = (token) => crypto.createHash('sha256').update(token).digest('hex');

export function register(loginName, password) {
  loginName = String(loginName || '').trim();
  password = String(password || '');
  if (!LOGIN_RE.test(loginName)) {
    return { error: 'Позывной: 3–20 символов (буквы, цифры, пробел, _ . -).' };
  }
  if (password.length < 4) return { error: 'Код доступа не короче 4 символов.' };
  if (one('SELECT id FROM users WHERE login = ?', loginName)) {
    return { error: 'Такой позывной уже записан в журнале станции.' };
  }
  const ts = now();
  const info = q('INSERT INTO users (login, pass_hash, created_at) VALUES (?, ?, ?)',
    loginName, hashPassword(password), ts);
  const userId = Number(info.lastInsertRowid);
  return { userId, login: loginName, token: issueToken(userId) };
}

export function login(loginName, password) {
  const u = one('SELECT * FROM users WHERE login = ?', String(loginName || '').trim());
  if (!u || !verifyPassword(String(password || ''), u.pass_hash)) {
    return { error: 'Журнал станции такого позывного не знает.' };
  }
  return { userId: u.id, login: u.login, token: issueToken(u.id) };
}

export function issueToken(userId) {
  const token = crypto.randomBytes(24).toString('hex');
  const ts = now();
  q('INSERT INTO sessions (token_hash, user_id, created_at, last_seen) VALUES (?, ?, ?, ?)',
    tokenDigest(token), userId, ts, ts);
  return token;
}

export function userByToken(token) {
  if (!token) return null;
  const s = one('SELECT * FROM sessions WHERE token_hash = ?', tokenDigest(token));
  if (!s) return null;
  const ts = now();
  if (ts - s.last_seen > config.sessionTtlSec * 1000) {
    q('DELETE FROM sessions WHERE token_hash = ?', s.token_hash);
    return null;
  }
  // presence: throttle writes to one per 30 s per session (200 pollers stay cheap)
  if (ts - s.last_seen > 30000) {
    q('UPDATE sessions SET last_seen = ? WHERE token_hash = ?', ts, s.token_hash);
  }
  return one('SELECT id, login, created_at FROM users WHERE id = ?', s.user_id);
}

export function logout(token) {
  if (token) q('DELETE FROM sessions WHERE token_hash = ?', tokenDigest(token));
}

export function onlineCount(windowSec = config.onlineWindowSec) {
  const r = one('SELECT COUNT(DISTINCT user_id) AS n FROM sessions WHERE last_seen > ?',
    now() - windowSec * 1000);
  return r.n;
}

export function onlineList(limit = 12) {
  return all(`
    SELECT u.id, u.login, u.best_sector, u.dives_done
    FROM sessions s JOIN users u ON u.id = s.user_id
    WHERE s.last_seen > ?
    GROUP BY u.id ORDER BY MAX(s.last_seen) DESC LIMIT ?`,
    now() - config.onlineWindowSec * 1000, limit);
}
