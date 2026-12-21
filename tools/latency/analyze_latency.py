"""Analyse d'un journal TGO_LATENCY_LOG (src/latency_probe.hpp, notes/input-latency.md).

Pour chaque appui (entree qui passe au repos -> active) :
  t0      entree vue par l'hote (update_gfx)
  rd      premiere lecture de cette valeur par le jeu
  logic   (menus) le jeu change la selection (hook du curseur)
  dl      display list ou la reaction est dessinee : en menu, la premiere ou le curseur a bouge ; en course, la premiere
          recue apres la lecture (borne basse : le jeu peut reagir une image plus tard)
  pr0     premier present() de RT64 montrant ce workload (premiere image intermediaire si interpolation)
  prN     present() de l'image complete (derniere image intermediaire)
  disp0   affichage a l'ecran de pr0 (statistiques DXGI) ; dispN idem pour prN
Usage : py tools/latency/analyze_latency.py <journal.csv> [...] [--only=x|y|buttons] [--json]
"""
import bisect
import json
import sys


def load(path):
    ev = {}
    with open(path) as f:
        for line in f:
            p = line.rstrip().split(",")
            if len(p) < 2:
                continue
            ev.setdefault(p[0], []).append([int(x) for x in p[1:]])
    return ev


def first_after(times, t):
    i = bisect.bisect_left(times, t)
    return i if i < len(times) else None


