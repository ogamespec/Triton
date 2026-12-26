// Pixel-art renderer. Sprites are the original procedural art exported from
// src/sprites.cpp and scaled with nearest-neighbor. Also hosts the animated
// title background and the live dive scene (water column, depth ruler,
// shuttle, fauna, bubbles).
'use strict';

import { SPRITE_ART } from './sprites-data.js';
import { ARTIFACT_ART } from './artifact-sprites-data.js';

// ---------------------------------------------------------------------------
// sprite atlas: the same procedural pixel art as the SDL version, exported
// from src/sprites.cpp into sprites-data.js (base64 RGBA, nearest-neighbor).
// ---------------------------------------------------------------------------
export const SPRITES = SPRITE_ART;
// The 32 ancient-artifact sprites live in their own generated module; expose
// them under the same keys the regular pixel-art canvas cache uses.
for (let i = 0; i < ARTIFACT_ART.length; i++) SPRITES[`artifact${i}`] = ARTIFACT_ART[i];

// Soft halo colours used by the SDL renderer around each sprite. The sprites
// themselves already carry their baked-in glow; this adds the ambient pulse.
const SPRITE_GLOW = {
  medusa: '#59f0f0', crab: '#5adcc8', minnow: '#78f0be', lurkfin: '#4ac8a0',
  prowler: '#59f0f0', ray: '#ffe082', borer: '#f08a46', cteno: '#e066ff',
  shade: '#9d78ff', scorpion: '#e066ff', nautiloid: '#ff96b4', keeper: '#ffbe5c',
  crypto: '#9d78ff', mimic: '#ff5caa', weaver: '#e066ff', maw: '#ff5c6e',
  drone: '#ffbe5c', abyssmaw: '#53d6c4',
  bath: '#59f0f0', dragonfly: '#ffbe5c', nautilus: '#9d78ff',
  symbiont: '#45d68d', geyser: '#f08a46',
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
  const w = def.w, h = def.h;
  const src = document.createElement('canvas');
  src.width = w; src.height = h;
  const raw = atob(def.data);
  const pixels = new Uint8ClampedArray(raw.length);
  for (let i = 0; i < raw.length; i++) pixels[i] = raw.charCodeAt(i);
  src.getContext('2d').putImageData(new ImageData(pixels, w, h), 0, 0);

  const c = document.createElement('canvas');
  c.width = Math.max(1, Math.round(w * scale));
  c.height = Math.max(1, Math.round(h * scale));
  const ctx = c.getContext('2d');
  ctx.imageSmoothingEnabled = false;
  ctx.drawImage(src, 0, 0, c.width, c.height);
  spriteCache.set(cacheKey, c);
  return c;
}

export function drawSpriteGlow(ctx, key, x, y, scale = 3, glowAlpha = 0.35) {
  const spr = spriteCanvas(key, scale);
  if (!spr) return;
  const glow = SPRITE_GLOW[key];
  if (glow) {
    const cx = x + spr.width / 2, cy = y + spr.height / 2;
    const r = Math.max(spr.width, spr.height) * 0.9;
    // Quadratic falloff mirroring the SDL makeGlowArt() texture: k = (1-d)^2.
    // The fill rect must share the gradient's center, otherwise its edges cut
    // the halo while alpha is still visible (the old "square glow" bug).
    const g = ctx.createRadialGradient(cx, cy, 1, cx, cy, r);
    g.addColorStop(0, hexA(glow, glowAlpha));
    g.addColorStop(0.5, hexA(glow, glowAlpha * 0.25));
    g.addColorStop(0.75, hexA(glow, glowAlpha * 0.06));
    g.addColorStop(1, hexA(glow, 0));
    ctx.fillStyle = g;
    ctx.fillRect(cx - r, cy - r, r * 2, r * 2);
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
    for (const ev of state.progress.events) {
      if (fauna.some((f) => f.t === ev.t)) continue;
      const key = ev.sp || (ev.k === 'tritium' ? 'crystal' : null);
      if (!key) continue;
      // enter from either side of the 360px canvas; keep velocity direction
      // consistent with the entry side or the glyph never becomes visible
      const fromRight = Math.random() > 0.5;
      const speed = (Math.random() * 0.4 + 0.25) * (ev.sp && ev.boss ? 0.6 : 1.4);
      fauna.push({
        t: ev.t, key, x: fromRight ? 380 : -20, y: 40 + Math.random() * 420,
        vx: fromRight ? -speed : speed,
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
    const scale = f.key === 'abyssmaw' ? 0.85 : f.kind === 'boss' ? 4 : 3;
    drawSpriteGlow(ctx, f.key, f.x, f.y, scale, 0.3);
  }

  // shuttle at current depth (relative to the biome's maximum depth)
  const now = performance.now();
  const shuttleKey = sceneState?.shuttleKey || 'bath';
  const depthFrac = prog ? Math.min(1, prog.depth / depthMax) : 0;
  const easeY = 30 + depthFrac * (H - 110);
  const bob = Math.sin(now / 700) * 3;
  const shuttleSpr = spriteCanvas(shuttleKey, 3);
  const shuttleX = W / 2 - (shuttleSpr ? shuttleSpr.width / 2 : 24);
  drawSpriteGlow(ctx, shuttleKey, shuttleX, easeY + bob, 3, 0.45);

  // descending beacon line
  ctx.strokeStyle = 'rgba(64, 180, 186, 0.18)';
  ctx.setLineDash([3, 5]);
  ctx.beginPath();
  ctx.moveTo(W / 2, 0);
  ctx.lineTo(W / 2, easeY + bob);
  ctx.stroke();
  ctx.setLineDash([]);
}
