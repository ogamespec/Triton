// Web version configuration. Everything is driven by environment variables so
// that the Docker deployment stays declarative (see web/docker-compose.yml).
'use strict';

import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));

export const config = {
  port: Number(process.env.PORT || 8080),
  host: process.env.HOST || '0.0.0.0',

  // SQLite database file; mounted as a Docker volume to survive rebuilds.
  dataDir: process.env.DATA_DIR || path.join(here, '..', 'data'),
  dbFile: path.join(process.env.DATA_DIR || path.join(here, '..', 'data'), 'triton.sqlite'),

  // Static frontend root.
  staticDir: process.env.STATIC_DIR || path.join(here, '..', 'frontend'),

  // Transport convoy window ("по местному времени сервера", TZ env controls it).
  convoyHour: Number(process.env.CONVOY_HOUR ?? 20),
  convoyMinute: Number(process.env.CONVOY_MINUTE ?? 0),
  convoyMinutes: Number(process.env.CONVOY_MINUTES ?? 30),

  // Tritium storm: a global production boost window, epoch-aligned.
  stormPeriodHours: Number(process.env.STORM_PERIOD_HOURS ?? 3),
  stormWindowMinutes: Number(process.env.STORM_WINDOW_MINUTES ?? 20),

  // The Abyssal contract reopens this many seconds after the previous dive
  // into the dead plain has ended (mirrors ABYSSAL_COOLDOWN_SECONDS in src).
  abyssalCooldownSec: Number(process.env.ABYSSAL_COOLDOWN_SECONDS ?? 3600),

  // Global time scale for dive durations (2 = twice as fast). Useful for
  // demos and load tests; production deployments should keep it at 1.
  timeScale: Number(process.env.TIME_SCALE ?? 1),

  // Session handling.
  sessionTtlSec: Number(process.env.SESSION_TTL_SECONDS ?? 60 * 60 * 24 * 30),
  onlineWindowSec: Number(process.env.ONLINE_WINDOW_SECONDS ?? 120),

  // Chat.
  // Messages older than this are purged lazily on the next bar read/write.
  chatRetentionDays: Number(process.env.CHAT_RETENTION_DAYS ?? 7),
  chatSendCooldownMs: Number(process.env.CHAT_SEND_COOLDOWN_MS ?? 1500),
  chatMaxChars: Number(process.env.CHAT_MAX_CHARS ?? 400),
};

export const isProduction = process.env.NODE_ENV === 'production';
