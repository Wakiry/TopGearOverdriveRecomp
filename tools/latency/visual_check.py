"""Controle visuel d'un mode de presentation (notes/input-latency.md) : captures de la seule fenetre du jeu
(window_capture.py) aux endroits sensibles. Planches dans build/latency/shots/<label>_<etape>.png.
Usage : py tools/latency/visual_check.py --label <nom> [--players 1|2] [--env CLE=VALEUR ...] [-- <options du jeu>]
Etapes (1 joueur) : menu, entree dans Car Select (640x480, transition masquee puis glissement), retour, demo,
depart de course, conduite (images intermediaires), vue arriere, cameras (retroviseur), pause.
2 joueurs : Car Select des deux joueurs, course a deux.
"""
import argparse
import os
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
EXE = os.path.join(ROOT, "build", "bin", "TopGearOverdriveRecomp.exe")
OUT = os.path.join(ROOT, "build", "latency")
CAPTURE = os.path.join(ROOT, "tools", "latency", "window_capture.py")


class Run:
    def __init__(self, label, env_list, game_args):
        self.label = label
        self.pads = os.path.join(OUT, label + ".pads")
        self.log_path = os.path.join(OUT, label + ".log")
        os.makedirs(os.path.join(OUT, "shots"), exist_ok=True)
        open(self.pads, "w").close()
        env = dict(os.environ, TGO_TEST_PADS=self.pads, TGO_LATENCY_LOG=os.path.join(OUT, label + ".csv"))
        for kv in env_list:
            k, v = kv.split("=", 1)
            env[k] = v
        self.log = open(self.log_path, "w")
        self.proc = subprocess.Popen([EXE, "--no-launcher", "--windowed", "--timing-log"] + game_args, cwd=ROOT, env=env,
                                     stdout=self.log, stderr=subprocess.STDOUT)

    def cmd(self, line):
        with open(self.pads, "a") as f:
            f.write(line + "\n")

    def tap(self, button, pad=1):
        self.cmd(f"button {pad} {button} 1")
        time.sleep(0.12)
        self.cmd(f"button {pad} {button} 0")
        time.sleep(0.05)

    def until(self, text, timeout):
        end = time.time() + timeout
        while time.time() < end:
            with open(self.log_path, errors="replace") as f:
                if text in f.read():
                    return True
            time.sleep(0.2)
        raise RuntimeError("non atteint : " + text)

    def shot(self, name, count=1, gap=0.1):
        path = os.path.join(OUT, "shots", f"{self.label}_{name}.png")
        args = ["py", CAPTURE, path] + ([str(count), str(gap), "--sheet"] if count > 1 else [])
        subprocess.run(args, capture_output=True)

    def stop(self):
        subprocess.run(["taskkill", "/PID", str(self.proc.pid)], capture_output=True)
        try:
            self.proc.wait(15)
        except subprocess.TimeoutExpired:
            self.proc.kill()
        self.log.close()


def to_menu(r, pads):
    time.sleep(2)
    for _ in range(pads):
        r.cmd("attach")
    time.sleep(3)
    r.tap("start")
    time.sleep(2)
    r.tap("start")
    r.until("[latence] scene 1", 90)
    time.sleep(2)


def one_player(r):
    r.shot("menu")
    r.tap("a")                      # Championship
    time.sleep(1)
    r.tap("a")                      # 1 Player -> Car Select
    r.shot("carselect_in", 16, 0.1)
    time.sleep(1)
    r.tap("b")
    r.shot("back", 16, 0.1)
    time.sleep(2)
    r.tap("b")
    time.sleep(6)
    r.shot("demo", 24, 0.3)
    r.tap("start")
    time.sleep(4)
    r.tap("a")
    time.sleep(1.5)
    r.tap("a")
    time.sleep(4)
    r.tap("a")
    time.sleep(3)
    r.tap("a")
    r.until("[latence] scene 2", 40)
    r.shot("race_start", 12, 0.3)
    time.sleep(4)
    r.cmd("button 1 b 1")           # accelerateur
    time.sleep(4)
    r.cmd("axis 1 lx -20000")
    r.shot("driving", 8, 0.03)      # images rapprochees : images intermediaires
    r.cmd("axis 1 lx 0")
    r.cmd("axis 1 ry 32767")        # vue arriere (C bas) maintenue
    time.sleep(0.5)
    r.shot("rear", 4, 0.1)
    r.cmd("axis 1 ry 0")
    time.sleep(0.5)
    for i in range(3):              # cameras (C haut) : l'une montre le retroviseur
        r.cmd("axis 1 ry -32767")
        time.sleep(0.2)
        r.cmd("axis 1 ry 0")
        time.sleep(1)
        r.shot(f"camera{i}")
    r.tap("start")
    time.sleep(1)
    r.shot("pause", 4, 0.1)
    r.tap("start")
    time.sleep(1)
    r.cmd("button 1 b 0")


def two_players(r):
    r.tap("a")                      # Championship
    time.sleep(1)
    r.cmd("axis 1 ly 32767")        # 2 Players
    time.sleep(0.15)
    r.cmd("axis 1 ly 0")
    time.sleep(0.5)
    r.tap("a")
    r.shot("carselect_in", 16, 0.1)
    time.sleep(1)
    for _ in range(4):
        r.tap("a", 1)
        time.sleep(2)
        r.tap("a", 2)
        time.sleep(2)
        r.shot("select")
    r.until("[latence] scene 2", 40)
    r.shot("race_start", 12, 0.3)
    time.sleep(4)
    r.cmd("button 1 b 1")
    r.cmd("button 2 b 1")
    time.sleep(5)
    r.shot("driving", 8, 0.03)
    r.tap("start")
    time.sleep(1)
    r.shot("pause")
    r.tap("start")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--label", required=True)
    ap.add_argument("--players", type=int, default=1)
    ap.add_argument("--env", action="append", default=[])
    ap.add_argument("game_args", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    game_args = a.game_args[1:] if a.game_args[:1] == ["--"] else a.game_args
    r = Run(a.label, a.env, game_args)
    try:
        to_menu(r, a.players)
        (one_player if a.players == 1 else two_players)(r)
        time.sleep(1)
    finally:
        r.stop()
    return 0


if __name__ == "__main__":
    sys.exit(main())
