// Pixel-art renderer. Like the SDL original (which paints every sprite in
// code), the web version defines compact pixel maps and scales them with
// nearest-neighbor. Also hosts the animated title background and the live
// dive scene (water column, depth ruler, shuttle, fauna glyphs, bubbles).
'use strict';

// ---------------------------------------------------------------------------
// sprite atlas: char -> color, '.' = transparent
// ---------------------------------------------------------------------------
export const SPRITES = {
  medusa: { p: { a: '#2fb9c9', A: '#59f0f0', b: '#2f8fa9' }, m: [
    '....aaaa....',
    '..aaaaaaaa..',
    '.aaaAAAAaaa.',
    '.aaAAAAAAaa.',
    '.aaaAAAAaaa.',
    '..aaaaaaaa..',
    '...b..b..b..',
    '.b..b..b....',
    '..b..b..b...',
    '....b..b....',
  ], glow: '#59f0f0' },

  crab: { p: { a: '#2f9c8f', A: '#5adcc8', b: '#37b0a0' }, m: [
    '..a......a..',
    '...a....a...',
    '.aaaAAAAaaa.',
    'aAaAAAAAAaAa',
    '.aaaAAAAaaa.',
    '..aaaaaaaa..',
    '.b.b....b.b.',
    '.b.b....b.b.',
  ], glow: '#5adcc8' },

  minnow: { p: { a: '#3aa88a', A: '#78f0be', b: '#57c79a' }, m: [
    '....aaaa..b.',
    '..aaaaaaaab.',
    '.aaAaaaaaab.',
    '..aaaaaaaab.',
    '....aaaa..b.',
  ], glow: '#78f0be' },

  lurkfin: { p: { a: '#2f8f6f', A: '#4ac8a0', b: '#3a7f5f' }, m: [
    '..........b.',
    '..a.....bb..',
    '.aAa..aaa...',
    '.aaaaaaAaa..',
    '..a..aaaa...',
    '......aa....',
  ], glow: '#4ac8a0' },

  prowler: { p: { a: '#2f8fa9', A: '#59f0f0', b: '#2f8fa9' }, m: [
    'b...b...b...',
    '.b..b..b....',
    '..aaaaaa....',
    '.aaAAaaaab..',
    '.aaaaaaaab..',
    '..aaaaaa....',
    '...b..b.....',
  ], glow: '#59f0f0' },

  ray: { p: { a: '#b09a4f', A: '#ffe082', b: '#d0b45f' }, m: [
    '............',
    '...aaaaaa...',
    '.aaAAAAAAaa.',
    'aAaaAAaAaaAa',
    '.aaAAAAAAaa.',
    '...aaaaaa...',
    '...b....b...',
  ], glow: '#ffe082' },

  borer: { p: { a: '#b06335', A: '#f08a46', b: '#8a4f2a' }, m: [
    '....a.......',
    '....aa......',
    '.a..aaa.....',
    '.aaAaaaa....',
    '.aaaaaaaa...',
    '..aaaaaa....',
    '...b..b.....',
  ], glow: '#f08a46' },

  cteno: { p: { a: '#9a4fb9', A: '#e066ff', b: '#b95fd9' }, m: [
    '..b..b..b...',
    '.aaaaaaaa...',
    'aaAAaaAAaaa.',
    '.aaaaaaaa...',
    '..b..b..b...',
  ], glow: '#e066ff' },

  shade: { p: { a: '#5f4bb9', A: '#9d78ff', b: '#7a5fd9' }, m: [
    '..b......b..',
    '.aab....baa.',
    '.aaabaaabaa.',
    'aaAAAAAAAAaa',
    '.aaabaaabaa.',
    '.aab....baa.',
    '..b......b..',
  ], glow: '#9d78ff' },

  scorpion: { p: { a: '#9a4fb9', A: '#e066ff', b: '#b95fd9' }, m: [
    '..b.b..b.b..',
    '..aba..aba..',
    '.aabbabbbaa.',
    'aAAAAAAAAAAa',
    '.aaaaaaaaaa.',
    '..a......a..',
    '..b......b..',
  ], glow: '#e066ff' },

  nautiloid: { p: { a: '#b95f7f', A: '#ff96b4', b: '#d97f9e' }, m: [
    '...aaaaaa...',
    '..aaAAAAaa..',
    '.aaAAaaAAaa.',
    '.aAAaaaaAAa.',
    '.aAaaaaaaAa.',
    '.aaAaaaaAAa.',
    '.aaAAaaAAaa.',
    '..aaAAAAaa..',
    '...aaaaaa...',
  ], glow: '#ff96b4' },

  keeper: { p: { a: '#b98a4f', A: '#ffbe5c', b: '#8a6a3a', B: '#1a1410' }, m: [
    '...aaaaaa...',
    '..aAAAAAAa..',
    '..aA000Aba..'.replaceAll('0', 'B'),
    '..aaaaaaaa..',
    '...abaaba...',
    '..aaaaaaaa..',
    '.a.abbbba.a.',
    '...aaaaaa...',
    '....b..b....',
  ], glow: '#ffbe5c' },

  crypto: { p: { a: '#5f4bb9', A: '#9d78ff', b: '#3a2f6a' }, m: [
    '....aaaa....',
    '..aaAAAAaa..',
    '.aaAbbbbAaa.',
    '.aaAbbAbAaa.',
    '.aaAbbbbAaa.',
    '.aaAAaaAAaa.',
    '..aaAAAAaa..',
    '....aaaa....',
  ], glow: '#9d78ff' },

  mimic: { p: { a: '#c93f7f', A: '#ff5caa', b: '#a03f6a' }, m: [
    '..a...a.....',
    '.aaa.aaa.a..',
    '.aaaaaaaaa..',
    'aAAaAAaAAaa.',
    '.aaaaaaaaa..',
    '..aaa.aaa...',
  ], glow: '#ff5caa' },

  weaver: { p: { a: '#b95fd9', A: '#e066ff', b: '#9a4fb9' }, m: [
    'b...aa...b..',
    '.a.aaaa.a...',
    '.aAAAAAAa...',
    '..aaaaaa....',
    '...b...b....',
    '.b..aa....b.',
  ], glow: '#e066ff' },

  maw: { p: { a: '#c94f5f', A: '#ff5c6e', b: '#8a3542', W: '#ffd9de' }, m: [
    '..aa....aa..',
    '.aAAa..aAAa.',
    '.aaaaaaaaaa.',
    'aAAaWWWWaAAa',
    '.aaAWWWWAa..',
    '.aaaaaaaaaa.',
    '..aa....aa..',
  ], glow: '#ff5c6e' },

  drone: { p: { a: '#b98a4f', A: '#ffbe5c', b: '#8a6a3a' }, m: [
    '..aaaa..',
    '.aAAAAa.',
    '.aAbbAa.',
    '.aaaaaa.',
    '..a..a..',
    '..b..b..',
  ], glow: '#ffbe5c' },

  abyssmaw: { p: { a: '#2f7f76', A: '#53d6c4', b: '#1d534d', W: '#bfffef' }, m: [
    '...aaa........aaa...',
    '..aAAa......aAAa....',
    '..aaaaa....aaaaa....',
    '.aaAAAbbbbbbbAAAaa..',
    '.aaAAAWWWWWWWAAAaa..',
    '.aaaaaaaaaaaaaaaaaa.',
    '..aaaaaaaaaaaaaaaa..',
    '...aaabbbbbbbaaa....',
    '....aaaaaaaaaaa.....',
    '......aaaaaaa.......',
  ], glow: '#53d6c4' },

  // --- shuttles ---------------------------------------------------------------
  bath: { p: { a: '#2f8fa9', A: '#59f0f0', b: '#1c5f7a' }, m: [
    '......aaaa......',
    '....aaaaaaaa....',
    '..aaAAAAAAAAaa..',
    '.aaAAAAAAAAAAaa.',
    '.aAAAAAAAAAAAAa.',
    '.aAAAAAAAAAAAAa.',
    '.aaAAAAAAAAAAaa.',
    '..aaAAAAAAAAaa..',
    '...aaAAAAAAaa...',
    '....aabbbbaa....',
    '.....aabbaa.....',
    '.......ab.......',
  ], glow: '#59f0f0' },

  dragonfly: { p: { a: '#b98a4f', A: '#ffbe5c', b: '#8a6a3a' }, m: [
    '....aaaaaaaa....',
    '..aaaAAAAAAaa...',
    '.aaAAAAAAAAAAaa.',
    'baaaaaaaaaaaaab.',
    '.aaAAAAAAAAAAaa.',
    '..aaaAAAAAAaa...',
    '....aaaaaaaa....',
    '..b...bb...b....',
    '.bb..bbbb..bb...',
  ], glow: '#ffbe5c' },

  nautilus: { p: { a: '#5f4bb9', A: '#9d78ff', b: '#3a2f6a' }, m: [
    '....aaaaaa......',
    '..aaAAAAAAaa....',
    '.aaAAaaaaAAaa...',
    '.aAAaaaaaaAAa...',
    'aAAaa....aaAAa..',
    'aAaa..aa..aaAa..',
    'aAaa.aaaa..aa...',
    '.aAaaaaaaaa.....',
    '..aaAAAAAAa.....',
    '...aaaaaaa......',
  ], glow: '#9d78ff' },

  symbiont: { p: { a: '#2fa86a', A: '#45d68d', b: '#1d6a45' }, m: [
    '.....aaaaa......',
    '...baAAAAab.....',
    '..bbaAAAAabb....',
    '.baAAAAAAAAab...',
    '.baAAAAAAAAab...',
    '..baAAAAAAab....',
    '...baAAAAab.....',
    '....bbaabb......',
    '.....b..b.......',
  ], glow: '#45d68d' },

  geyser: { p: { a: '#b06335', A: '#f08a46', b: '#8a4f2a' }, m: [
    '.....aa.....',
    '....aAAa....',
    '...aAAAAa...',
    '..aAAAAAAa..',
    '.aaAAAAAAaa.',
    'aaaAAAAAAaaa',
    'a.aaAAAAaa.a',
    '...aaaaaa...',
    '..b.b..b.b..',
  ], glow: '#f08a46' },

  // --- items -------------------------------------------------------------------
  repair: { p: { a: '#2f6a4f', A: '#45d68d' }, m: [
    '.aaaaaaaa.',
    'aaaabbaaaa',
    'aaaabbaaaa',
    'aabbbbbbaa',
    'aabbbbbbaa',
    'aaaabbaaaa',
    'aaaabbaaaa',
    '.aaaaaaaa.',
  ] },

  cell: { p: { a: '#1c5f7a', A: '#59f0f0', b: '#2f8fa9' }, m: [
    '..bbbbbb..',
    '.baaaaaab.',
    '.baAAAAab.',
    '.baAAAAab.',
    '.baAAAAab.',
    '.baAAAAab.',
    '.baaaaaab.',
    '..bbbbbb..',
  ] },

  antidote: { p: { a: '#3a2f6a', A: '#e066ff', b: '#9a4fb9' }, m: [
    '..bbbbbb..',
    '...baab...',
    '...baab...',
    '..baaaab..',
    '.baaAAaab.',
    '.baaaaaab.',
    '..baaaab..',
    '...bbbb...',
  ] },

  oxygen: { p: { a: '#2f8fa9', A: '#a6fcfa', b: '#1c5f7a' }, m: [
    '...bbbb...',
    '...baab...',
    '.aaaaaaaa.',
    '.aaAAAAaa.',
    '.aaAAAAaa.',
    '.aaAAAAaa.',
    '.aaAAAAaa.',
    '.aaaaaaaa.',
    '.aaaaaaaa.',
    '...aaaa...',
  ] },

  crystal: { p: { a: '#b98a4f', A: '#ffbe5c', b: '#8a6a3a' }, m: [
    '....aa....',
    '...aAAa...',
    '...aAAa...',
    '..aAAAAa..',
    '..aAAAAa..',
    '.aaAAAAaa.',
    '.aAAAAAAa.',
    '.aaAAAAaa.',
    '..aaaaaa..',
    '...aaaa...',
  ] },
};

