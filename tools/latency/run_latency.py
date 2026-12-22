"""Mesure automatique de la latence d'entree (notes/input-latency.md).

Lance le jeu avec une manette virtuelle (TGO_TEST_PADS) et le journal de latence (TGO_LATENCY_LOG), attend le menu
principal, puis envoie des appuis a des instants aleatoires :
  menu   stick haut/bas dans le menu principal (le curseur du jeu donne l'image ou il reagit) ;
  race   course (Car Select, A, A), accelerateur (B) tenu, coups de volant gauche/droite.
  versus   comme race, mais en Versus a --players joueurs (1 a 4), tous accelerateur tenu, coups de volant du joueur 1.
Usage : py tools/latency/run_latency.py --label <nom> --scenario menu|race|versus [--players 4] [--presses 40] [--out <dossier>]
        [--env CLE=VALEUR ...] [-- <options du jeu>]
Sorties : <out>/<nom>.csv (evenements) et <out>/<nom>.log (sortie du jeu). Analyse : analyze_latency.py.
"""
import argparse
import os
import random
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
EXE = os.path.join(ROOT, "build", "bin", "TopGearOverdriveRecomp.exe")


class Game:
    def __init__(self, args, out_dir):
        self.pads = os.path.join(out_dir, args.label + ".pads")
        self.log_path = os.path.join(out_dir, args.label + ".log")
        open(self.pads, "w").close()
        env = dict(os.environ, TGO_TEST_PADS=self.pads, TGO_LATENCY_LOG=os.path.join(out_dir, args.label + ".csv"))
        for kv in args.env:
            k, v = kv.split("=", 1)
            env[k] = v
        game_args = args.game_args or []
        if "--fullscreen" not in game_args:
            game_args = ["--windowed"] + game_args
        cmd = [EXE, "--no-launcher", "--timing-log"] + game_args
        self.log = open(self.log_path, "w")
        self.proc = subprocess.Popen(cmd, cwd=ROOT, env=env, stdout=self.log, stderr=subprocess.STDOUT)
        self.log_pos = 0

    def cmd(self, line):
        with open(self.pads, "a") as f:
            f.write(line + "\n")

    def output_has(self, text):
        with open(self.log_path, "r", errors="replace") as f:
            return text in f.read()

    def wait_for(self, text, timeout):
        end = time.time() + timeout
        while time.time() < end:
            if self.output_has(text):
                return True
            if self.proc.poll() is not None:
                return False
            time.sleep(0.2)
        return False

    def tap(self, kind, name, value, hold=0.1):
        self.cmd(f"{kind} 1 {name} {value}")
        time.sleep(hold)
        self.cmd(f"{kind} 1 {name} 0")

    def stop(self):
        self.cmd("detach 1")
        time.sleep(0.5)
        # Fermeture propre : le jeu traite SDL_QUIT ; a defaut, arret force.
        subprocess.run(["taskkill", "/PID", str(self.proc.pid)], capture_output=True)
        try:
            self.proc.wait(15)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait()
        self.log.close()


def presses(game, count, kind, name, values, hold, gap, on_half=None):
    for i in range(count):
        game.tap(kind, name, values[i % len(values)], hold)
        time.sleep(random.uniform(*gap))
        if on_half is not None and i == count // 2:
            on_half()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--label", required=True)
    ap.add_argument("--scenario", choices=["menu", "race", "versus"], required=True)
    ap.add_argument("--presses", type=int, default=40)
    ap.add_argument("--players", type=int, choices=range(1, 5), default=2)
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "latency"))
    ap.add_argument("--env", action="append", default=[])
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("game_args", nargs=argparse.REMAINDER)
    args = ap.parse_args()
    if args.game_args and args.game_args[0] == "--":
        args.game_args = args.game_args[1:]
    random.seed(args.seed)
    os.makedirs(args.out, exist_ok=True)

    game = Game(args, args.out)
    try:
        time.sleep(2)
        game.cmd("attach")
        if not game.wait_for("[latence] scene 1", 90):
            print("menu principal non atteint", file=sys.stderr)
            return 1
        time.sleep(3)
        if args.scenario == "menu":
            # Bas puis haut : le curseur va et vient entre les deux premieres lignes.
            presses(game, args.presses, "axis", "ly", [32767, -32768], 0.12, (0.25, 0.5))
        elif args.scenario == "versus":
            for _ in range(args.players - 1):
                game.cmd("attach")
            time.sleep(1)
            game.tap("axis", "ly", 32767)                       # Versus
            time.sleep(1)
            game.tap("button", "a", 1)
            time.sleep(2)
            for _ in range(args.players - 1):                  # nombre de joueurs
                game.tap("axis", "ly", 32767)
                time.sleep(1)
            game.tap("button", "a", 1)
            time.sleep(2)
            game.tap("button", "a", 1)                          # nombre de tours
            time.sleep(3)
            for _ in range(30):                                 # voiture de chaque joueur, puis piste
                if game.output_has("[latence] scene 2"):
                    break
                for n in range(1, args.players + 1):
                    game.cmd(f"button {n} a 1")
                    time.sleep(0.1)
                    game.cmd(f"button {n} a 0")
                    time.sleep(1.2)
            if not game.wait_for("[latence] scene 2", 30):
                print("course non atteinte", file=sys.stderr)
                return 1
            time.sleep(9)
            for n in range(1, args.players + 1):
                game.cmd(f"button {n} b 1")
            time.sleep(2)
            presses(game, args.presses, "axis", "lx", [-32768, 32767], 0.15, (0.3, 0.55))
            for n in range(1, args.players + 1):
                game.cmd(f"button {n} b 0")
        else:
            for _ in range(40):
                if game.output_has("width=640"):
                    break
                game.tap("button", "a", 1)
                time.sleep(1)
            time.sleep(2)
            game.tap("button", "a", 1)
            time.sleep(3)
            game.tap("button", "a", 1)
            if not game.wait_for("[latence] scene 2", 60):
                print("course non atteinte", file=sys.stderr)
                return 1
            time.sleep(9)
            game.cmd("button 1 b 1")  # accelerateur (B N64)
            time.sleep(2)
            presses(game, args.presses, "axis", "lx", [-32768, 32767], 0.15, (0.3, 0.55))
            game.cmd("button 1 b 0")
        time.sleep(1)
    finally:
        game.stop()
    print(f"journal : {os.path.join(args.out, args.label + '.csv')}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
