// Triton web — entry point. A single dependency-free Node process serves the
// static frontend, the REST API and the SSE chat stream.
'use strict';

import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { config } from './config.js';
import { handleApi } from './api.js';

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
  '.ico': 'image/x-icon',
  '.ttf': 'font/ttf',
  '.woff2': 'font/woff2',
  '.txt': 'text/plain; charset=utf-8',
  '.md': 'text/plain; charset=utf-8',
};

const staticDir = path.resolve(config.staticDir);

function serveStatic(req, res, pathname) {
  let rel = decodeURIComponent(pathname);
  if (rel === '/' || rel === '') rel = '/index.html';
  const file = path.normalize(path.join(staticDir, rel));
  if (!file.startsWith(staticDir)) {
    res.writeHead(403); res.end('forbidden'); return;
  }
  fs.stat(file, (err, st) => {
    if (err || !st.isFile()) {
      // SPA: unknown non-asset paths fall back to the app shell
      if (!path.extname(rel)) {
        fs.readFile(path.join(staticDir, 'index.html'), (e, buf) => {
          if (e) { res.writeHead(404); res.end('not found'); return; }
          res.writeHead(200, { 'Content-Type': MIME['.html'], 'Cache-Control': 'no-cache' });
          res.end(buf);
        });
        return;
      }
      res.writeHead(404); res.end('not found'); return;
    }
    const ext = path.extname(file).toLowerCase();
    const longCache = ext === '.ttf' || ext === '.woff2' || ext === '.png' || ext === '.svg';
    res.writeHead(200, {
      'Content-Type': MIME[ext] || 'application/octet-stream',
      'Cache-Control': longCache ? 'public, max-age=86400' : 'no-cache',
    });
    fs.createReadStream(file).pipe(res);
  });
}

function readBody(req, limit = 64 * 1024) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    let size = 0;
    req.on('data', (c) => {
      size += c.length;
      if (size > limit) { reject(new Error('payload too large')); req.destroy(); return; }
      chunks.push(c);
    });
    req.on('end', () => resolve(Buffer.concat(chunks).toString('utf8')));
    req.on('error', reject);
  });
}

const server = http.createServer(async (req, res) => {
  const url = new URL(req.url, `http://${req.headers.host || 'localhost'}`);
  try {
    if (url.pathname.startsWith('/api/')) {
      let body = {};
      if (req.method === 'POST' || req.method === 'PUT') {
        const raw = await readBody(req);
        if (raw) {
          try { body = JSON.parse(raw); } catch { res.writeHead(400); res.end('{"error":"bad json"}'); return; }
        }
      }
      handleApi(req, res, url, body);
      return;
    }
    if (req.method !== 'GET' && req.method !== 'HEAD') {
      res.writeHead(405); res.end(); return;
    }
    serveStatic(req, res, url.pathname);
  } catch (err) {
    console.error('[http] request failed:', err);
    if (!res.headersSent) { res.writeHead(500); res.end('internal error'); }
  }
});

server.listen(config.port, config.host, () => {
  console.log(`Тритон // web-версия «Каллисто-II» на http://${config.host}:${config.port} (TZ=${process.env.TZ || 'host default'})`);
});