// ---------------------------------------------------------------------------
// sprite canvas cache
// ---------------------------------------------------------------------------
const spriteCache = new Map();

export function spriteCanvas(key, scale = 3) {
  const cacheKey = `${key}@${scale}`;
  if (spriteCache.has(cacheKey)) return spriteCache.get(cacheKey);
  const def = SPRITES[key];
  if (!def) return null;
  const w = Math.max(...def.m.map((r) => r.length));
  const h = def.m.length;
  const c = document.createElement('canvas');
  c.width = w * scale; c.height = h * scale;
  const ctx = c.getContext('2d');
  for (let y = 0; y < h; y++) {
    const row = def.m[y];
    for (let x = 0; x < row.length; x++) {
      const ch = row[x];
      if (ch === '.' || ch === ' ') continue;
      ctx.fillStyle = def.p[ch] || '#fff';
      ctx.fillRect(x * scale, y * scale, scale, scale);
    }
  }
  spriteCache.set(cacheKey, c);
  return c;
}

export function drawSpriteGlow(ctx, key, x, y, scale = 3, glowAlpha = 0.35) {
  const def = SPRITES[key];
  const spr = spriteCanvas(key, scale);
  if (!spr) return;
  if (def?.glow) {
    const r = spr.width * 0.9;
    const g = ctx.createRadialGradient(x + spr.width / 2, y + spr.height / 2, 2, x + spr.width / 2, y + spr.height / 2, r);
    g.addColorStop(0, hexA(def.glow, glowAlpha));
    g.addColorStop(1, hexA(def.glow, 0));
    ctx.fillStyle = g;
    ctx.fillRect(x - r, y - r, r * 2, r * 2);
  }
  ctx.drawImage(spr, x, y);
}

