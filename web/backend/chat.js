// The bar on Callisto-II: a small chat with an SSE stream. One shared
// heartbeat keeps connections alive; messages are persisted (last N kept).
'use strict';

import { config } from './config.js';
import { q, one, all, now } from './db.js';
import { markBarVoice } from './achievements.js';

const clients = new Set();        // { res, userId, login }
const lastPostByUser = new Map(); // userId -> ts (send rate limiting)

let heartbeat = null;

function ensureHeartbeat() {
  if (heartbeat) return;
  heartbeat = setInterval(() => {
    for (const c of clients) c.res.write(': ping\n\n');
  }, 25000);
  heartbeat.unref?.();
}

export function addClient(res, userId, login) {
  res.writeHead(200, {
    'Content-Type': 'text/event-stream',
    'Cache-Control': 'no-cache, no-transform',
    Connection: 'keep-alive',
    'X-Accel-Buffering': 'no',
  });
  res.write('retry: 3000\n\n');
  const c = { res, userId, login };
  clients.add(c);
  ensureHeartbeat();
  return c;
}

export function removeClient(c) {
  clients.delete(c);
}

export function chatHistory(sinceId = 0, limit = 60) {
  return all(
    `SELECT id, ts, user_id AS userId, name, text, system FROM chat
     WHERE id > ? ORDER BY id DESC LIMIT ?`,
    sinceId, limit,
  ).reverse();
}

export function system(text) {
  const ts = now();
  const info = q('INSERT INTO chat (ts, user_id, name, text, system) VALUES (?, NULL, ?, ?, 1)',
    ts, 'Каллисто-II', text);
  trimHistory();
  broadcast({ id: Number(info.lastInsertRowid), ts, userId: null, name: 'Каллисто-II', text, system: 1 });
}

export function postChat(user, text) {
  text = String(text || '').trim().slice(0, config.chatMaxChars);
  if (!text) return { error: 'Пустой тост — бар не одобряет.' };
  const last = lastPostByUser.get(user.id) || 0;
  const ts = now();
  if (ts - last < config.chatSendCooldownMs) {
    return { error: 'Бармен просит не сушить глотку так быстро.' };
  }
  lastPostByUser.set(user.id, ts);
  const info = q('INSERT INTO chat (ts, user_id, name, text, system) VALUES (?, ?, ?, ?, 0)',
    ts, user.id, user.login, text);
  trimHistory();
  const msg = { id: Number(info.lastInsertRowid), ts, userId: user.id, name: user.login, text, system: 0 };
  broadcast(msg);
  const ach = markBarVoice(user.id); // "voice" achievement on the first toast
  return { message: msg, achievements: ach?.newly || [] };
}

function trimHistory() {
  q(`DELETE FROM chat WHERE id <= (
       SELECT MAX(id) FROM (
         SELECT id FROM chat ORDER BY id DESC LIMIT ?
       )
     ) - 1`, config.chatHistoryLimit);
}

export function broadcast(msg) {
  const frame = `data: ${JSON.stringify({ type: 'chat', message: msg })}\n\n`;
  for (const c of clients) c.res.write(frame);
}

/** Push a server event (e.g., a finalized dive outcome) to a single user's stream. */
export function pushToUser(userId, payload) {
  const frame = `data: ${JSON.stringify(payload)}\n\n`;
  for (const c of clients) {
    if (c.userId === userId) c.res.write(frame);
  }
}

export function clientCount() {
  return clients.size;
}
