"""Extrait les textures de tout le jeu (version EU) sans y jouer, pour make_pack.py.

py tools/textures/extract_all.py <dump> [--exe <TopGearOverdriveRecomp.exe>] [--rom <rom.z64>] [--jobs 6] [--only <taches>]

Le jeu est lance plusieurs fois avec --dump-textures. Ce script ecrit dans la memoire du jeu lance (jamais dans la
ROM) pour imposer a la demo automatique chaque combinaison piste/meteo, puis visite les menus, les courses du joueur,
les resultats, la boutique, la victoire et le generique. Windows seulement, Python seul (aucun module a installer).
Les images produites derivent de la ROM : ne pas les publier ni les committer.
"""
import argparse
import ctypes
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from ctypes import wintypes
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# Adresses EU (decomp/versions/eu).
CODE_VRAM, CODE_ROM = 0x80000450, 0x1050
SEASONS = 0x80055194            # {courses*, nombre} x 6
RACE_SIZE, RACES_PER_SEASON = 28, 8
FIRST_RACE = 0x80054DF4         # saison 1, course 1 : celle que propose une nouvelle partie
LAST_SEASON_RACE = 0x800550B0   # saison 6, course 1 : detournee pour la demo
DEMO_TABLE = 0x80054D84         # 3 x {saison, course, voiture, -, duree (float)}
LOGO_PHASE, LOGO_COUNTER = 0x80053980, 0x80053984
MENU_IDLE = 0x800E9EAC          # float, demo a 300
SCENE, SCENE_STARTING, GAME_MODE = 0x80118524, 0x800EA7B4, 0x800FC950
SCENE_TIMER = 0x80118490
LAP, LAP_COUNT = 0x800F5934, 0x80118E20
SEASON, SEASON_RESULTS = 0x80100894, 0x80102A69
VIDEO_WIDTH, VIDEO_HEIGHT = 0x80118494, 0x8011DCD8
SCENE_LOGOS, SCENE_MENU, SCENE_RACE, MODE_DEMO = 0, 1, 2, 3

CARS = 15
MAX_DEMO_SECONDS = 330
DUMP_NAME = re.compile(r"^([0-9a-f]{16}\.v\d+)\.png$")
KEYS = {"start": (0x0D, 0x1C, 0), "a": (0x58, 0x2D, 0), "b": (0x43, 0x2E, 0), "z": (0x5A, 0x2C, 0),
        "down": (0x28, 0x50, 1), "right": (0x27, 0x4D, 1)}

user32, kernel32 = ctypes.windll.user32, ctypes.windll.kernel32
user32.PostMessageW.argtypes = [wintypes.HWND, ctypes.c_uint, ctypes.c_size_t, ctypes.c_ssize_t]
kernel32.VirtualQueryEx.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t]
kernel32.VirtualQueryEx.restype = ctypes.c_size_t
for function in (kernel32.ReadProcessMemory, kernel32.WriteProcessMemory):
    function.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p]


class MemoryInfo(ctypes.Structure):
    _fields_ = [("base", ctypes.c_ulonglong), ("allocation", ctypes.c_ulonglong), ("protection", wintypes.DWORD),
                ("pad", wintypes.DWORD), ("size", ctypes.c_ulonglong), ("state", wintypes.DWORD),
                ("protect", wintypes.DWORD), ("type", wintypes.DWORD), ("pad2", wintypes.DWORD)]


