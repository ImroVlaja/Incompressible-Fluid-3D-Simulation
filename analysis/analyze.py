#!/usr/bin/env python3
"""Analiza mjerenja iz bench/results/ (eksperimenti E1-E5, hipoteze H1-H4).

    python analysis/analyze.py            # svi CSV-ovi iz bench/results/<masina>/ (bez --quick pokretanja)
    python analysis/analyze.py --quick    # samo --quick pokretanja (provjera alata)

Izlaz: grafike u bench/results/plots/<masina>/ i pregled u bench/results/summary.md
(uz --quick: plots_quick/ i summary_quick.md, da se ne pomijesaju sa pravim mjerenjima).
Na svim graficima tacka je medijana ponavljanja, a linija greske raspon min-max.
"""
from __future__ import annotations

import argparse
import datetime as dt
import re
import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
import pandas as pd  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
RESULTS = ROOT / "bench" / "results"  # mijenja se opcijom --results-dir
DPI = 200

PHASES = [("ms_izvor", "Izvor"), ("ms_advekcija", "Advekcija"), ("ms_sile", "Sile"), ("ms_granice", "Granice"),
          ("ms_divergencija", "Divergencija"), ("ms_pritisak", "Pritisak"), ("ms_projekcija", "Projekcija")]
IMPL_NAMES = {"serial": "serijska", "omp": "OpenMP", "gpu": "GPU"}
IMPL_COLORS = {"serial": "#4C72B0", "omp": "#DD8452", "gpu": "#55A868"}
# rjesavac: jacobi (v1.1) ili rb (crveno-crni, v2); stariji CSV-ovi nemaju tu kolonu i mjereni su Jacobijem.
CONFIG_COLS = ["masina", "impl", "scenarij", "N", "koraci", "K", "rjesavac", "niti", "raspored", "wg"]
WAITING_OMP = "čeka OpenMP verziju"
WAITING_GPU = "čeka GPU verziju"
WAITING_BOTH = "čeka OpenMP/GPU verziju"

# Pragovi za H1 (relativna L2 razlika prema serijskoj verziji poslije 200 koraka).
H1_OMP_TOL = 1e-6
H1_GPU_TOL = 1e-3


def load_rows(quick: bool) -> pd.DataFrame:
    frames = []
    for path in sorted(RESULTS.glob("*/*.csv")):
        df = pd.read_csv(path, dtype={"niti": str, "raspored": str, "wg": str, "oznaka": str, "git_commit": str})
        df["fajl"] = path.relative_to(RESULTS).as_posix()
        frames.append(df)
    if not frames:
        return pd.DataFrame()
    df = pd.concat(frames, ignore_index=True)
    df["oznaka"] = df["oznaka"].fillna("")
    if "rjesavac" not in df.columns:
        df["rjesavac"] = "jacobi"
    df["rjesavac"] = df["rjesavac"].fillna("jacobi")
    is_quick = df["oznaka"].str.startswith("quick")
    df = df[is_quick] if quick else df[~is_quick]
    df = df[df["valjano"] == 1]
    # E1 dump pokretanja (oznaka E1-dump) nisu mjerenja vremena: ne ulaze u medijane i broj ponavljanja.
    return df[~df["oznaka"].str.contains("dump")].copy()


def summarize(df: pd.DataFrame) -> pd.DataFrame:
    """Medijana, min i max po konfiguraciji (preko ponavljanja i svih CSV-ova)."""
    phase_cols = [c for c, _ in PHASES] + ["ms_dijagnostika"]
    agg = {c: "median" for c in phase_cols}
    agg.update(ms_ukupno=["median", "min", "max", "count"], mcelija_s=["median", "min", "max"])
    s = df.groupby(CONFIG_COLS, dropna=False).agg(agg)
    s.columns = [a if b == "median" and a in phase_cols else f"{a}_{b}" for a, b in s.columns]
    return s.reset_index()


def impl_label(row) -> str:
    name = IMPL_NAMES.get(row["impl"], row["impl"])
    if row["impl"] == "omp":
        name += f" ({row['niti']} niti, {row['raspored']})"
    if row["impl"] == "gpu":
        name += f" (wg {row['wg']})"
    return name