export function hexA(hex, alpha) {
  const v = hex.replace('#', '');
  const r = parseInt(v.slice(0, 2), 16), g = parseInt(v.slice(2, 4), 16), b = parseInt(v.slice(4, 6), 16);
  return `rgba(${r},${g},${b},${alpha})`;
}

// ---------------------------------------------------------------------------
// animated background: the real game art (assets/images, prepared from the
// design/ folder) + light atmospheric overlay — god rays, plankton, bubbles.
// The title art is shown on the auth screen; the station art once in the app,
// with a slow crossfade between them.
// ---------------------------------------------------------------------------
const bgArt = {
  title: { img: null, ready: false },
  station: { img: null, ready: false },
};

function loadArt(key, src) {
  const img = new Image();
  img.onload = () => { bgArt[key].img = img; bgArt[key].ready = true; };
  img.src = src;
}

function drawArtCover(ctx, img, w, h, alpha) {
  if (alpha <= 0.003) return;
  const scale = Math.max(w / img.width, h / img.height);
  const dw = img.width * scale, dh = img.height * scale;
  const dx = (w - dw) / 2, dy = (h - dh) / 2;
  ctx.save();
  ctx.globalAlpha = alpha;
  ctx.imageSmoothingEnabled = false; // keep the pixel-art crisp
  ctx.drawImage(img, dx, dy, dw, dh);
  ctx.restore();
}