class Game:
    """Une instance du jeu : touches envoyees a sa fenetre, lecture et ecriture de sa RDRAM."""

    def __init__(self, exe, rom, dump):
        self.userdata = tempfile.mkdtemp(prefix="tgo_extract_")
        command = [str(exe), str(rom), "--no-dialogs", "--userdata", self.userdata, "--resolution", "original",
                   "--msaa", "off", "--texture-pack", "off", "--dump-textures", str(dump)]
        self.process = subprocess.Popen(command, cwd=exe.parent, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                        env={**os.environ, "SDL_AUDIODRIVER": "dummy"})
        self.handle, self.window, self.rdram = int(self.process._handle), None, None

    def __enter__(self):
        try:
            self.wait(lambda: self.find_window() and self.find_rdram(), 60, "demarrage du jeu")
            self.wait(self.skip_logos, 60, "logos")
        except RuntimeError:
            self.__exit__()
            raise
        return self

    def skip_logos(self):
        """Place le jeu dans la derniere phase des logos, presque finie. Le jeu ecrit les memes variables : on recommence
        tant que l'etat n'est pas le bon (la phase se termine quand le compteur vaut exactement 0x258)."""
        if self.word(SCENE) != SCENE_LOGOS:
            return True
        if self.byte(LOGO_PHASE) != 2 or not 0x240 <= self.word(LOGO_COUNTER) <= 0x258:
            self.write_word(LOGO_COUNTER, 0x240)
            self.write(LOGO_PHASE, b"\x02")
        return False

    def __exit__(self, *_):
        if self.process.poll() is None and self.window:
            user32.PostMessageW(self.window, 0x10, 0, 0)
        try:
            self.process.wait(15)
        except subprocess.TimeoutExpired:
            self.process.terminate()
            self.process.wait()
        shutil.rmtree(self.userdata, ignore_errors=True)   # dossier temporaire cree ci-dessus

    def sleep(self, seconds):
        time.sleep(seconds)
        if self.process.poll() is not None:
            raise RuntimeError(f"le jeu s'est arrete (code {self.process.returncode})")

    def wait(self, condition, seconds, what):
        end = time.time() + seconds
        while not condition():
            if time.time() > end:
                raise RuntimeError("delai depasse : " + what)
            self.sleep(0.1)

    def find_window(self):
        @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
        def visit(window, _):
            pid, title = wintypes.DWORD(), ctypes.create_unicode_buffer(200)
            user32.GetWindowThreadProcessId(window, ctypes.byref(pid))
            user32.GetWindowTextW(window, title, 200)
            if pid.value == self.process.pid and "overdrive" in title.value.lower():
                self.window = window
            return True
        user32.EnumWindows(visit, 0)
        return self.window

    def raw(self, address, size):
        data = ctypes.create_string_buffer(size)
        return data.raw if kernel32.ReadProcessMemory(self.handle, address, data, size, None) else None

    def find_rdram(self):
        address, info = 0, MemoryInfo()
        while kernel32.VirtualQueryEx(self.handle, address, ctypes.byref(info), ctypes.sizeof(info)):
            if info.state == 0x1000 and info.size >= 0x800000:
                # Tables connues du jeu, une fois copiees en memoire.
                pointer = self.raw(info.base + SEASONS - 0x80000000, 4)
                if pointer and struct.unpack("<I", pointer)[0] == FIRST_RACE:
                    self.rdram = info.base
                    return True
            address = info.base + info.size
        return False

    def word(self, address):
        data = self.raw(self.rdram + address - 0x80000000, 4)
        if data is None:
            raise RuntimeError("memoire du jeu illisible")
        return struct.unpack("<I", data)[0]

    def byte(self, address):
        return self.word(address & ~3) >> (24 - 8 * (address & 3)) & 0xFF

    def real(self, address):
        return struct.unpack(">f", struct.pack(">I", self.word(address)))[0]

    def write(self, address, data):
        for i, value in enumerate(data):   # mots de 32 bits inverses par rapport a la console
            kernel32.WriteProcessMemory(self.handle, self.rdram + (address + i - 0x80000000 ^ 3), bytes([value]), 1, None)

    def write_word(self, address, value):
        kernel32.WriteProcessMemory(self.handle, self.rdram + address - 0x80000000, struct.pack("<I", value), 4, None)

    def key(self, name, pressed):
        code, scan, extended = KEYS[name]
        user32.PostMessageW(self.window, 0x100 if pressed else 0x101, code,
                            1 | scan << 16 | extended << 24 | (0 if pressed else 0xC0000000))

    def press(self, names, delay=1.3):
        for name in names.split():
            self.key(name, True)
            time.sleep(0.08)
            self.key(name, False)
            self.sleep(delay)

    def go_to_car_select(self):
        self.sleep(2)
        for _ in range(40):
            if self.word(VIDEO_WIDTH) == 640 and self.word(VIDEO_HEIGHT) == 480:
                return self.sleep(2)
            self.press("a", 1)
        raise RuntimeError("Car Select non atteint")


def read_races(rom):
    """Combinaisons distinctes (piste, musique, moment, meteo, miroir) des six saisons."""
    def at(address, size):
        offset = address - CODE_VRAM + CODE_ROM
        return rom[offset:offset + size]
    races = {}
    for season in range(6):
        table = struct.unpack(">I", at(SEASONS + 8 * season, 4))[0]
        for i in range(RACES_PER_SEASON):
            race = at(table + RACE_SIZE * i, RACE_SIZE)
            races.setdefault(race[8:13], race)
    return [races[key] for key in sorted(races)]


def demo(game, race, car):
    """La demo roule seule : un tour lance puis un tour complet, avec 5 autres modeles de voitures."""
    race = bytes([(15, 10, 5)[car % 3]]) + race[1:]
    game.write(LAST_SEASON_RACE, race)
    for i in range(3):
        game.write(DEMO_TABLE + 8 * i, bytes([5, 0, car]))
        game.write(DEMO_TABLE + 8 * i + 4, struct.pack(">f", 1e6))
    game.wait(lambda: game.word(SCENE) == SCENE_MENU, 30, "menu")
    game.sleep(1)
    game.write(MENU_IDLE, struct.pack(">f", 290.0))

    def running():
        return game.word(SCENE) == SCENE_RACE and game.byte(GAME_MODE) == MODE_DEMO and not game.word(SCENE_STARTING)
    game.wait(running, 30, "demo")
    start = time.time()
    while running() and time.time() - start < MAX_DEMO_SECONDS:
        if time.time() - start > 30 and 2 <= game.byte(LAP) < 200:
            return
        game.sleep(0.1)