def best_per_n(s: pd.DataFrame, impl: str, scenario: str) -> pd.DataFrame:
    """Najbrza konfiguracija implementacije za svaki N (za OpenMP: najbolji broj niti i raspored)."""
    sub = s[(s["impl"] == impl) & (s["scenarij"] == scenario)]
    if sub.empty:
        return sub
    return sub.loc[sub.groupby("N")["ms_ukupno_median"].idxmin()].sort_values("N")


def mixed_builds(mdf: pd.DataFrame) -> list[str]:
    """Opisi razlicitih (commit, flagovi, viz, rjesavac) kombinacija u podacima jedne masine; > 1 znaci mijesanje."""
    cols = [c for c in ("git_commit", "flagovi", "viz", "rjesavac") if c in mdf.columns]
    combos = mdf.groupby(cols, dropna=False)["fajl"].agg(lambda f: ", ".join(sorted(set(f)))).reset_index()
    if len(combos) <= 1:
        return []
    return [", ".join(f"{c}={row[c]}" for c in cols) + f"  [{row['fajl']}]" for _, row in combos.iterrows()]


def best_config_table(s: pd.DataFrame) -> pd.DataFrame:
    """Koja OpenMP konfiguracija je 'najbolja' za svaki N (S1): isti izbor koriste E2, E4 i H4."""
    b = best_per_n(s, "omp", "S1")
    if b.empty:
        return pd.DataFrame()
    return b[["N", "niti", "raspored", "ms_ukupno_median", "ms_ukupno_min", "ms_ukupno_max"]].rename(columns={
        "ms_ukupno_median": "ms/korak (medijana)", "ms_ukupno_min": "min", "ms_ukupno_max": "max"})


def savefig(fig, path: Path) -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    fig.tight_layout()
    fig.savefig(path, dpi=DPI)
    plt.close(fig)
    return path


def error_bars(sub: pd.DataFrame, col: str):
    med = sub[f"{col}_median"].to_numpy()
    return np.vstack([med - sub[f"{col}_min"].to_numpy(), sub[f"{col}_max"].to_numpy() - med])


def e2_sizes(s: pd.DataFrame) -> list[int]:
    """E2 je definisan za N = 64 i 128; bez tih mjerenja (npr. --quick) koriste se postojeci N."""
    sizes = [n for n in (64, 128) if n in set(s["N"])]
    return sizes or sorted(set(s["N"]))


def plot_e2(s: pd.DataFrame, out: Path) -> list[Path]:
    paths = []
    for sc in ("S1", "S3"):
        sub = s[(s["scenarij"] == sc) & (s["N"].isin(e2_sizes(s)))]
        if sub.empty:
            continue
        rows = []
        for n in e2_sizes(s):
            for impl in ("serial", "omp", "gpu"):
                best = best_per_n(sub, impl, sc)
                best = best[best["N"] == n]
                if not best.empty:
                    rows.append(best.iloc[0])
        if not rows:
            continue
        labels = [f"{IMPL_NAMES[r['impl']]}\nN = {r['N']}³" for r in rows]
        totals = [sum(r[c] for c, _ in PHASES) for r in rows]
        fig, ax = plt.subplots(figsize=(max(5.0, 1.6 * len(rows) + 2), 5))
        bottom = np.zeros(len(rows))
        colors = plt.cm.tab10(np.arange(len(PHASES)))
        for (col, name), color in zip(PHASES, colors):
            share = np.array([100.0 * r[col] / t if t > 0 else 0.0 for r, t in zip(rows, totals)])
            ax.bar(labels, share, bottom=bottom, label=name, color=color, width=0.6)
            for x, (b, v) in enumerate(zip(bottom, share)):
                if v >= 6:
                    ax.text(x, b + v / 2, f"{v:.0f} %", ha="center", va="center", fontsize=8, color="white")
            bottom += share
        ax.axhline(50, color="black", lw=0.8, ls="--")
        ax.set_ylabel("Udio u vremenu koraka [%]")
        ax.set_ylim(0, 100)
        ax.set_title(f"E2: udio faza u vremenu koraka, scenarij {sc}\n(medijana ponavljanja; isprekidana linija = 50 %)")
        ax.legend(bbox_to_anchor=(1.02, 1), loc="upper left", fontsize=9)
        paths.append(savefig(fig, out / f"E2_udio_faza_{sc}.png"))
    return paths


