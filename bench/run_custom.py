#!/usr/bin/env python3
"""Dodatak za run_benchmarks.py: S1/S2/S3, 5 ponavljanja, velicine 32,64 (default) ili 96 naknadno.

    python bench/run_custom.py --quick                   # brza provjera
    python bench/run_custom.py                           # faza 1: N=32 i 64 (+E1 dump na 64)
    python bench/run_custom.py --resume --sizes 96       # faza 2: dodatno N=96, isti CSV
    python bench/run_custom.py --sizes 32,64,96          # sve odjednom
    python bench/run_custom.py --dry-run                 # plan i broj pokretanja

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


def custom_matrix(max_threads: int, sizes: tuple[int, ...]) -> dict[str, list]:
    m = _original_build_matrix(max_threads)         # E1 ostaje isti (dump na 64)
    serial, omp, gpu = rb.serial, rb.omp, rb.gpu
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
    known, rest = ap.parse_known_args()
    sizes = tuple(int(s) for s in known.sizes.split(","))

    rb.build_matrix = lambda max_threads: custom_matrix(max_threads, sizes)
    rb.repetitions_for = lambda n: 5
    sys.argv = [sys.argv[0]] + rest
    return rb.main()


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        print("\nPrekinuto. Zavrsena pokretanja su u CSV-u; nastavak: python bench/run_custom.py --resume")
        sys.exit(130)