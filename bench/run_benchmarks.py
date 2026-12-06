#!/usr/bin/env python3
"""Pokrece mjerenja E1-E5 (tabela 13 specifikacije) i dodaje rezultate u CSV.

    python bench/run_benchmarks.py              # puna matrica (traje satima; moze preko noci)
    python bench/run_benchmarks.py --quick      # brza provjera na 32^3, malo koraka
    python bench/run_benchmarks.py --resume     # nastavi zadnji prekinuti CSV za ovu masinu
    python bench/run_benchmarks.py --dry-run    # samo ispisi sta bi se pokrenulo
    python bench/run_benchmarks.py --rb --viz   # crveno-crni pritisak + vizualizacijska advekcija (vidi dolje)

Bez --rb i --viz mjeri se konfiguracija iz specifikacije: Jacobi (K = 80) i semi-Lagrange advekcija.
  --rb   crveno-crni Gauss-Seidel/SOR umjesto Jacobija: --solver rb --omega 1.8 --K 30 (v2)
  --viz  podesavanja kao za vizualizaciju: MacCormack za dim, vorticity confinement, Gaussov izvor
Jedan CSV sadrzi jednu konfiguraciju (kolone rjesavac i viz); --resume nastavlja samo redove iste konfiguracije.

Rezultati: bench/results/<masina>/<datum>.csv (+ machine.json, logs/, dumps/).
Postojeci fajlovi se nikad ne prepisuju: novo pokretanje istog dana pise u <datum>_2.csv itd.,
a svaki red upisuje sam program (fluid_serial --out) odmah po zavrsetku pokretanja, pa prekid
(Ctrl+C, nestanak struje) gubi najvise jedno pokretanje.

Implementacije koje program jos nema (fluid_serial --list-impl) se preskacu uz poruku, pa ista
skripta radi i kad se dodaju OpenMP i GPU verzija.
"""
from __future__ import annotations

import argparse
import csv
import datetime as dt
import json
import os
import platform
import re
import statistics
import subprocess
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
EXE_NAME = "fluid_serial.exe" if os.name == "nt" else "fluid_serial"
DEFAULT_EXE = ROOT / "implementacija" / "build" / "Release" / EXE_NAME
RESULTS_ROOT = ROOT / "bench" / "results"

EXIT_INVALID_VALUES = 2
EXIT_IMPL_MISSING = 3

STEPS = 200
WARMUP_STEPS = 10
E1_DUMP_STEPS = (1, 10, 200)
DEFAULT_WG = "8x8x4"
RB_ARGS = ["--solver", "rb", "--omega", "1.8", "--K", "30"]
GPU_WORK_GROUPS = ("4x4x4", "8x8x4", "8x8x8")


def repetitions_for(n: int) -> int:
    return 5 if n <= 64 else 3


@dataclass(frozen=True)
class Config:
    impl: str
    scenario: str
    n: int
    threads: str = "-"
    schedule: str = "-"
    wg: str = "-"
    dump: bool = False

    def label(self) -> str:
        parts = [self.impl, self.scenario, f"N{self.n}"]
        if self.threads not in ("-", "1") or self.impl == "omp":
            parts.append(f"t{self.threads}")
        if self.schedule != "-":
            parts.append(self.schedule)
        if self.wg != "-":
            parts.append(f"wg{self.wg}")
        if self.dump:
            parts.append("dump")
        return "_".join(parts)


@dataclass
class Job:
    config: Config
    experiments: set[str] = field(default_factory=set)

    def tag(self, quick: bool) -> str:
        tag = "+".join(sorted(self.experiments))
        return f"quick+{tag}" if quick else tag


def thread_counts(max_threads: int) -> list[int]:
    counts, t = [], 1
    while t < max_threads:
        counts.append(t)
        t *= 2
    return counts + [max_threads]


def serial(sc: str, n: int, **kw) -> Config:
    return Config("serial", sc, n, threads="1", **kw)


def omp(sc: str, n: int, threads: int, schedule: str = "static", **kw) -> Config:
    return Config("omp", sc, n, threads=str(threads), schedule=schedule, **kw)


def gpu(sc: str, n: int, wg: str = DEFAULT_WG, **kw) -> Config:
    return Config("gpu", sc, n, wg=wg, **kw)