def plot_time_vs_n(s: pd.DataFrame, out: Path) -> list[Path]:
    sc = "S1"
    series = [(impl, best_per_n(s, impl, sc)) for impl in ("serial", "omp", "gpu")]
    series = [(impl, sub) for impl, sub in series if not sub.empty]
    if not series:
        return []
    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(11, 4.5))
    for impl, sub in series:
        label = IMPL_NAMES[impl] + (" (najbolja konfiguracija)" if impl != "serial" else "")
        ax1.errorbar(sub["N"], sub["ms_ukupno_median"], yerr=error_bars(sub, "ms_ukupno"), marker="o",
                     capsize=4, color=IMPL_COLORS[impl], label=label)
        ax2.errorbar(sub["N"], sub["mcelija_s_median"], yerr=error_bars(sub, "mcelija_s"), marker="o",
                     capsize=4, color=IMPL_COLORS[impl], label=label)
    for impl, sub in series:
        if impl == "omp":
            for _, r in sub.iterrows():
                ax1.annotate(f"{r['niti']} niti, {r['raspored']}", (r["N"], r["ms_ukupno_median"]), fontsize=7,
                             textcoords="offset points", xytext=(4, -12), color=IMPL_COLORS[impl])
    ns = sorted(set().union(*[set(sub["N"]) for _, sub in series]))
    for ax in (ax1, ax2):
        ax.set_xlabel("Veličina mreže N (N³ ćelija)")
        ax.set_xticks(ns)
        ax.set_xticklabels([f"{n}³" for n in ns])
        ax.grid(alpha=0.3)
        ax.legend(fontsize=9)
    ax1.set_yscale("log")
    ax1.set_ylabel("Vrijeme po koraku [ms] (log skala)")
    ax1.set_title(f"E4: vrijeme jednog koraka, {sc}")
    ax2.set_ylabel("Propusnost [miliona ćelija·korak/s]")
    ax2.set_title(f"Propusnost u odnosu na N, {sc}")
    return [savefig(fig, out / "E4_vrijeme_i_propusnost_od_N.png")]


def e3_table(s: pd.DataFrame) -> pd.DataFrame:
    """Ubrzanje prema serijskoj verziji. static za sve brojeve niti; dynamic samo gdje je mjeren (puni brojevi niti)."""
    rows = []
    for n in (64, 128):
        base = s[(s["impl"] == "serial") & (s["scenarij"] == "S1") & (s["N"] == n)]
        if base.empty:
            continue
        t_ser = base.iloc[0]["ms_ukupno_median"]
        for sched in ("static", "dynamic"):
            par = s[(s["impl"] == "omp") & (s["scenarij"] == "S1") & (s["N"] == n) & (s["raspored"] == sched)]
            for _, r in par.iterrows():
                threads = int(r["niti"])
                rows.append(dict(N=n, raspored=sched, niti=threads, ubrzanje=t_ser / r["ms_ukupno_median"],
                                 ubrzanje_min=t_ser / r["ms_ukupno_max"], ubrzanje_max=t_ser / r["ms_ukupno_min"],
                                 efikasnost=t_ser / r["ms_ukupno_median"] / threads))
    return pd.DataFrame(rows).sort_values(["N", "raspored", "niti"]) if rows else pd.DataFrame()


def plot_e3(table: pd.DataFrame, out: Path) -> list[Path]:
    if table.empty:
        return []
    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(11, 4.5))
    max_t = int(table["niti"].max())
    ax1.plot([1, max_t], [1, max_t], "k--", lw=1, label="idealno ubrzanje")
    ax2.axhline(1.0, color="black", ls="--", lw=1, label="idealna efikasnost")
    colors = {n: c for n, c in zip(sorted(table["N"].unique()), plt.cm.tab10(np.arange(10)))}
    for (n, sched), sub in table.groupby(["N", "raspored"]):
        style = "-" if sched == "static" else ":"
        label = f"N = {n}³, {sched}"
        yerr = np.vstack([sub["ubrzanje"] - sub["ubrzanje_min"], sub["ubrzanje_max"] - sub["ubrzanje"]])
        ax1.errorbar(sub["niti"], sub["ubrzanje"], yerr=yerr, marker="o", capsize=4, ls=style, color=colors[n], label=label)
        ax2.plot(sub["niti"], sub["efikasnost"], marker="o", ls=style, color=colors[n], label=label)
    for ax in (ax1, ax2):
        ax.set_xlabel("Broj niti")
        ax.set_xticks(sorted(table["niti"].unique()))
        ax.grid(alpha=0.3)
        ax.legend(fontsize=8)
    ax1.set_ylabel("Ubrzanje T_serijska / T_OpenMP")
    ax1.set_title("E3: ubrzanje OpenMP verzije, S1")
    ax2.set_ylabel("Efikasnost = ubrzanje / broj niti")
    ax2.set_ylim(0, 1.15)
    ax2.set_title("E3: efikasnost, S1")
    return [savefig(fig, out / "E3_ubrzanje_efikasnost.png")]


