#!/usr/bin/env python3
"""Local dev harness for the Triton web frontend: serves frontend/ statics and
stubs the REST API with plausible data (including a long-running dive) so the
UI can be exercised without Node/Docker. Not part of the deployment."""
import json
import re
import time
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

FRONTEND = Path(__file__).resolve().parents[1] / 'frontend'
PORT = 8123

NOW = time.time() * 1000

BIOMES = [
    {'id': i, 'sector': f'СЕКТОР 0{i+1} // ТЕСТ', 'chapter': f'ГЛАВА {i+1}',
     'depthLabel': f'ГЛУБИНА {1200 * (i+1)} М', 'depth': 1200 * (i + 1)}
    for i in range(9)
]
BIOMES[6]['sector'] = 'СЕКТОР 07 // СЕРДЦЕ АНОМАЛИИ'

PALETTE = {'water1': '#1a392e', 'water2': '#204538', 'hi': '#3a6f5a', 'floor': '#0b1a15', 'accent': '#82ffb8'}

ENEMIES = [
    {'id': k, 'name': k, 'role': 'Хищник', 'desc': 'desc', 'habitat': 'h', 'hp': 10, 'dmg': 2,
     'armor': 0, 'tritium': 3, 'boss': 0, 'mech': 0, 'poison': 0, 'glow': '#59f0f0'}
    for k in ['medusa', 'crab', 'minnow', 'lurkfin', 'keeper']
]

SHUTTLES = [
    {'id': i, 'key': k, 'name': n, 'role': 'РОЛЬ', 'desc': 'desc', 'bonuses': ['бонус'],
     'unlocked': i < 2, 'unlockDesc': '' if i < 2 else 'Откройте сектор 06',
     'accent': a,
     'levels': {'hull': 1, 'harpoon': 1, 'engine': 1, 'salvage': 0, 'scanner': 0},
     'costs': {'hull': 30, 'harpoon': 30, 'engine': 30, 'salvage': None, 'scanner': None},
     'artifactSlots': [0, 0, 0], 'artifactEffects': {'hullMax': 0, 'oxygenMax': 0},
     'preview': {'hullMax': 90, 'harpoon': 5, 'oxygenMax': 130, 'salvagePct': 35, 'durationMult': 1.0}}
    for i, (k, n, a) in enumerate([('bath', 'БАТИСКАФ', '#4fe3e0'), ('dragonfly', 'СТРЕКОЗА', '#ffbe5c'),
                                   ('nautilus', 'НАУТИЛУС', '#9d78ff')])
]

DIVE_DURATION = 20 * 60 * 1000
DIVE_START = NOW - 4 * 60 * 1000  # dive started 4 minutes ago
DIVE_ACTIVE = False  # launch from the UI (НАЧАТЬ ЗАПЛЫВ) to simulate a dive


def dive_progress():
    elapsed = time.time() * 1000 - DIVE_START
    events = [
        {'t': 5000, 'k': 'log', 'tx': 'Отстыковка завершена. Веди.', 'd': 100, 'h': 90, 'o': 128, 'tr': 0},
        {'t': 30000, 'k': 'tritium', 'tx': 'Залежь трития вскрыта.', 'tr': 12, 'd': 600, 'h': 90, 'o': 120, 'tr': 12},
        {'t': 60000, 'k': 'enemy', 'tx': 'Медуза атакует!', 'sp': 'medusa', 'd': 1200, 'h': 84, 'o': 110, 'tr': 12},
        {'t': 65000, 'k': 'kill', 'tx': 'Медуза уничтожена.', 'tr': 4, 'd': 1300, 'h': 84, 'o': 108, 'tr': 16},
        {'t': 90000, 'k': 'enemy', 'tx': 'Краб в агроне!', 'sp': 'crab', 'd': 1800, 'h': 80, 'o': 100, 'tr': 16},
        {'t': 95000, 'k': 'kill', 'tx': 'Краб уничтожен.', 'tr': 3, 'd': 1900, 'h': 80, 'o': 98, 'tr': 19},
        {'t': 120000, 'k': 'tritium', 'tx': 'Богатая жила!', 'tr': 25, 'd': 2400, 'h': 78, 'o': 90, 'tr': 44},
        {'t': 150000, 'k': 'boss', 'tx': 'Страж Ковчега пробуждается!', 'sp': 'keeper', 'boss': 1, 'd': 3000, 'h': 60, 'o': 80, 'tr': 44},
        {'t': 180000, 'k': 'oxygen', 'tx': 'Кислород на исходе.', 'd': 3600, 'h': 55, 'o': 40, 'tr': 44},
        {'t': 200000, 'k': 'item', 'tx': 'Найден ремонтный комплект.', 'd': 4000, 'h': 65, 'o': 60, 'tr': 44},
    ]
    last = [e for e in events if e['t'] <= elapsed][-1]
    f = min(1.0, elapsed / DIVE_DURATION)
    return {
        'id': 42, 'mode': 'dive', 'target': 7, 'shuttle': 0,
        'startedAt': DIVE_START, 'endsAt': DIVE_START + DIVE_DURATION,
        'durationMs': DIVE_DURATION, 'elapsed': elapsed, 'pct': f,
        'phase': 'descent' if f < 0.4 else ('bottom' if f < 0.65 else 'ascent'),
        'depth': last['d'], 'depthLabel': 'ГЛУБИНА 10 400 М',
        'hull': last['h'], 'oxygen': last['o'], 'tritium': last['tr'],
        'hullMax': 90, 'oxygenMax': 130, 'outcomeHint': '',
        'events': [e for e in events if e['t'] <= elapsed][-40:],
    }


