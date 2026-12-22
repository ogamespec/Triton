#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Нагрузочный тест браузерной версии «Тритона» (issue #5: 200 игроков).

Только стандартная библиотека Python 3.8+. Модель игрока повторяет реальную
нагрузку: опрос состояния, старты заплывов, модернизация, покупки, бар (чат),
рейтинги, архив; часть игроков держит SSE-подключение к бару всё время теста.

Пример:
    python loadtest.py --host localhost --port 8080 --players 200 --duration 180 --ramp 30
"""

import argparse
import http.client
import json
import random
import socket
import statistics
import sys
import threading
import time
from collections import defaultdict
from datetime import datetime

# ---------------------------------------------------------------------------

class Metrics:
    def __init__(self):
        self.lock = threading.Lock()
        self.lat = defaultdict(list)       # endpoint -> [ms]
        self.status = defaultdict(int)     # endpoint -> count by class (2xx/4xx/5xx)
        self.errors = defaultdict(int)     # endpoint -> conn errors
        self.t0 = None
        self.t1 = None

    def record(self, endpoint, ms, status):
        with self.lock:
            self.lat[endpoint].append(ms)
            if status is None:
                self.errors[endpoint] += 1
            else:
                cls = f"{status // 100}xx"
                self.status[(endpoint, cls)] += 1

    def report(self, duration):
        lines = []
        total = 0
        errs = 0
        rows = []
        for ep in sorted(self.lat):
            xs = sorted(self.lat[ep])
            n = len(xs)
            total += n
            errs += self.errors[ep]
            ok = self.status.get((ep, "2xx"), 0)
            c4 = self.status.get((ep, "4xx"), 0)
            c5 = self.status.get((ep, "5xx"), 0)
            p50 = xs[n // 2]
            p95 = xs[int(n * 0.95)] if n >= 20 else xs[-1]
            p99 = xs[int(n * 0.99)] if n >= 100 else xs[-1]
            rows.append((ep, n, p50, p95, p99, xs[-1], ok, c4, c5, self.errors[ep],
                         statistics.mean(xs)))
        lines.append(f"{'endpoint':<24}{'req':>7}{'p50':>8}{'p95':>8}{'p99':>8}{'max':>8}{'mean':>8}{'2xx':>8}{'4xx':>7}{'5xx':>6}{'err':>6}")
        for ep, n, p50, p95, p99, mx, ok, c4, c5, e, mean in rows:
            lines.append(f"{ep:<24}{n:>7}{p50:>8.1f}{p95:>8.1f}{p99:>8.1f}{mx:>8.1f}{mean:>8.1f}{ok:>8}{c4:>7}{c5:>6}{e:>6}")
        rps = total / duration if duration else 0
        lines.append("")
        lines.append(f"запросов всего: {total}   ошибок соединений: {errs}   RPS: {rps:.1f}   длительность: {duration:.0f} c")
        return "\n".join(lines)


class Player(threading.Thread):
    """Виртуальный исследователь: логин и периодические действия."""

    def __init__(self, idx, args, metrics, stop_evt):
        super().__init__(daemon=True)
        self.login = f"{args.prefix}{idx:03d}"
        self.password = "loadtest"
        self.args = args
        self.metrics = metrics
        self.stop_evt = stop_evt
        self.token = None
        self.conn = None
        self.rnd = random.Random(idx * 7919 + 13)

    # --- transport ---------------------------------------------------------
    def connect(self):
        if self.conn is None:
            self.conn = http.client.HTTPConnection(self.args.host, self.args.port, timeout=10)
        return self.conn

    def request(self, method, path, body=None, auth=True):
        conn = self.connect()
        headers = {"Content-Type": "application/json"}
        if auth and self.token:
            headers["Authorization"] = f"Bearer {self.token}"
        payload = json.dumps(body) if body is not None else None
        t0 = time.perf_counter()
        status = None
        data = None
        try:
            conn.request(method, path, payload, headers)
            resp = conn.getresponse()
            status = resp.status
            data = resp.read()
        except Exception:
            self.metrics.record(path, (time.perf_counter() - t0) * 1000, None)
            try:
                conn.close()
            except Exception:
                pass
            self.conn = None
            return None
        ms = (time.perf_counter() - t0) * 1000
        self.metrics.record(path, ms, status)
        if status >= 500:
            # сервер в беде — рвём соединение, чтобы не наследовать битый keep-alive
            try:
                conn.close()
            except Exception:
                pass
            self.conn = None
        try:
            return json.loads(data.decode("utf-8"))
        except Exception:
            return None

    # --- lifecycle ---------------------------------------------------------
    def ensure_account(self):
        r = self.request("POST", "/api/register", {"login": self.login, "password": self.password}, auth=False)
        if r and r.get("token"):
            self.token = r["token"]
            return
        r = self.request("POST", "/api/login", {"login": self.login, "password": self.password}, auth=False)
        if r and r.get("token"):
            self.token = r["token"]

    def run(self):
        # рассадка по рампе, чтобы не лупить одной очередью
        delay = self.rnd.uniform(0, max(0.1, self.args.ramp))
        if self.stop_evt.wait(delay):
            return
        self.ensure_account()
        if not self.token:
            self.metrics.record("/api/auth-fail", 0, None)
            return
        while not self.stop_evt.is_set():
            try:
                self.act()
            except Exception:
                pass
            if self.stop_evt.wait(self.rnd.uniform(self.args.pause_min, self.args.pause_max)):
                break
        self.close()

    def act(self):
        s = self.state
        if s is None:
            return
        roll = self.rnd.random()
        if s.get("dive"):
            pass  # в воде: просто ждём и опрашиваем
        elif roll < self.args.dive_prob:
            target = self.rnd.randint(1, max(1, s.get("maxTarget", 1)))
            self.request("POST", "/api/dive/start",
                         {"shuttle": 0, "target": target, "mode": "dive"})
            return
        elif roll < self.args.dive_prob + 0.06 and s["tritium"] > 120:
            self.request("POST", "/api/building/upgrade", {"id": self.rnd.choice(
                ["extractor", "refinery", "warehouse", "drones"])})
            return
        elif roll < self.args.dive_prob + 0.10 and s["tritium"] > 60:
            self.request("POST", "/api/shuttle/upgrade",
                         {"shuttle": 0, "upgrade": self.rnd.choice(["hull", "harpoon", "scanner"])})
            return
        elif roll < self.args.dive_prob + 0.13:
            self.request("POST", "/api/item/buy", {"id": self.rnd.randint(0, 3), "qty": 1})
            return
        elif roll < self.args.dive_prob + 0.17:
            self.request("GET", f"/api/ratings?board={self.rnd.choice(['tritium', 'fauna', 'dives', 'depth', 'achievements'])}")
            return
        elif roll < self.args.dive_prob + 0.20:
            self.request("GET", "/api/bestiary" if self.rnd.random() < 0.5 else "/api/lore")
            return
        elif roll < self.args.dive_prob + 0.215:
            self.request("GET", "/api/chat")
            return
        elif roll < self.args.dive_prob + 0.225 and s["tritium"] > 50:
            self.request("POST", "/api/chat",
                         {"text": f"тост от {self.login}: за ушедших на глубину!"})
            return

    @property
    def state(self):
        return self.request("GET", "/api/state")

    def close(self):
        try:
            self.conn.close()
        except Exception:
            pass


def open_sse(host, port, token, timeout=5.0):
    s = socket.create_connection((host, port), timeout=timeout)
    req = f"GET /api/chat/stream?token={token} HTTP/1.1\r\nHost: {host}:{port}\r\nAccept: text/event-stream\r\n\r\n"
    s.sendall(req.encode())
    head = s.recv(512)
    if b"200" not in head.split(b"\r\n")[0]:
        s.close()
        return None
    return s


# ---------------------------------------------------------------------------

def main():
    ap = argparse.ArgumentParser(description="Нагрузочный тест «Тритона web»")
    ap.add_argument("--host", default="localhost")
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--players", type=int, default=200)
    ap.add_argument("--duration", type=int, default=300, help="сек активной фазы")
    ap.add_argument("--ramp", type=int, default=30, help="сек рассадки игроков")
    ap.add_argument("--pause-min", type=float, default=1.0, dest="pause_min")
    ap.add_argument("--pause-max", type=float, default=4.0, dest="pause_max")
    ap.add_argument("--dive-prob", type=float, default=0.35, dest="dive_prob",
                    help="доля циклов, начинающих заплыв, если челнок свободен")
    ap.add_argument("--prefix", default="pilot_")
    ap.add_argument("--sse", type=int, default=50, help="сколько игроков держат SSE-бар")
    ap.add_argument("--report", default="", help="файл отчёта (markdown)")
    args = ap.parse_args()

    print(f"=== ТРИТОН // нагрузочный тест: {args.players} игроков, {args.duration} c, рампа {args.ramp} c ===")
    metrics = Metrics()
    stop_evt = threading.Event()

    # прогрев + проверка доступности
    probe = Player(99999, args, metrics, stop_evt)
    probe.ensure_account()
    if not probe.token:
        print("[!] Сервер не отвечает на /api/register — тест отменён.")
        sys.exit(1)
    print(f"[i] сервер жив, пробный игрок: {probe.login}")
    probe.close()

    # старт пула SSE
    sse_ok = 0

    def sse_worker(idx, ready):
        time.sleep(idx * 0.1)
        tok = None
        # свой токен для SSE-игрока
        conn = http.client.HTTPConnection(args.host, args.port, timeout=10)
        body = json.dumps({"login": f"{args.prefix}bar{idx:03d}", "password": "loadtest"})
        conn.request("POST", "/api/register", body, {"Content-Type": "application/json"})
        resp = conn.getresponse()
        data = resp.read()
        r = json.loads(data.decode()) if data else {}
        tok = r.get("token")
        if not tok:
            conn.request("POST", "/api/login", body, {"Content-Type": "application/json"})
            resp = conn.getresponse()
            r = json.loads(resp.read().decode() or "{}")
            tok = r.get("token")
        try:
            conn.close()
        except Exception:
            pass
        if not tok:
            ready.set()
            return
        s = open_sse(args.host, args.port, tok)
        if s:
            sse_holder.append(s)
        ready.set()

    sse_holder = []
    if args.sse > 0:
        readies = []
        for i in range(args.sse):
            rd = threading.Event()
            readies.append(rd)
            threading.Thread(target=sse_worker, args=(i, rd), daemon=True).start()
        for rd in readies:
            rd.wait(20)
        sse_ok = len(sse_holder)
        print(f"[i] SSE-подключений открыто: {sse_ok}/{args.sse}")

    # игроки
    players = []
    for i in range(args.players):
        p = Player(i, args, metrics, stop_evt)
        players.append(p)
    t0 = time.time()
    for p in players:
        p.start()
    print(f"[i] 200-игрочный цикл запущен, активная фаза {args.duration} c...")
    time.sleep(args.duration)
    t1 = time.time()
    stop_evt.set()
    for p in players:
        p.join(15)
    for s in sse_holder:
        try:
            s.close()
        except Exception:
            pass
    duration = t1 - t0
    report = metrics.report(duration)
    print()
    print(report)

    md = []
    md.append(f"# Нагрузочный тест «Тритон web» — {datetime.now():%Y-%m-%d %H:%M}")
    md.append("")
    md.append(f"- игроков: **{args.players}** (+{sse_ok} SSE-бар), активная фаза: **{duration:.0f} c**, рампа: {args.ramp} c")
    md.append(f"- пауза между действиями: {args.pause_min}–{args.pause_max} c, вероятность старта заплыва: {args.dive_prob}")
    md.append("")
    md.append("```")
    md.append(report)
    md.append("```")
    if args.report:
        with open(args.report, "w", encoding="utf-8") as f:
            f.write("\n".join(md) + "\n")
        print(f"\n[i] отчёт сохранён: {args.report}")


if __name__ == "__main__":
    main()