def plot_e5(s: pd.DataFrame, out: Path) -> list[Path]:
    paths = []
    omp = s[(s["impl"] == "omp") & (s["raspored"].isin(["static", "dynamic"]))]
    if not omp.empty:
        groups = []
        for sc in ("S1", "S2"):
            for n in (64, 128):
                for t in sorted(omp[(omp["scenarij"] == sc) & (omp["N"] == n)]["niti"].astype(int).unique()):
                    sub = omp[(omp["scenarij"] == sc) & (omp["N"] == n) & (omp["niti"] == str(t))]
                    if set(sub["raspored"]) == {"static", "dynamic"}:
                        groups.append((sc, n, t))
        if groups:
            fig, ax = plt.subplots(figsize=(max(8, 1.3 * len(groups) + 2), 4.5))
            x = np.arange(len(groups))
            for i, sched in enumerate(("static", "dynamic")):
                vals, errs = [], []
                for sc, n, t in groups:
                    r = omp[(omp["scenarij"] == sc) & (omp["N"] == n) & (omp["niti"] == str(t)) & (omp["raspored"] == sched)]
                    if r.empty:
                        vals.append(np.nan)
                        errs.append((0, 0))
                    else:
                        r = r.iloc[0]
                        vals.append(r["ms_ukupno_median"])
                        errs.append((r["ms_ukupno_median"] - r["ms_ukupno_min"], r["ms_ukupno_max"] - r["ms_ukupno_median"]))
                ax.bar(x + (i - 0.5) * 0.38, vals, 0.38, yerr=np.array(errs).T, capsize=4, label=sched)
            ax.set_xticks(x)
            ax.set_xticklabels([f"{sc}, N = {n}³\n{t} niti" for sc, n, t in groups], fontsize=8)
            ax.set_ylabel("Vrijeme po koraku [ms]")
            ax.set_title("E5: statičko i dinamičko raspoređivanje (OpenMP)")
            ax.legend(title="schedule")
            ax.grid(axis="y", alpha=0.3)
            paths.append(savefig(fig, out / "E5_openmp_raspored.png"))
    gpu = s[(s["impl"] == "gpu") & (s["wg"] != "-")]
    if not gpu.empty:
        groups = [(sc, n) for sc in ("S1", "S2") for n in (64, 128)
                  if not gpu[(gpu["scenarij"] == sc) & (gpu["N"] == n)].empty]
        wgs = sorted(gpu["wg"].unique(), key=lambda w: np.prod([int(v) for v in w.split("x")]))
        fig, ax = plt.subplots(figsize=(8, 4.5))
        x = np.arange(len(groups))
        width = 0.8 / len(wgs)
        for i, wg in enumerate(wgs):
            vals, errs = [], []
            for sc, n in groups:
                r = gpu[(gpu["scenarij"] == sc) & (gpu["N"] == n) & (gpu["wg"] == wg)]
                if r.empty:
                    vals.append(np.nan)
                    errs.append((0, 0))
                else:
                    r = r.iloc[0]
                    vals.append(r["ms_ukupno_median"])
                    errs.append((r["ms_ukupno_median"] - r["ms_ukupno_min"], r["ms_ukupno_max"] - r["ms_ukupno_median"]))
            ax.bar(x + (i - (len(wgs) - 1) / 2) * width, vals, width, yerr=np.array(errs).T, capsize=3, label=wg)
        ax.set_xticks(x)
        ax.set_xticklabels([f"{sc}, N = {n}³" for sc, n in groups])
        ax.set_ylabel("Vrijeme po koraku [ms]")
        ax.set_title("E5: veličina radne grupe na GPU-u")
        ax.legend(title="radna grupa")
        ax.grid(axis="y", alpha=0.3)
        paths.append(savefig(fig, out / "E5_gpu_radne_grupe.png"))
    return paths