def stats(values):
    v = sorted(x for x in values if x is not None)
    if not v:
        return None
    pick = lambda q: v[min(len(v) - 1, int(q * len(v)))]
    return {"n": len(v), "med": v[len(v) // 2] / 1000, "p90": pick(0.9) / 1000, "max": v[-1] / 1000,
            "min": v[0] / 1000, "mean": sum(v) / len(v) / 1000}


def analyze(path, only=None):
    ev = load(path)
    ins = ev.get("in", [])
    rds = ev.get("rd", [])
    rd_t = [r[0] for r in rds]
    dls = ev.get("dl", [])
    dl_t = [d[0] for d in dls]
    wl = {w[1]: (w[0], w[2]) for w in ev.get("wl", [])}  # seq -> (t, workload)
    curs = [c[0] for c in ev.get("cur", [])]
    cmvs = ev.get("cmv", [])
    cmv_t = [c[0] for c in cmvs]
    prs = ev.get("pr", [])  # t, wid, i, n, present_count
    syncs = sorted((s[1], s[0]) for s in ev.get("sync", []))  # (present_count, t_display)
    sync_pc = [s[0] for s in syncs]
    vis = ev.get("vi", [])
    scenes = ev.get("scn", [])
    loop = ev.get("loop", [])

    def display_time(pc):
        if not pc:
            return None
        i = bisect.bisect_left(sync_pc, pc)
        return syncs[i][1] if i < len(syncs) else None

    def first_present(wid, full):
        for p in prs:
            if p[1] >= wid and (not full or p[2] == p[3] - 1):
                return p
        return None

    # Index des presents par workload pour accelerer la recherche.
    prs.sort(key=lambda p: p[0])

    rows = []
    prev = (0, 0, 0)
    for e in ins:
        t0, b, x, y = e[0], e[1], e[2], e[3] if len(e) > 3 else 0
        state = (b, x, y)
        pressed_b = (b & ~prev[0]) != 0
        pressed_x = prev[1] == 0 and x != 0
        pressed_y = prev[2] == 0 and y != 0
        prev = state
        pressed = {"buttons": pressed_b, "x": pressed_x, "y": pressed_y}.get(only, pressed_b or pressed_x or pressed_y)
        if not pressed:
            continue
        # Premiere lecture de la nouvelle valeur.
        i = first_after(rd_t, t0)
        while i is not None and i < len(rds) and tuple(rds[i][1:4]) != state:
            i += 1
        if i is None or i >= len(rds) or rds[i][0] - t0 > 500000:
            continue
        t_rd = rds[i][0]
        row = {"t0": t0, "rd": t_rd - t0}
        # Reaction du jeu en menu.
        seq = None
        j = first_after(curs, t_rd)
        if j is not None and curs[j] - t_rd < 150000:
            row["logic"] = curs[j] - t0
            k = first_after(cmv_t, curs[j])
            if k is not None and cmv_t[k] - curs[j] < 150000:
                seq = cmvs[k][1]
                row["react"] = "cursor"
        if seq is None:
            k = first_after(dl_t, t_rd)
            if k is None:
                continue
            seq = dls[k][1]
            row["react"] = "next_dl"
        k = bisect.bisect_left(dl_t, t_rd)
        # Numero de la display list de reaction par rapport a la premiere apres la lecture.
        row["dl_offset"] = seq - dls[k][1] if k < len(dls) else None
        t_dl = next((d[0] for d in dls[max(0, k - 2):] if d[1] == seq), None)
        if seq not in wl or t_dl is None:
            continue
        t_wl, wid = wl[seq]
        row["dl"] = t_dl - t0
        row["wl"] = t_wl - t0
        p0 = first_present(wid, False)
        pn = first_present(wid, True)
        if p0 is None:
            continue
        row["pr0"] = p0[0] - t0
        row["frames"] = p0[3]
        row["pr0_wid_delta"] = p0[1] - wid
        d0 = display_time(p0[4])
        row["disp0"] = d0 - t0 if d0 is not None else None
        if pn is not None:
            row["prN"] = pn[0] - t0
            dn = display_time(pn[4])
            row["dispN"] = dn - t0 if dn is not None else None
        rows.append(row)

    # Chaine de rendu de toutes les images (independante des appuis) : reception de la display list -> affichage.
    dl_by_seq = {d[1]: d[0] for d in dls}
    pipe_pr, pipe_disp = [], []
    by_wid = {}
    for p in prs:
        by_wid.setdefault(p[1], p)
    for seq, (t_wl, wid) in wl.items():
        p = by_wid.get(wid)
        if p is None or seq not in dl_by_seq:
            continue
        pipe_pr.append(p[0] - dl_by_seq[seq])
        d = display_time(p[4])
        if d is not None:
            pipe_disp.append(d - dl_by_seq[seq])

    # Cadences.
    def rate(ts):
        if len(ts) < 2:
            return None
        span = (ts[-1] - ts[0]) / 1e6
        return (len(ts) - 1) / span if span > 0 else None

    window = (rows[0]["t0"], rows[-1]["t0"]) if rows else (0, 0)
    inwin = lambda ts: [t for t in ts if window[0] <= t <= window[1]]
    rd_rate = rate(inwin(rd_t))
    dl_rate = rate(inwin(dl_t))
    pr_rate = rate(inwin([p[0] for p in prs]))
    vi_rate = rate(inwin([v[0] for v in vis]))
    synced = sum(1 for p in prs if window[0] <= p[0] <= window[1] and display_time(p[4]) is not None)

    keys = ["rd", "logic", "dl", "wl", "pr0", "disp0", "prN", "dispN"]
    out = {"file": path, "presses": len(rows), "reaction": {r: sum(1 for x in rows if x.get("react") == r) for r in ("cursor", "next_dl")},
           "rates": {"rd": rd_rate, "dl": dl_rate, "present": pr_rate, "vi": vi_rate},
           "dl_offset": stats([x.get("dl_offset", 0) * 1000 for x in rows if x.get("dl_offset") is not None]),
           "frames_per_workload": stats([x.get("frames", 1) * 1000 for x in rows]),
           "pipeline_dl_to_present": stats(pipe_pr), "pipeline_dl_to_display": stats(pipe_disp),
           "loop": loop[-1][1:] if loop else None,
           "scenes": scenes}
    for k in keys:
        out[k] = stats([x.get(k) for x in rows])
    return out, rows


def fmt(s):
    return "-" if s is None else f"{s['med']:6.1f} {s['p90']:6.1f} {s['max']:6.1f}"


def main():
    paths = [a for a in sys.argv[1:] if not a.startswith("--")]
    as_json = "--json" in sys.argv
    only = next((a.split("=", 1)[1] for a in sys.argv if a.startswith("--only=")), None)
    for path in paths:
        out, rows = analyze(path, only)
        if as_json:
            print(json.dumps(out))
            continue
        r = out["rates"]
        print(f"== {path} : {out['presses']} appuis ({out['reaction']}), cadences/s lecture {r['rd'] and round(r['rd'],1)} "
              f"dl {r['dl'] and round(r['dl'],1)} present {r['pr_rate'] if 'pr_rate' in r else r['present'] and round(r['present'],1)} "
              f"vi {r['vi'] and round(r['vi'],1)}")
        print("   etape (ms depuis l'appui)   mediane    p90    max")
        for k in ["rd", "logic", "dl", "wl", "pr0", "disp0", "prN", "dispN"]:
            print(f"   {k:26s} {fmt(out[k])}")
        print(f"   chaine dl->present          {fmt(out['pipeline_dl_to_present'])}")
        print(f"   chaine dl->affichage        {fmt(out['pipeline_dl_to_display'])}")
        if out["dl_offset"]:
            print(f"   decalage dl reaction (images) med {out['dl_offset']['med']:.0f} max {out['dl_offset']['max']:.0f}")
        print(f"   images par workload med {out['frames_per_workload'] and out['frames_per_workload']['med']}")


if __name__ == "__main__":
    main()
