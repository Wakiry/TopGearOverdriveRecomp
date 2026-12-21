"""Regularite de l'affichage pendant la course (evenements pr et sync d'un journal TGO_LATENCY_LOG).
Affiche : presents/s, ecarts entre presents (mediane, p99, max), ecarts anormaux (> 1,5 x la periode visee) et
duree a l'ecran (statistiques DXGI, en rafraichissements) de chaque image affichee.
Usage : py tools/latency/smoothness.py <journal.csv> <images_par_seconde_visees>
"""
import sys


def main():
    path, target = sys.argv[1], float(sys.argv[2])
    pr, sync, race_start = [], [], None
    for line in open(path):
        p = line.rstrip().split(",")
        if p[0] == "pr":
            pr.append(int(p[1]))
        elif p[0] == "sync":
            sync.append((int(p[2]), int(p[3]), int(p[1])))
        elif p[0] == "scn" and p[2] == "2" and race_start is None:
            race_start = int(p[1])
    if race_start is None:
        print("pas de course")
        return
    lo = race_start + 15_000_000  # apres le depart et les premiers appuis
    pr = [t for t in pr if t >= lo]
    gaps = sorted(b - a for a, b in zip(pr, pr[1:]))
    period = 1e6 / target
    late = sum(1 for g in gaps if g > 1.5 * period)
    span = (pr[-1] - pr[0]) / 1e6
    print(f"{path}: {len(pr) / span:.1f} presents/s sur {span:.0f} s ; ecart med {gaps[len(gaps) // 2] / 1000:.1f} ms, "
          f"p99 {gaps[int(len(gaps) * 0.99)] / 1000:.1f}, max {gaps[-1] / 1000:.1f} ; ecarts > 1,5 periode : {late}")
    # Duree a l'ecran : refresh counts entre presents affiches successifs.
    s = sorted(x for x in sync if x[2] >= lo)
    held = {}
    for (pc0, rc0, _), (pc1, rc1, _) in zip(s, s[1:]):
        if pc1 == pc0 + 1:
            held[rc1 - rc0] = held.get(rc1 - rc0, 0) + 1
    print("   rafraichissements par image (statistiques DXGI) :", dict(sorted(held.items())))


if __name__ == "__main__":
    main()