def build_matrix(max_threads: int) -> dict[str, list[Config]]:
    """Tabela 13: eksperiment -> konfiguracije."""
    m: dict[str, list[Config]] = {e: [] for e in ("E1", "E2", "E3", "E4", "E5")}
    for sc in ("S1", "S2"):
        m["E1"] += [serial(sc, 64, dump=True), omp(sc, 64, 1, dump=True), omp(sc, 64, max_threads, dump=True),
                    gpu(sc, 64, dump=True)]
    for sc in ("S1", "S3"):
        for n in (64, 128):
            m["E2"] += [serial(sc, n), omp(sc, n, max_threads), gpu(sc, n)]
    for n in (64, 128):
        m["E3"] += [serial("S1", n)] + [omp("S1", n, t) for t in thread_counts(max_threads)]
    for n in (32, 64, 96, 128):
        m["E4"] += [serial("S1", n), omp("S1", n, max_threads), gpu("S1", n)]
    for sc in ("S2", "S1"):
        for n in (64, 128):
            m["E5"] += [omp(sc, n, max_threads, "static"), omp(sc, n, max_threads, "dynamic")]
            m["E5"] += [gpu(sc, n, wg) for wg in GPU_WORK_GROUPS]
    return m


def quick_config(c: Config) -> Config:
    return Config(c.impl, c.scenario, 32, c.threads, c.schedule, c.wg, c.dump)


def collect_jobs(matrix: dict[str, list[Config]], only: set[str] | None, quick: bool) -> list[Job]:
    jobs: dict[Config, Job] = {}
    for exp, configs in matrix.items():
        if only and exp not in only:
            continue
        for c in configs:
            if quick:
                c = quick_config(c)
            jobs.setdefault(c, Job(c)).experiments.add(exp)
    impl_order = {"serial": 0, "omp": 1, "gpu": 2}
    return sorted(jobs.values(), key=lambda j: (j.config.n, j.config.dump, j.config.scenario,
                                                impl_order.get(j.config.impl, 9), j.config.label()))


def run_info(exe: Path) -> dict[str, str]:
    out = subprocess.run([str(exe), "--info"], capture_output=True, text=True, check=True).stdout
    return dict(line.split("=", 1) for line in out.splitlines() if "=" in line)


def built_impls(exe: Path) -> set[str]:
    out = subprocess.run([str(exe), "--list-impl"], capture_output=True, text=True, check=True).stdout
    return {line.strip() for line in out.splitlines() if line.strip()}


def power_status() -> dict[str, object]:
    """on_battery: True/False/None (nepoznato)."""
    status: dict[str, object] = {"on_battery": None, "plan": "nepoznato"}
    if os.name == "nt":
        import ctypes

        class SystemPowerStatus(ctypes.Structure):
            _fields_ = [("ACLineStatus", ctypes.c_ubyte), ("BatteryFlag", ctypes.c_ubyte),
                        ("BatteryLifePercent", ctypes.c_ubyte), ("SystemStatusFlag", ctypes.c_ubyte),
                        ("BatteryLifeTime", ctypes.c_ulong), ("BatteryFullLifeTime", ctypes.c_ulong)]

        s = SystemPowerStatus()
        if ctypes.windll.kernel32.GetSystemPowerStatus(ctypes.byref(s)):
            no_battery = s.BatteryFlag == 128
            status["has_battery"] = not no_battery
            status["on_battery"] = None if s.ACLineStatus == 255 else (s.ACLineStatus == 0)
            if not no_battery:
                status["battery_percent"] = s.BatteryLifePercent
        try:
            out = subprocess.run(["powercfg", "/getactivescheme"], capture_output=True, text=True).stdout
            m = re.search(r"\((.+)\)", out)
            status["plan"] = m.group(1) if m else out.strip()
        except OSError:
            pass
    else:
        supplies = list(Path("/sys/class/power_supply").glob("*/online"))
        if supplies:
            status["on_battery"] = not any(p.read_text().strip() == "1" for p in supplies)
        gov = Path("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor")
        if gov.exists():
            status["plan"] = "governor " + gov.read_text().strip()
    return status


def machine_slug(hostname: str) -> str:
    return re.sub(r"[^A-Za-z0-9_.-]+", "_", hostname) or "masina"


def new_csv_path(machine_dir: Path, quick: bool) -> Path:
    stem = dt.date.today().isoformat() + ("_quick" if quick else "")
    path, i = machine_dir / f"{stem}.csv", 2
    while path.exists():
        path = machine_dir / f"{stem}_{i}.csv"
        i += 1
    return path