export function startBackground(canvas) {
  const ctx = canvas.getContext('2d');
  let w = 0, h = 0;
  loadArt('title', 'assets/title_bg.png');
  loadArt('station', 'assets/station_bg.png');
  const plankton = Array.from({ length: 70 }, () => ({
    x: Math.random(), y: Math.random(), s: 1 + Math.random() * 2,
    v: 0.002 + Math.random() * 0.006, tw: Math.random() * Math.PI * 2,
  }));
  const bubbles = Array.from({ length: 24 }, () => ({
    x: Math.random(), y: Math.random(), s: 1 + Math.random() * 2.5, v: 0.003 + Math.random() * 0.008,
  }));
  let t = 0, raf = 0, artMix = 0; // 0 = title art, 1 = station art

  function resize() {
    w = canvas.width = innerWidth;
    h = canvas.height = innerHeight;
  }
  addEventListener('resize', resize);
  resize();

  function frame() {
    t += 1 / 60;

    // base: deep-water gradient in case art is still loading
    const g = ctx.createLinearGradient(0, 0, 0, h);
    g.addColorStop(0, '#04131e');
    g.addColorStop(0.45, '#07202e');
    g.addColorStop(1, '#020a12');
    ctx.fillStyle = g;
    ctx.fillRect(0, 0, w, h);

    // crossfade title art (auth screen) <-> station art (in app)
    const inApp = !document.getElementById('app').classList.contains('hidden');
    const target = inApp ? 1 : 0;
    artMix += (target - artMix) * 0.04;
    if (bgArt.title.ready) drawArtCover(ctx, bgArt.title.img, w, h, 1 - artMix);
    if (bgArt.station.ready) drawArtCover(ctx, bgArt.station.img, w, h, artMix);

    // readability scrim like in the SDL menus
    ctx.fillStyle = 'rgba(2, 6, 11, 0.42)';
    ctx.fillRect(0, 0, w, h);

    // god rays
    ctx.save();
    ctx.globalCompositeOperation = 'lighter';
    for (let i = 0; i < 5; i++) {
      const rx = (w * 0.15) + i * w * 0.17 + Math.sin(t * 0.15 + i) * 22;
      const grad = ctx.createLinearGradient(rx, 0, rx + 60, h * 0.8);
      grad.addColorStop(0, 'rgba(89, 190, 200, 0.05)');
      grad.addColorStop(1, 'rgba(89, 190, 200, 0)');
      ctx.fillStyle = grad;
      ctx.beginPath();
      ctx.moveTo(rx, 0);
      ctx.lineTo(rx + 90, 0);
      ctx.lineTo(rx + 190, h * 0.85);
      ctx.lineTo(rx + 40, h * 0.8);
      ctx.closePath();
      ctx.fill();
    }
    ctx.restore();

    // plankton
    for (const p of plankton) {
      p.y -= p.v / 60;
      p.tw += 0.03;
      if (p.y < -0.02) { p.y = 1.02; p.x = Math.random(); }
      const a = 0.10 + 0.12 * (Math.sin(p.tw) * 0.5 + 0.5);
      ctx.fillStyle = `rgba(89, 240, 240, ${a.toFixed(3)})`;
      ctx.fillRect(p.x * w, p.y * h, p.s, p.s);
    }
    // bubbles
    for (const b of bubbles) {
      b.y -= b.v / 40;
      if (b.y < -0.03) { b.y = 1.03; b.x = Math.random(); }
      ctx.strokeStyle = 'rgba(120, 200, 220, 0.13)';
      ctx.beginPath();
      ctx.arc(b.x * w, b.y * h, b.s + 1, 0, Math.PI * 2);
      ctx.stroke();
    }

    raf = requestAnimationFrame(frame);
  }
  frame();
  return () => cancelAnimationFrame(raf);
}

