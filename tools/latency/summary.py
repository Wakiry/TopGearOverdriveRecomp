"""Tableau Markdown de plusieurs journaux (analyze_latency.py) : une ligne par fichier.
Usage : py tools/latency/summary.py <journal.csv> [...]
Course : seuls les coups de volant comptent (--only=x) ; menus : les mouvements du stick (--only=y).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from analyze_latency import analyze, stats  # noqa: E402


def cell(s):
    return "-" if s is None else f"{s['med']:.1f} / {s['p90']:.1f} / {s['max']:.1f}"


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    print("| Série | appuis | lecture | dl | present (1re) | affiché (1re) | affiché (complète) | lecture->affiché (1re) | dl->present (méd.) | dl->affiché (méd.) |")
    print("|---|---|---|---|---|---|---|---|---|---|")
    for path in sys.argv[1:]:
        name = os.path.splitext(os.path.basename(path))[0]
        out, rows = analyze(path, "x" if name.startswith(("race", "vs")) else "y")
        pp, pd = out["pipeline_dl_to_present"], out["pipeline_dl_to_display"]
        print(f"| {name} | {out['presses']} | {cell(out['rd'])} | {out['dl'] and round(out['dl']['med'], 1)} | {cell(out['pr0'])} | "
              f"{cell(out['disp0'])} | {cell(out['dispN'])} | {cell(stats([r['disp0'] - r['rd'] for r in rows if r.get('disp0') is not None]))} | {pp and round(pp['med'], 1)} | {pd and round(pd['med'], 1)} |")


if __name__ == "__main__":
    main()