def latest_csv(machine_dir: Path, quick: bool) -> Path | None:
    files = [p for p in machine_dir.glob("*.csv") if ("_quick" in p.stem) == quick]
    return max(files, key=lambda p: p.stat().st_mtime) if files else None


def read_rows(path: Path) -> list[dict[str, str]]:
    if not path.exists() or path.stat().st_size == 0:
        return []
    with path.open(newline="", encoding="utf-8") as f:
        return list(csv.DictReader(f))


def row_key(impl, scenario, n, threads, schedule, wg, tag, rep, solver="jacobi", viz="0") -> tuple:
    return (impl, scenario, str(n), str(threads), schedule, wg, tag, str(rep), solver, str(viz))


def update_machine_json(machine_dir: Path, csv_path: Path, entry: dict) -> None:
    """Jedan zapis po CSV fajlu; postojeci zapisi ostaju."""
    path = machine_dir / "machine.json"
    data = json.loads(path.read_text(encoding="utf-8")) if path.exists() else {}
    data.setdefault(csv_path.name, entry)
    path.write_text(json.dumps(data, indent=2, ensure_ascii=False), encoding="utf-8")


def format_duration(seconds: float) -> str:
    seconds = int(seconds)
    h, rem = divmod(seconds, 3600)
    m, s = divmod(rem, 60)
    return f"{h}h{m:02d}m{s:02d}s" if h else f"{m}m{s:02d}s"


