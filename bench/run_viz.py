#!/usr/bin/env python3
"""Dodatak za run_benchmarks.py: S1/S2/S3, 5 ponavljanja, velicine 32,64 (default) ili 96 naknadno.
Svako pokretanje je kao pravo pokretanje za ParaView: --viz, 800 koraka, --export on
(S2 sa drvetom kao preprekom). Matrica i opcije su iste kao prije.

    python bench/run_custom.py --quick                   # brza provjera
    python bench/run_custom.py                           # faza 1: N=32 i 64
    python bench/run_custom.py --resume --sizes 96       # faza 2: dodatno N=96, isti CSV
    python bench/run_custom.py --sizes 32,64,96          # sve odjednom
    python bench/run_custom.py --dry-run                 # plan i broj pokretanja
    python bench/run_custom.py --rb                      # crno-crveni SOR umjesto Jacobija (izvan specifikacije)

Ostale opcije (--only, --max-threads, --allow-battery, --resume CSV...) rade kao u run_benchmarks.py.
"""
import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import run_benchmarks as rb

_original_build_matrix = rb.build_matrix

SIZES_ALL = (32, 64, 96)
DEFAULT_SIZES = (32, 64)

# Argumenti koji se dodaju svakom pokretanju fluid_serial (isto sto kucas za ParaView).
# Kasniji --steps pobjedjuje raniji, pa je 800 koraka cak i ako ih run_benchmarks vec zadaje.
EXPORT_DIR = str(Path(__file__).resolve().parent.parent / "output" / "bench_viz")
VIZ_ARGS = ["--viz", "--steps", "800", "--export", "on", "--export-dir", EXPORT_DIR]
S2_MESH_ARGS = ["--mesh", "builtin:tree", "--mesh-pos", "0.5,0.5,0.35", "--mesh-size", "0.5"]
RB_ARGS = ["--solver", "rb", "--omega", "1.8", "--K", "30"]   # ~ kvalitet Jacobija sa K = 80; kasniji --K pobjedjuje
SKIP_FLAGS = {"--info", "--list-impl", "--help", "-h"}
_injected = [0]


def _with_viz_args(cmd):
    """Dodaje ParaView argumente komandi fluid_serial (ne i --info/--list-impl)."""
    if not isinstance(cmd, (list, tuple)) or not cmd or "fluid_serial" not in str(cmd[0]):
        return cmd
    if SKIP_FLAGS & set(map(str, cmd)) or "--viz" in cmd:
        return cmd
    args = list(map(str, cmd))
    scenario = args[args.index("--scenario") + 1] if "--scenario" in args else (args[1] if len(args) > 1 else "")
    extra = VIZ_ARGS + (S2_MESH_ARGS if scenario.upper() in ("S2", "2") else [])
    if _injected[0] == 0:
        print("Dodatni argumenti za svako pokretanje:", " ".join(extra))
    _injected[0] += 1
    return args + extra


def custom_matrix(max_threads: int, sizes: tuple[int, ...]) -> dict[str, list]:
    m = _original_build_matrix(max_threads)
    serial, omp, gpu = rb.serial, rb.omp, rb.gpu
    m["E1"] = []                                    # E1 (dump za tacnost) nije za --viz pokretanja
    for e in ("E2", "E3", "E4", "E5"):
        m[e] = []
    for sc in ("S1", "S2", "S3"):
        for n in SIZES_ALL:
            m["E2"] += [serial(sc, n), omp(sc, n, max_threads), gpu(sc, n)]
    for n in (64, 96):
        m["E3"] += [serial("S1", n)] + [omp("S1", n, t) for t in rb.thread_counts(max_threads)]
    for n in SIZES_ALL:
        m["E4"] += [serial("S1", n), omp("S1", n, max_threads), gpu("S1", n)]
    for sc in ("S2", "S1"):
        for n in (64, 96):
            m["E5"] += [omp(sc, n, max_threads, "static"), omp(sc, n, max_threads, "dynamic")]
            m["E5"] += [gpu(sc, n, wg) for wg in rb.GPU_WORK_GROUPS]
    if "--quick" not in sys.argv:             # u quick modu sve postaje 32^3
        m = {e: [c for c in cfgs if c.n in sizes] for e, cfgs in m.items()}
    return m


def main() -> int:
    ap = argparse.ArgumentParser(add_help=False)
    ap.add_argument("--sizes", default=",".join(map(str, DEFAULT_SIZES)))
    ap.add_argument("--rb", action="store_true", help="crno-crveni SOR (omega 1.8, K 30) umjesto Jacobija")
    known, rest = ap.parse_known_args()
    if known.rb:
        VIZ_ARGS.extend(RB_ARGS)
        print("RB: mjerenje sa crno-crvenim SOR-om (izvan specifikacije); koristi drugi CSV nego za Jacobi.")
    sizes = tuple(int(s) for s in known.sizes.split(","))

    rb.build_matrix = lambda max_threads: custom_matrix(max_threads, sizes)
    rb.repetitions_for = lambda n: 5

    # run_benchmarks sam sklapa komandu; ParaView argumenti se dodaju tik prije pokretanja.
    real_run = rb.subprocess.run
    rb.subprocess.run = lambda cmd, *a, **kw: real_run(_with_viz_args(cmd), *a, **kw)

    sys.argv = [sys.argv[0]] + rest
    code = rb.main()
    if "--dry-run" not in rest and _injected[0] == 0:
        print("UPOZORENJE: nijedna komanda nije dobila --viz/--export argumente "
              "(run_benchmarks ne koristi subprocess.run?). Posalji run_benchmarks.py pa cu ih ugraditi direktno.")
    return code


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        print("\nPrekinuto. Zavrsena pokretanja su u CSV-u; nastavak: python bench/run_custom.py --resume")
        sys.exit(130)