def read_dump(path: Path) -> dict[str, np.ndarray]:
    raw = path.read_bytes()
    if raw[:8] != b"FLDUMP01":
        raise ValueError(f"{path} nije dump")
    _n, _step, count = np.frombuffer(raw, "<i4", 3, 8)
    pos, fields = 20, {}
    for _ in range(count):
        name = raw[pos:pos + 8].rstrip(b"\0").decode()
        size = int(np.frombuffer(raw, "<u8", 1, pos + 8)[0])
        fields[name] = np.frombuffer(raw, "<f4", size, pos + 16).astype(np.float64)
        pos += 16 + 4 * size
    return fields


DUMP_RE = re.compile(r"dump_(?P<impl>\w+?)_t(?P<threads>[^_]+)_(?P<sc>S\d)_N(?P<n>\d+)_s(?P<step>\d+)\.bin$")


def e1_table(machine_dir: Path) -> pd.DataFrame:
    dumps = {}
    for p in machine_dir.glob("dumps/*/*.bin"):
        m = DUMP_RE.search(p.name)
        if m:
            key = (m["sc"], int(m["n"]), int(m["step"]))
            dumps.setdefault(key, []).append((m["impl"], m["threads"], p))
    rows = []
    for (sc, n, step), items in sorted(dumps.items()):
        ref = next((p for impl, _, p in items if impl == "serial"), None)
        if ref is None:
            continue
        ref_fields = read_dump(ref)
        for impl, threads, p in items:
            if impl == "serial":
                continue
            other = read_dump(p)
            for name, a in ref_fields.items():
                b = other[name]
                norm = np.linalg.norm(a)
                rows.append(dict(scenarij=sc, N=n, korak=step, impl=impl, niti=threads, polje=name,
                                 max_aps=float(np.max(np.abs(a - b))) if a.size else 0.0,
                                 rel_L2=float(np.linalg.norm(a - b) / norm) if norm > 0 else 0.0))
    return pd.DataFrame(rows)


def md_table(df: pd.DataFrame, floatfmt: str = ".3f") -> str:
    """floatfmt vrijedi za sve decimalne kolone; ".2e" za razlike koje mogu biti reda 1e-7."""
    if df.empty:
        return "_nema podataka_\n"
    cols = list(df.columns)
    lines = ["| " + " | ".join(cols) + " |", "|" + "|".join("---" for _ in cols) + "|"]
    for values in df.itertuples(index=False):   # iterrows bi cijele brojeve pretvorio u float
        cells = []
        for v in values:
            if isinstance(v, (float, np.floating)):
                cells.append(format(v, floatfmt))
            else:
                cells.append(str(v))
        lines.append("| " + " | ".join(cells) + " |")
    return "\n".join(lines) + "\n"