// ---------------------------------------------------------------------------
// dive scene: water column of the current biome with the shuttle descending
// ---------------------------------------------------------------------------
const fauna = []; // transient glyphs spawned by log events
let sceneState = null;

export function updateDiveScene(state) {
  sceneState = state; // { progress, shuttleKey, palette }
  if (state?.progress) {
    const known = new Set(state.progress.events.map((e) => e.t));
    for (const ev of state.progress.events) {
      if (fauna.some((f) => f.t === ev.t)) continue;
      const key = ev.sp || (ev.k === 'tritium' ? 'crystal' : null);
      if (!key) continue;
      fauna.push({
        t: ev.t, key, x: Math.random() > 0.5 ? -20 : 380, y: 40 + Math.random() * 420,
        vx: (Math.random() * 0.4 + 0.25) * (ev.sp && ev.boss ? 0.6 : 1.4),
        born: performance.now(), kind: ev.k,
      });
    }
    for (let i = fauna.length - 1; i >= 0; i--) {
      const f = fauna[i];
      if (f.x < -30 || f.x > 410) fauna.splice(i, 1);
    }
  }
}

const diveBubbles = Array.from({ length: 26 }, () => ({
  x: Math.random() * 360, y: Math.random() * 520, s: 1 + Math.random() * 2.4, v: 0.25 + Math.random() * 0.7,
}));
const divePlankton = Array.from({ length: 40 }, () => ({
  x: Math.random() * 360, y: Math.random() * 520, s: 1 + Math.random() * 1.6, tw: Math.random() * Math.PI * 2,
}));