def state_payload():
    n = time.time() * 1000
    return {
        'user': {'id': 1, 'login': 'tester'},
        'tritium': 240, 'cap': 500, 'productionPerHour': 12,
        'station': {'integrity': 92, 'tier': 'ok', 'tierName': 'ШТАТНАЯ', 'tierColor': '#45d68d', 'oxygenDelta': 10, 'repairCost': 3},
        'buildings': [
            {'id': 'extractor', 'name': 'Экстрактор', 'desc': 'Добывает тритий', 'spec': '', 'level': 2, 'max': 5, 'cost': 60, 'prod': 12},
            {'id': 'warehouse', 'name': 'Склад', 'desc': 'Ёмкость', 'spec': '', 'level': 1, 'max': 5, 'cost': 45, 'capValue': 500},
            {'id': 'refinery', 'name': 'Рафинерия', 'desc': 'Кислород', 'spec': '', 'level': 1, 'max': 5, 'cost': 45},
        ],
        'shuttles': SHUTTLES,
        'consumables': [2, 1, 0, 3],
        'artifacts': [0, 1, 2],
        'artifactSlots': [[1, 0, 0], [0, 2, 0], [0, 0, 3]],
        'artifactCount': 3, 'artifactTotal': 32,
        'stats': {'dives_total': 12, 'dives_done': 10, 'mined_total': 5400, 'kills_total': 87,
                  'best_sector': 7, 'loreCount': 3, 'artifactCount': 3, 'artifactTotal': 32, 'achScore': 40},
        'achievements': {'first_dive': True},
        'unlocked': [0, 1],
        'abyssalReadyAt': n + 1200000,
        'maxTarget': 7,
        'dive': dive_progress() if DIVE_ACTIVE else None,
        'lastResult': None,
        'events': {'convoy': {'active': False, 'startMs': n, 'endMs': n + 600000, 'nextMs': n + 3600000},
                   'storm': {'active': True, 'mult': 2, 'startMs': n - 300000, 'endMs': n + 600000, 'nextStartMs': n + 3600000},
                   'abyssalCooldownSec': 3600},
        'online': {'count': 1, 'list': [{'login': 'tester', 'best_sector': 7, 'dives_done': 10}]},
        'serverNow': n,
    }