def hypotheses(s: pd.DataFrame, e1: pd.DataFrame, e3: pd.DataFrame) -> list[tuple[str, str, str]]:
    impls = set(s["impl"])
    out = []

    if e1.empty or not (impls & {"omp", "gpu"}):
        out.append(("H1", WAITING_BOTH, "E1 poredi OpenMP i GPU polja sa serijskim; za sada postoji samo serijska verzija."))
    else:
        last = e1[e1["korak"] == e1["korak"].max()]
        parts, ok = [], True
        for impl, tol in (("omp", H1_OMP_TOL), ("gpu", H1_GPU_TOL)):
            sub = last[last["impl"] == impl]
            if sub.empty:
                parts.append(WAITING_OMP if impl == "omp" else WAITING_GPU)
                continue
            worst = sub["rel_L2"].max()
            ok &= worst <= tol
            parts.append(f"{IMPL_NAMES[impl]}: najveća relativna L2 razlika {worst:.2e} (prag {tol:.0e})")
        status = "podržana" if ok and len(parts) == 2 and not any("čeka" in p for p in parts) else (
            "nije podržana" if not ok else "djelimično (" + "; ".join(p for p in parts if "čeka" in p) + ")")
        out.append(("H1", status, "; ".join(parts) + f", korak {int(last['korak'].max())}."))

    shares = []
    for impl in ("serial", "omp", "gpu"):
        for n in e2_sizes(s):
            b = best_per_n(s, impl, "S1")
            b = b[b["N"] == n]
            if not b.empty:
                r = b.iloc[0]
                total = sum(r[c] for c, _ in PHASES)
                shares.append((impl, n, 100.0 * r["ms_pritisak"] / total if total else 0.0))
    if not shares:
        out.append(("H2", "nema podataka", "Potrebna su E2 mjerenja (S1, N = 64 i 128)."))
    else:
        all_above = all(v > 50 for _, _, v in shares)
        text = ", ".join(f"{IMPL_NAMES[i]} N={n}³: pritisak {v:.1f} %" for i, n, v in shares)
        missing = [IMPL_NAMES[i] for i in ("omp", "gpu") if i not in {x[0] for x in shares}]
        if not all_above:
            status = "nije podržana"
        elif missing:
            status = f"podržana za serijsku verziju; {' i '.join(missing)} čeka"
        else:
            status = "podržana"
        out.append(("H2", status, text + " (grafik E2_udio_faza_S1.png)."))

    if e3.empty:
        out.append(("H3", WAITING_OMP, "E3 traži OpenMP mjerenja za 1, 2, 4, … niti."))
    else:
        parts, supported = [], True
        for n, sub in e3[e3["raspored"] == "static"].groupby("N"):
            top = sub.loc[sub["niti"].idxmax()]
            supported &= top["ubrzanje"] > 1.0 and top["efikasnost"] < 0.9
            parts.append(f"N={n}³: {int(top['niti'])} niti → ubrzanje {top['ubrzanje']:.2f}, efikasnost {top['efikasnost']:.2f}")
        out.append(("H3", "podržana" if supported else "nije podržana",
                    "; ".join(parts) + " (kriterij: ubrzanje > 1 i efikasnost < 0,9; grafik E3_ubrzanje_efikasnost.png)."))

    omp_b, gpu_b = best_per_n(s, "omp", "S1"), best_per_n(s, "gpu", "S1")
    if omp_b.empty or gpu_b.empty:
        out.append(("H4", WAITING_BOTH if omp_b.empty and gpu_b.empty else (WAITING_OMP if omp_b.empty else WAITING_GPU),
                    "E4 poredi GPU sa najboljom OpenMP konfiguracijom za N = 32…128."))
    else:
        common = sorted(set(omp_b["N"]) & set(gpu_b["N"]))
        ratios = {n: omp_b[omp_b["N"] == n].iloc[0]["ms_ukupno_median"] / gpu_b[gpu_b["N"] == n].iloc[0]["ms_ukupno_median"]
                  for n in common}
        small, large = min(common), max(common)
        supported = ratios[large] > 1.0 and ratios[small] < ratios[large] and ratios[small] < 1.5
        out.append(("H4", "podržana" if supported else "nije podržana",
                    ", ".join(f"N={n}³: GPU {r:.2f}× brži od najboljeg OpenMP" for n, r in ratios.items())
                    + " (kriterij: na najvećoj mreži GPU brži, na najmanjoj prednost < 1,5× i manja nego na najvećoj)."))
    return out