const fmtDepth = (m) => (m >= 1000 ? `${(m / 1000).toFixed(m % 1000 ? 1 : 0)}км` : `${m}м`);

export function paintDiveScene(canvas, dtMs) {
  const ctx = canvas.getContext('2d');
  const W = canvas.width, H = canvas.height;
  const pal = sceneState?.palette || { water1: '#0d2e3a', water2: '#123a48', floor: '#06131c', accent: '#59f0f0' };
  const prog = sceneState?.progress;

  const g = ctx.createLinearGradient(0, 0, 0, H);
  g.addColorStop(0, pal.water2);
  g.addColorStop(0.5, pal.water1);
  g.addColorStop(1, pal.floor);
  ctx.fillStyle = g;
  ctx.fillRect(0, 0, W, H);

  // depth ruler (fixed marks from the biome's maximum depth)
  const depthMax = (sceneState && sceneState.depthMax) || 12000;
  ctx.font = '10px monospace';
  ctx.textAlign = 'left';
  for (let i = 0; i <= 10; i++) {
    const y = (i / 10) * (H - 30) + 20;
    ctx.fillStyle = 'rgba(84, 170, 178, 0.35)';
    ctx.fillRect(26, y, i % 5 === 0 ? 14 : 8, 1);
    if (i % 5 === 0) {
      const dm = Math.round(depthMax * (1 - i / 10));
      ctx.fillStyle = 'rgba(84, 170, 178, 0.6)';
      ctx.fillText(`${fmtDepth(dm)}`, 44, y + 3);
    }
  }

  // ambient particles
  for (const p of divePlankton) {
    p.tw += 0.04;
    p.y -= 0.05;
    if (p.y < 0) p.y = H;
    ctx.fillStyle = `rgba(89, 240, 240, ${(0.08 + 0.1 * (Math.sin(p.tw) * 0.5 + 0.5)).toFixed(3)})`;
    ctx.fillRect(p.x, p.y, p.s, p.s);
  }
  for (const b of diveBubbles) {
    b.y -= b.v;
    if (b.y < -4) { b.y = H + 4; b.x = Math.random() * W; }
    ctx.strokeStyle = 'rgba(120, 200, 220, 0.2)';
    ctx.beginPath(); ctx.arc(b.x, b.y, b.s, 0, Math.PI * 2); ctx.stroke();
  }

  // fauna glyphs from the event log
  for (const f of fauna) {
    f.x += f.vx * (dtMs / 16);
    drawSpriteGlow(ctx, f.key, f.x, f.y, f.kind === 'boss' || f.key === 'abyssmaw' ? 4 : 3, 0.3);
  }

  // shuttle at current depth
  const now = performance.now();
  const shuttleKey = sceneState?.shuttleKey || 'bath';
  const depthFrac = prog ? Math.min(1, prog.depth / (prog.depthLabel ? 12500 : 12500)) : 0;
  const easeY = 30 + depthFrac * (H - 110);
  const bob = Math.sin(now / 700) * 3;
  drawSpriteGlow(ctx, shuttleKey, W / 2 - 24, easeY + bob, 3, 0.45);

  // descending beacon line
  ctx.strokeStyle = 'rgba(64, 180, 186, 0.18)';
  ctx.setLineDash([3, 5]);
  ctx.beginPath();
  ctx.moveTo(W / 2, 0);
  ctx.lineTo(W / 2, easeY + bob);
  ctx.stroke();
  ctx.setLineDash([]);
}