def track_previews(game, races):
    game.go_to_car_select()
    for race in races:
        game.write(FIRST_RACE, race)
        game.press("a", 4)
        game.press("b", 2.5)


def player_race(game, race, season=None):
    """Affichage du joueur, pause, arrivee, puis boutique ou fin de saison (season)."""
    game.go_to_car_select()
    game.write(FIRST_RACE, race)
    game.press("a", 3)
    game.press("a", 1)
    game.wait(lambda: game.word(SCENE) == SCENE_RACE and not game.word(SCENE_STARTING), 40, "course")
    game.key("a", True)
    game.sleep(24)
    game.key("a", False)
    game.press("start a", 1.5)
    if season is not None:
        game.write(SEASON, bytes([season]))
        game.write(SEASON_RESULTS, b"\x01" * 12)
    game.write(LAP, bytes([game.byte(LAP_COUNT)]))
    game.sleep(18)
    game.press("a " * 8, 4 if season is not None else 2)


def menus(game, _):
    game.sleep(2)
    game.press("down down a down a down right right right b a down down a down a b")


def controller(game, _):
    game.sleep(2)
    game.press("down down a a" + " down a a" * 6)


def credits(game, _):
    game.sleep(2)
    game.press("down down down a")
    game.sleep(90)


def colors(game, _):
    game.go_to_car_select()
    game.key("z", True)
    game.sleep(2)
    game.key("z", False)
    game.press("right", 4)


def main():
    parser = argparse.ArgumentParser(description="Extraction des textures de tout le jeu (EU)")
    parser.add_argument("dump", type=Path)
    parser.add_argument("--exe", type=Path, default=ROOT / "build/bin/TopGearOverdriveRecomp.exe")
    parser.add_argument("--rom", type=Path, default=ROOT / "baserom/Top Gear Overdrive (Europe).z64")
    parser.add_argument("--jobs", type=int, default=6, help="instances du jeu en parallele")
    parser.add_argument("--only", help="noms de taches separes par des virgules (sinon toutes)")
    args = parser.parse_args()
    races = read_races(args.rom.read_bytes())

    tasks = {"menus": (menus, None), "manette": (controller, None), "generique": (credits, None),
             "couleurs": (colors, None), "apercus": (track_previews, races)}
    for i, race in enumerate(races):
        tasks[f"demo{i}"] = (lambda g, r, car=i % CARS: demo(g, r, car), race)
    for track in sorted({race[8] for race in races}):
        tasks[f"course{track}"] = (player_race, next(r for r in races if r[8] == track))
    tasks["victoire"] = (lambda g, r: player_race(g, r, 0), races[0])
    tasks["fin"] = (lambda g, r: player_race(g, r, 5), races[0])
    if args.only:
        unknown = set(args.only.split(",")) - set(tasks)
        if unknown:
            sys.exit("Taches inconnues : " + ", ".join(sorted(unknown)) + "\nConnues : " + ", ".join(tasks))
        tasks = {name: tasks[name] for name in args.only.split(",")}

    args.dump.mkdir(parents=True, exist_ok=True)
    parts = args.dump.resolve() / "parts"   # un dossier par instance : pas d'ecriture simultanee d'un meme fichier

    def run(name):
        action, argument = tasks[name]
        folder, start = parts / name, time.time()
        folder.mkdir(parents=True, exist_ok=True)
        try:
            with Game(args.exe.resolve(), args.rom.resolve(), folder) as game:
                action(game, argument)
        except (RuntimeError, OSError) as error:
            return name, str(error), 0
        added = 0
        for path in folder.iterdir():
            match = DUMP_NAME.match(path.name)
            if not match or (args.dump / path.name).exists():
                continue
            try:
                for extra in (".tile.json", ".tmem"):
                    os.link(folder / (match[1] + extra), args.dump / (match[1] + extra))
                os.link(path, args.dump / path.name)
                added += 1
            except FileExistsError:
                pass
        return name, f"{time.time() - start:.0f} s", added

    failed = []
    with ThreadPoolExecutor(args.jobs) as pool:
        for name, status, added in pool.map(run, tasks):
            print(f"{name:12} {status:8} {added} images nouvelles", flush=True)
            if not status.endswith(" s"):
                failed.append(name)
    if failed:
        sys.exit("Taches en echec, a relancer avec --only " + ",".join(failed))


if __name__ == "__main__":
    main()