def main() -> int:
    global RESULTS
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--quick", action="store_true", help="analiziraj samo --quick pokretanja")
    ap.add_argument("--results-dir", type=Path, default=RESULTS, help="folder sa rezultatima (bench/results)")
    ap.add_argument("--allow-mixed", action="store_true",
                    help="dozvoli mijesanje mjerenja sa razlicitim commitom/flagovima/viz/rjesavac (inace greska)")
    args = ap.parse_args()
    RESULTS = args.results_dir.resolve()

    df = load_rows(args.quick)
    plots_root = RESULTS / ("plots_quick" if args.quick else "plots")
    summary_path = RESULTS / ("summary_quick.md" if args.quick else "summary.md")
    if df.empty:
        print(f"Nema {'quick ' if args.quick else ''}mjerenja u {RESULTS}. Pokreni: python bench/run_benchmarks.py"
              + (" --quick" if args.quick else ""))
        return 1

    md = [f"# Pregled mjerenja{' (--quick, samo provjera alata)' if args.quick else ''}\n",
          f"Generisano {dt.datetime.now():%Y-%m-%d %H:%M} skriptom `analysis/analyze.py`. "
          "Vrijednosti su medijane ponavljanja; raspon je min–max. Vrijeme koraka obuhvata faze 0–6 "
          "(dijagnostika i izvoz nisu uključeni).\n"]
    for machine, mdf in df.groupby("masina"):
        mixed = mixed_builds(mdf)
        if mixed and not args.allow_mixed:
            print(f"Masina {machine}: u {RESULTS} su mjerenja iz razlicitih buildova/profila, koja bi se pomijesala u "
                  f"istim medijanama:\n  " + "\n  ".join(mixed) +
                  "\nStara mjerenja premjesti u drugi folder (pa --results-dir), ili dodaj --allow-mixed.", file=sys.stderr)
            return 1
        out = plots_root / re.sub(r"[^A-Za-z0-9_.-]+", "_", machine)
        s = summarize(mdf)
        first = mdf.iloc[0]
        md.append(f"## Mašina {machine}\n")
        md.append(f"- CPU: {first['cpu']} ({first['jezgra_fizicka']} jezgara / {first['jezgra_logicka']} niti), "
                  f"RAM {first['ram_gb']:.1f} GB\n- GPU: {first['gpu']}\n- OS: {first['os']}\n"
                  f"- Kompajler: {first['kompajler']}, flagovi `{first['flagovi']}`, build {first['build_tip']}\n"
                  f"- Commit(i): {', '.join(sorted(mdf['git_commit'].astype(str).unique()))}"
                  f"{' (izmijenjeno radno stablo)' if (mdf['git_izmijenjeno'] == 1).any() else ''}\n"
                  f"- Fajlovi: {', '.join(sorted(mdf['fajl'].unique()))}\n"
                  f"- Implementacije u podacima: {', '.join(IMPL_NAMES.get(i, i) for i in sorted(mdf['impl'].unique()))}\n")

        table = s.copy()
        table["implementacija"] = table.apply(impl_label, axis=1)
        table = table.sort_values(["scenarij", "N", "impl"])
        md.append("### Vrijeme po koraku\n")
        md.append(md_table(table[["scenarij", "N", "koraci", "implementacija", "ms_ukupno_count", "ms_ukupno_median",
                                  "ms_ukupno_min", "ms_ukupno_max", "mcelija_s_median"]].rename(columns={
            "ms_ukupno_count": "ponavljanja", "ms_ukupno_median": "ms/korak (medijana)", "ms_ukupno_min": "min",
            "ms_ukupno_max": "max", "mcelija_s_median": "Mćelija/s"})))

        share = table.copy()
        totals = share[[c for c, _ in PHASES]].sum(axis=1)
        for c, name in PHASES:
            share[name + " %"] = 100.0 * share[c] / totals
        md.append("\n### Najbolja OpenMP konfiguracija po N (S1; koristi je E2, E4 i H4)\n")
        md.append(md_table(best_config_table(s)))
        md.append("\n### E2: udio faza u vremenu koraka [%]\n")
        md.append(md_table(share[["scenarij", "N", "implementacija"] + [n + " %" for _, n in PHASES]], ".1f"))

        e1 = e1_table(RESULTS / re.sub(r"[^A-Za-z0-9_.-]+", "_", machine))
        e3 = e3_table(s)
        plots = plot_e2(s, out) + plot_time_vs_n(s, out) + plot_e3(e3, out) + plot_e5(s, out)

        md.append("\n### E1: razlika prema serijskoj verziji\n")
        md.append(md_table(e1, ".2e") if not e1.empty else f"_{WAITING_BOTH}: dumpovi postoje samo za serijsku verziju._\n")
        md.append("\n### E3: ubrzanje OpenMP verzije\n")
        md.append(md_table(e3, ".2f") if not e3.empty else f"_{WAITING_OMP}._\n")

        md.append("\n### Hipoteze\n")
        md.append("| Hipoteza | Status | Na čemu se vidi |\n|---|---|---|\n" + "".join(
            f"| {h} | {status} | {why} |\n" for h, status, why in hypotheses(s, e1, e3)))

        md.append("\n### Grafike\n")
        md.append("".join(f"![{p.stem}]({p.relative_to(RESULTS).as_posix()})\n\n" for p in plots))

    summary_path.write_text("\n".join(md), encoding="utf-8")
    print(f"Pregled: {summary_path}")
    print(f"Grafike: {plots_root}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())