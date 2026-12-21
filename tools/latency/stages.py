"""Detail de la chaine de rendu par workload : dl -> wl (traitement RT64) -> present -> affichage.
Usage : py tools/latency/stages.py <journal.csv> [t_debut_s t_fin_s]"""
import bisect, sys
path = sys.argv[1]
t_lo = float(sys.argv[2]) * 1e6 if len(sys.argv) > 2 else 0
t_hi = float(sys.argv[3]) * 1e6 if len(sys.argv) > 3 else 1e18
dl, wl, pr, sync, vi = {}, {}, {}, [], []
for line in open(path):
    p = line.rstrip().split(",")
    k, t = p[0], int(p[1])
    if k == "dl": dl[int(p[2])] = t
    elif k == "wl": wl[int(p[3])] = (int(p[2]), t)
    elif k == "pr": pr.setdefault(int(p[2]), []).append((t, int(p[3]), int(p[4]), int(p[5])))
    elif k == "sync": sync.append((int(p[2]), t))
    elif k == "vi": vi.append(t)
sync.sort(); spc = [s[0] for s in sync]
def disp(pc):
    i = bisect.bisect_left(spc, pc)
    return sync[i][1] if i < len(sync) else None
def st(v):
    v = sorted(v)
    return f"n={len(v)} med={v[len(v)//2]/1000:.1f} p10={v[len(v)//10]/1000:.1f} p90={v[int(len(v)*.9)]/1000:.1f} max={v[-1]/1000:.1f}" if v else "-"
a, b, c, d = [], [], [], []
for wid, (seq, twl) in wl.items():
    if seq not in dl or not (t_lo <= dl[seq] <= t_hi) or wid not in pr: continue
    p = pr[wid][0]
    a.append(twl - dl[seq]); b.append(p[0] - twl)
    x = disp(p[3])
    if x: c.append(x - p[0])
    # VI suivant la fin du workload
    i = bisect.bisect_left(vi, twl)
    if i < len(vi): d.append(vi[i] - twl)
print("dl->wl  ", st(a)); print("wl->pr  ", st(b)); print("pr->disp", st(c)); print("wl->VI suivant", st(d))