META = {
    'enemies': ENEMIES,
    'biomes': BIOMES,
    'shuttles': SHUTTLES,
    'upgrades': [
        {'id': 'hull', 'name': 'Корпус', 'desc': 'Прочность', 'max': 5},
        {'id': 'harpoon', 'name': 'Гарпун', 'desc': 'Урон', 'max': 5},
        {'id': 'engine', 'name': 'Двигатель', 'desc': 'Скорость', 'max': 3},
        {'id': 'salvage', 'name': 'Спасение', 'desc': 'Сохранение груза', 'max': 4},
        {'id': 'scanner', 'name': 'Сканер', 'desc': 'Поиск', 'max': 3},
    ],
    'buildings': [
        {'id': 'extractor', 'name': 'Экстрактор', 'desc': 'Добывает тритий', 'base': 30, 'mult': 1.6, 'max': 5, 'spec': ''},
        {'id': 'warehouse', 'name': 'Склад', 'desc': 'Ёмкость', 'base': 30, 'mult': 1.6, 'max': 5, 'spec': ''},
        {'id': 'refinery', 'name': 'Рафинерия', 'desc': 'Кислород', 'base': 30, 'mult': 1.6, 'max': 5, 'spec': ''},
    ],
    'items': [
        {'id': 0, 'name': 'Ремкомплект', 'desc': '+20 корпус', 'cost': 15},
        {'id': 1, 'name': 'Баллон O₂', 'desc': '+40 кислорода', 'cost': 12},
        {'id': 2, 'name': 'Антидот', 'desc': 'Снимает яд', 'cost': 10},
        {'id': 3, 'name': 'Ячейка', 'desc': '+30 к грузу', 'cost': 18},
    ],
    'lore': [{'id': 0, 'title': 'Т', 'source': 'С'}],
    'achievements': [{'id': 'first_dive', 'name': 'Первый заплыв', 'desc': 'Совершите первый заплыв', 'score': 10}],
    'artifacts': [{'id': i, 'name': f'Артефакт {i}', 'desc': 'древний', 'color': '#9d78ff', 'effect': {}} for i in range(3)],
    'artifactSlots': 3,
    'abyssalCooldownSec': 3600,
    'timeScale': 1,
    'convoy': {'hour': 20, 'minute': 0, 'minutes': 30},
}

MIME = {'.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8',
        '.css': 'text/css; charset=utf-8', '.png': 'image/png', '.ttf': 'font/ttf',
        '.ico': 'image/x-icon', '.json': 'application/json'}


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *a): pass

    def _send(self, code, body, ctype='application/json'):
        data = body if isinstance(body, bytes) else json.dumps(body, ensure_ascii=False).encode()
        self.send_response(code)
        self.send_header('Content-Type', ctype)
        self.send_header('Cache-Control', 'no-store')
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if self.path.startswith('/api/'):
            if self.path.startswith('/api/state'):
                return self._send(200, state_payload())
            if self.path.startswith('/api/meta'):
                return self._send(200, META)
            if self.path.startswith('/api/ratings'):
                return self._send(200, {'board': 'tritium', 'rows': [], 'totals': {'players': 1, 'tritium': 100, 'fauna': 10}, 'bestiary': []})
            if self.path.startswith('/api/lore'):
                return self._send(200, {'discovered': 1, 'total': 1, 'entries': [{'title': 'Т', 'source': 'С', 'text': '...', 'locked': False}]})
            if self.path.startswith('/api/bestiary'):
                return self._send(200, {'mine': {}, 'global': {}})
            if self.path.startswith('/api/chat'):
                return self._send(200, {'messages': []})
            return self._send(404, {'error': 'no route'})
        self.serve_static()

    def do_POST(self):
        ln = int(self.headers.get('Content-Length') or 0)
        self.rfile.read(ln)
        if self.path.startswith('/api/login') or self.path.startswith('/api/register'):
            return self._send(200, {'ok': True, 'token': 'mock-token', 'login': 'tester'})
        if self.path.startswith('/api/dive/start'):
            global DIVE_START, DIVE_ACTIVE
            DIVE_START = time.time() * 1000
            DIVE_ACTIVE = True
            return self._send(200, {'ok': True, 'dive': dive_progress()})
        if self.path.startswith('/api/dive/recall'):
            DIVE_ACTIVE = False
            return self._send(200, {'result': {'diveId': 42, 'outcome': 'recall', 'target': 7, 'mode': 'dive', 'mined': 44, 'kept': 30, 'killsTotal': 2, 'kills': {}, 'lore': [], 'achievements': [], 'unlocked': [], 'salvageMult': 0.7}})
        return self._send(200, {'ok': True, 'achievements': []})

    def serve_static(self):
        rel = 'index.html' if self.path.split('?')[0] in ('/', '') else self.path.split('?')[0].lstrip('/')
        f = (FRONTEND / rel).resolve()
        if not str(f).startswith(str(FRONTEND)) or not f.is_file():
            return self._send(404, b'not found', 'text/plain')
        self._send(200, f.read_bytes(), MIME.get(f.suffix, 'application/octet-stream'))


if __name__ == '__main__':
    srv = ThreadingHTTPServer(('127.0.0.1', PORT), Handler)
    print(f'mock api + static on http://127.0.0.1:{PORT}')
    srv.serve_forever()