def print_medians(rows: list[dict[str, str]]) -> None:
    groups: dict[tuple, list[float]] = {}
    for r in rows:
        if r.get("valjano") != "1":
            continue
        key = (r["impl"], r["scenarij"], int(r["N"]), r["niti"], r["raspored"], r["wg"], r["koraci"],
               r.get("rjesavac", "jacobi"), r.get("viz", "0"))
        groups.setdefault(key, []).append(float(r["ms_ukupno"]))
    if not groups:
        print("Nema valjanih redova za prikaz.")
        return
    print(f"\n{'impl':7} {'scen':4} {'N':>4} {'niti':>4} {'raspored':8} {'wg':6} {'koraci':>6} "
          f"{'rjesavac':8} {'viz':>3} {'n':>2} {'medijana ms/korak':>18} {'min':>10} {'max':>10}")
    for key in sorted(groups):
        v = groups[key]
        impl, sc, n, t, sched, wg, steps, solver, viz = key
        print(f"{impl:7} {sc:4} {n:>4} {t:>4} {sched:8} {wg:6} {steps:>6} {solver:8} {viz:>3} {len(v):>2} "
              f"{statistics.median(v):>18.3f} {min(v):>10.3f} {max(v):>10.3f}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", type=Path, default=DEFAULT_EXE, help="putanja do fluid_serial (Release build)")
    ap.add_argument("--quick", action="store_true", help="brza provjera: 32^3, 20 koraka, 2 ponavljanja")
    ap.add_argument("--resume", nargs="?", const="latest", metavar="CSV",
                    help="nastavi zadani CSV (bez vrijednosti: zadnji CSV ove masine)")
    ap.add_argument("--only", help="samo ovi eksperimenti, npr. E2,E4")
    ap.add_argument("--max-threads", type=int, default=os.cpu_count() or 1)
    ap.add_argument("--allow-battery", action="store_true", help="dozvoli mjerenje na bateriji")
    ap.add_argument("--allow-debug", action="store_true", help="dozvoli program koji nije Release build")
    ap.add_argument("--rb", action="store_true", help="crveno-crni pritisak (--solver rb --omega 1.8 --K 30) umjesto Jacobija")
    ap.add_argument("--viz", action="store_true", help="vizualizacijska podesavanja (MacCormack za dim, vorticity, Gaussov izvor)")
    ap.add_argument("--dry-run", action="store_true", help="samo ispisi plan")
    args = ap.parse_args()

    exe = args.exe.resolve()
    if not exe.exists():
        print(f"Nema programa {exe}. Build:\n  cd implementacija\n  cmake --preset vs2022\n"
              f"  cmake --build --preset release", file=sys.stderr)
        return 1

    info = run_info(exe)
    if info.get("build_tip") != "Release" and not args.allow_debug:
        print(f"Program nije Release build (build_tip={info.get('build_tip')}); mjerenja bi bila neuporediva. "
              f"Koristi Release ili --allow-debug.", file=sys.stderr)
        return 1
    if info.get("git_izmijenjeno") == "1":
        print("Napomena: program je preveden iz izmijenjenog radnog stabla (git_izmijenjeno=1).")

    power = power_status()
    if power["on_battery"] and not args.allow_battery:
        print("Racunar radi na bateriji: frekvencija procesora nije stabilna. Prikljuci punjac "
              "ili pokreni sa --allow-battery.", file=sys.stderr)
        return 1

    solver_name = "rb" if args.rb else "jacobi"
    viz_flag = "1" if args.viz else "0"
    steps = 20 if args.quick else STEPS
    warmup = 2 if args.quick else WARMUP_STEPS
    dump_steps = (1, 10, 20) if args.quick else E1_DUMP_STEPS
    only = {e.strip().upper() for e in args.only.split(",")} if args.only else None
    jobs = collect_jobs(build_matrix(args.max_threads), only, args.quick)

    available = built_impls(exe)
    skipped_impls = sorted({j.config.impl for j in jobs} - available)
    for impl in skipped_impls:
        print(f"Preskacem implementaciju '{impl}': jos nije ugradjena u program (ugradjeno: "
              f"{', '.join(sorted(available))}).")
    jobs = [j for j in jobs if j.config.impl in available]

    machine_dir = RESULTS_ROOT / machine_slug(info.get("masina", platform.node()))
    if args.resume:
        csv_path = latest_csv(machine_dir, args.quick) if args.resume == "latest" else Path(args.resume)
        if csv_path is None or not csv_path.exists():
            print(f"Nema CSV-a za nastavak u {machine_dir}.", file=sys.stderr)
            return 1
    else:
        csv_path = new_csv_path(machine_dir, args.quick)

    existing = read_rows(csv_path)
    if existing and "rjesavac" not in existing[0]:
        # Program od faze 0 (OpenMP infrastruktura) pise i kolone rjesavac/omega, pa odbija stari CSV.
        print(f"{csv_path.name} je iz starije verzije programa (nema kolonu 'rjesavac'); "
              f"pokreni bez --resume (novi CSV).", file=sys.stderr)
        return 1
    profiles = {(r.get("rjesavac", "jacobi"), r.get("viz", "0")) for r in existing}
    if existing and profiles != {(solver_name, viz_flag)}:
        have = ", ".join(f"rjesavac={a} viz={b}" for a, b in sorted(profiles))
        print(f"{csv_path.name} sadrzi mjerenja sa: {have}; a pokrenuto je sa rjesavac={solver_name} viz={viz_flag}. "
              f"Jedan CSV je jedna konfiguracija: pokreni sa istim opcijama (--rb/--viz) ili bez --resume (novi CSV).",
              file=sys.stderr)
        return 1
    done = {row_key(r["impl"], r["scenarij"], r["N"], r["niti"], r["raspored"], r["wg"], r["oznaka"],
                    r["ponavljanje"], r.get("rjesavac", "jacobi"), r.get("viz", "0")) for r in existing}
    commits = {r["git_commit"] for r in existing}
    if existing and info.get("git_commit") not in commits:
        print(f"Upozorenje: {csv_path.name} je mjeren sa commitom {', '.join(sorted(commits))}, "
              f"a program je sada {info.get('git_commit')}.")

    runs = []
    for job in jobs:
        c, tag = job.config, job.tag(args.quick)
        reps = 1 if c.dump else (2 if args.quick else repetitions_for(c.n))
        for rep in range(reps):
            if row_key(c.impl, c.scenario, c.n, c.threads, c.schedule, c.wg, tag, rep, solver_name, viz_flag) not in done:
                runs.append((job, rep))

    print(f"Program: {exe}\nCSV:     {csv_path}\nMasina:  {info.get('cpu')} | {info.get('gpu')} | "
          f"napajanje: {'baterija' if power['on_battery'] else 'mreza'} | plan: {power['plan']}")
    print(f"Profil:  pritisak = {'crveno-crni (omega 1.8, K 30)' if args.rb else 'Jacobi (K 80, specifikacija)'} | "
          f"advekcija/izvor = {'viz (MacCormack za dim, vorticity, Gaussov izvor)' if args.viz else 'specifikacija (semi-Lagrange)'}")
    print(f"Plan:    {len(runs)} pokretanja ({len(existing)} vec uradjeno), {steps} koraka, "
          f"zagrijavanje {warmup} koraka")
    if args.dry_run:
        for job, rep in runs:
            print(f"  {job.config.label():40} {job.tag(args.quick):14} ponavljanje {rep}")
        return 0
    if not runs:
        print_medians(read_rows(csv_path))
        return 0

    machine_dir.mkdir(parents=True, exist_ok=True)
    update_machine_json(machine_dir, csv_path, {
        "pocetak": dt.datetime.now().isoformat(timespec="seconds"),
        "program": info, "napajanje": power, "python": platform.python_version(),
        "omp_env": {"OMP_PROC_BIND": "close", "OMP_PLACES": "cores"},
        "koraci": steps, "zagrijavanje": warmup, "quick": args.quick,
        "rjesavac": solver_name, "viz": bool(args.viz),
    })
    log_dir = machine_dir / "logs" / csv_path.stem
    dump_dir = machine_dir / "dumps" / csv_path.stem
    log_dir.mkdir(parents=True, exist_ok=True)

    # Posao jednog pokretanja raste priblizno sa N^3, pa se preostalo vrijeme procjenjuje po
    # tezini, a ne po broju pokretanja (jedno 128^3 traje kao ~64 pokretanja na 32^3).
    weights = [job.config.n ** 3 for job, _ in runs]
    total_weight, done_weight = sum(weights), 0
    failures, invalid, start = [], [], time.monotonic()
    for i, (job, rep) in enumerate(runs, 1):
        if not args.allow_battery and power_status()["on_battery"]:
            print("Racunar je presao na bateriju; zaustavljam. Nastavak: --resume", file=sys.stderr)
            break
        c, tag = job.config, job.tag(args.quick)
        cmd = [str(exe), "--impl", c.impl, "--scenario", c.scenario, "--N", str(c.n), "--steps", str(steps),
               "--warmup", str(warmup), "--rep", str(rep), "--tag", tag, "--out", str(csv_path)]
        if args.rb:
            cmd += RB_ARGS
        if args.viz:
            cmd += ["--viz"]
        if c.impl == "omp":
            cmd += ["--threads", c.threads, "--schedule", c.schedule]
        if c.impl == "gpu":
            cmd += ["--wg", c.wg]
        if c.dump:
            cmd += ["--dump", ",".join(map(str, dump_steps)), "--dump-dir", str(dump_dir)]
        env = dict(os.environ)
        if c.impl == "omp":
            env.update(OMP_PROC_BIND="close", OMP_PLACES="cores")

        t0 = time.monotonic()
        log = log_dir / f"{c.label()}_rep{rep}.txt"
        with log.open("w", encoding="utf-8") as f:
            f.write(" ".join(cmd) + "\n\n")
            f.flush()
            rc = subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, env=env).returncode
        took = time.monotonic() - t0
        elapsed = time.monotonic() - start
        status = "ok"
        if rc == EXIT_IMPL_MISSING:
            status = "preskoceno (implementacija ne postoji)"
        elif rc == EXIT_INVALID_VALUES:
            status = "NEVAZECE VRIJEDNOSTI (red upisan sa valjano=0)"
            invalid.append(log)
        elif rc != 0:
            status = f"GRESKA (izlazni kod {rc}, vidi {log.name})"
            failures.append(log)
        done_weight += weights[i - 1]
        eta = elapsed / done_weight * (total_weight - done_weight)
        print(f"[{i}/{len(runs)}] {c.label():40} rep {rep}: {took:7.1f} s  {status}  "
              f"(proteklo {format_duration(elapsed)}, preostalo ~{format_duration(eta)})", flush=True)

    rows = [r for r in read_rows(csv_path) if r["koraci"] == str(steps)]
    print_medians(rows)
    if invalid:
        print(f"\n{len(invalid)} pokretanja sa nevazecim vrijednostima: " + ", ".join(p.name for p in invalid))
    if failures:
        print(f"\n{len(failures)} pokretanja nije uspjelo: " + ", ".join(p.name for p in failures))
        return 1
    print(f"\nRezultati: {csv_path}\nAnaliza:   python analysis/analyze.py")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        print("\nPrekinuto. Zavrsena pokretanja su u CSV-u; nastavak: python bench/run_benchmarks.py --resume")
        sys.exit(130)