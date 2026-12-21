"""Course : image du jeu ou la voiture reagit a un coup de volant (rotation de la camera du joueur 1, evenements cam).
Pour chaque appui : premiere display list apres la lecture (k0), puis premiere ou la vitesse de rotation de la camera
s'ecarte de celle d'avant l'appui. Affiche la repartition du decalage (en images du jeu).
Usage : py tools/latency/race_reaction.py <journal.csv> [seuil_rad=0.002]
"""
import bisect
import math
import sys


def main():
    path = sys.argv[1]
    thr = float(sys.argv[2]) if len(sys.argv) > 2 else 0.002
    ins, rds, dls, cams = [], [], [], {}
    for line in open(path):
        p = line.rstrip().split(",")
        v = [int(x) for x in p[1:]]
        if p[0] == "in":
            ins.append(v)
        elif p[0] == "rd":
            rds.append(v)
        elif p[0] == "dl":
            dls.append((v[0], v[1]))
        elif p[0] == "cam":
            cams[v[1]] = v[2] / 1e6
    dl_t = [d[0] for d in dls]
    rd_t = [r[0] for r in rds]
    hist = {}
    prev_x = 0
    for e in ins:
        t0, x = e[0], e[2]
        pressed = prev_x == 0 and x != 0
        prev_x = x
        if not pressed:
            continue
        i = bisect.bisect_left(rd_t, t0)
        while i < len(rds) and rds[i][2] != x:
            i += 1
        if i >= len(rds):
            continue
        k = bisect.bisect_left(dl_t, rds[i][0])
        if k < 2 or k + 6 >= len(dls):
            continue
        seq0 = dls[k][1]

        def rate(s):
            if s not in cams or s - 1 not in cams:
                return None
            d = cams[s] - cams[s - 1]
            return (d + math.pi) % (2 * math.pi) - math.pi

        base = rate(seq0 - 1)
        if base is None:
            continue
        found = None
        for off in range(0, 6):
            r = rate(seq0 + off)
            if r is not None and abs(r - base) > thr:
                found = off
                break
        hist[found] = hist.get(found, 0) + 1
    print("decalage (images du jeu apres la 1re display list suivant la lecture) : nombre d'appuis")
    for k in sorted(hist, key=lambda v: (v is None, v)):
        print(f"  {k}: {hist[k]}")


if __name__ == "__main__":
    main()
