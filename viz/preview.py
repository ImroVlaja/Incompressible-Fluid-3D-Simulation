#!/usr/bin/env python3
"""Brzi pregled dima/tinte bez ParaView-a: projekcija koncentracije c duz y-ose.

Svjetlina piksela (x, z) je I = 1 - exp(-k * sum_y c * h): Beer-Lambertova apsorpcija kroz
cijelu dubinu kutije, pa gust i debeo dim izgleda svjetlije, a tanak sloj prozirno, kao na
fotografiji dima ispred tamne pozadine. Za tintu (--style ink) je obrnuto: I = exp(-k * sum c h)
je propustena svjetlost, tinta je tamna na bijelom.

    python viz/preview.py DUMP_FOLDER -o slika.png                    # dumpovi iz fluid_serial --dump
    python viz/preview.py output/fluid_S3_N64.pvd -o slika.png        # ili .vti serija iz --export
    python viz/preview.py DUMP_FOLDER -o s.png --times 0.5,1,2,3,4    # izabrani trenuci [s]
    python viz/preview.py DUMP_FOLDER --frames-dir okviri/            # svaki trenutak u svoj PNG (za GIF)
"""
from __future__ import annotations

import argparse
import re
import xml.etree.ElementTree as ET
import zlib
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402

DT = 0.005  # [s], fiksan u svim scenarijima (spec. 2.9)
STYLES = {
    "smoke": dict(background=(0.0, 0.0, 0.0), ink=(1.0, 1.0, 1.0), text="white"),
    "ink": dict(background=(1.0, 1.0, 1.0), ink=(0.10, 0.12, 0.42), text="black"),
}


def read_dump(path: Path, field: str) -> tuple[int, int, np.ndarray]:
    raw = path.read_bytes()
    if raw[:8] != b"FLDUMP01":
        raise ValueError(f"{path}: nije dump fajl")
    n, step, count = (int(v) for v in np.frombuffer(raw, "<i4", 3, 8))
    pos = 20
    for _ in range(count):
        name = raw[pos:pos + 8].rstrip(b"\0").decode()
        size = int(np.frombuffer(raw, "<u8", 1, pos + 8)[0])
        if name == field:
            return n, step, np.frombuffer(raw, "<f4", size, pos + 16).reshape(n, n, n)
        pos += 16 + 4 * size
    raise KeyError(f"{path}: nema polja {field}")


def read_vti(path: Path, field: str) -> np.ndarray:
    """Binarni .vti koji pise fluid_serial (appended raw ili zlib, header_type UInt64)."""
    raw = path.read_bytes()
    start = raw.index(b"<AppendedData")
    data_start = raw.index(b"_", start) + 1
    head = raw[:start].decode("utf-8") + "</VTKFile>"
    head = head.replace("</CellData>\n    </Piece>\n  </ImageData>\n", "</CellData></Piece></ImageData>")
    root = ET.fromstring(head)
    extent = [int(v) for v in root.find("ImageData").get("WholeExtent").split()]
    n = extent[1] - extent[0]
    compressed = root.get("compressor") is not None
    for arr in root.iter("DataArray"):
        if arr.get("Name") != field:
            continue
        pos = data_start + int(arr.get("offset"))
        if not compressed:
            size = int(np.frombuffer(raw, "<u8", 1, pos)[0])
            return np.frombuffer(raw, "<f4", size // 4, pos + 8).reshape(n, n, n)
        nblocks = int(np.frombuffer(raw, "<u8", 1, pos)[0])
        sizes = np.frombuffer(raw, "<u8", nblocks, pos + 24)
        pos += 24 + 8 * nblocks
        chunks = []
        for s in sizes:
            chunks.append(zlib.decompress(raw[pos:pos + int(s)]))
            pos += int(s)
        return np.frombuffer(b"".join(chunks), "<f4").reshape(n, n, n)
    raise KeyError(f"{path}: nema niza {field} (izvezi ga sa --export-fields)")


def load_frames(source: Path, field: str) -> list[tuple[float, np.ndarray]]:
    """Lista (vrijeme [s], polje[k, j, i]) sortirana po vremenu."""
    frames = []
    if source.is_dir():
        for p in sorted(source.glob("dump_*.bin")):
            _, step, c = read_dump(p, field)
            frames.append((step * DT, c))
        if not frames:
            for p in sorted(source.glob("*.vti")):
                step = int(re.search(r"_(\d+)\.vti$", p.name).group(1))
                frames.append((step * DT, read_vti(p, field)))
    elif source.suffix == ".pvd":
        for ds in ET.parse(source).getroot().iter("DataSet"):
            frames.append((float(ds.get("timestep")), read_vti(source.parent / ds.get("file"), field)))
    elif source.suffix == ".bin":
        _, step, c = read_dump(source, field)
        frames.append((step * DT, c))
    else:
        frames.append((0.0, read_vti(source, field)))
    if not frames:
        raise SystemExit(f"Nema podataka u {source}")
    return sorted(frames, key=lambda f: f[0])


def project(c: np.ndarray, k: float, style: str) -> np.ndarray:
    """RGB slika (z prema gore, x udesno) iz polja c[k, j, i]."""
    n = c.shape[0]
    depth = np.clip(c, 0.0, None).sum(axis=1) / n          # sum_y c * h, h = 1/N
    opacity = 1.0 - np.exp(-k * depth)                     # [z, x]
    st = STYLES[style]
    bg, ink = np.array(st["background"]), np.array(st["ink"])
    rgb = bg + opacity[..., None] * (ink - bg)
    return rgb[::-1]                                       # red 0 slike = vrh kutije


def pick(frames, times: list[float] | None, count: int):
    if times:
        return [min(frames, key=lambda f: abs(f[0] - t)) for t in times]
    if len(frames) <= count:
        return frames
    idx = np.linspace(0, len(frames) - 1, count).round().astype(int)
    return [frames[i] for i in idx]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("source", type=Path, help="folder sa dumpovima/.vti, .pvd, .vti ili .bin")
    ap.add_argument("-o", "--out", type=Path, help="PNG sa svim trenucima u jednom redu")
    ap.add_argument("--frames-dir", type=Path, help="svaki trenutak kao poseban PNG (za GIF/video)")
    ap.add_argument("--field", default="c", help="c ili theta (theta samo iz dumpa)")
    ap.add_argument("--style", choices=STYLES, default="smoke", help="smoke: bijeli dim na crnom; ink: tinta na bijelom")
    ap.add_argument("-k", type=float, default=15.0, help="koeficijent apsorpcije [1/m] (veci = gusci izgled)")
    ap.add_argument("--times", help="trenuci u sekundama, npr. 0.5,1,2,4")
    ap.add_argument("--count", type=int, default=6, help="broj trenutaka ako --times nije zadan")
    ap.add_argument("--title", default="", help="naslov slike")
    ap.add_argument("--size", type=float, default=2.6, help="velicina jedne slicice [inch]")
    args = ap.parse_args()
    if not args.out and not args.frames_dir:
        ap.error("zadaj -o i/ili --frames-dir")

    frames = load_frames(args.source, args.field)
    st = STYLES[args.style]

    if args.frames_dir:
        args.frames_dir.mkdir(parents=True, exist_ok=True)
        for i, (t, c) in enumerate(frames):
            plt.imsave(args.frames_dir / f"frame_{i:04d}.png", project(c, args.k, args.style))
        print(f"{len(frames)} slika u {args.frames_dir}")

    if args.out:
        times = [float(v) for v in args.times.split(",")] if args.times else None
        chosen = pick(frames, times, args.count)
        fig, axes = plt.subplots(1, len(chosen), figsize=(args.size * len(chosen), args.size + 0.5),
                                 facecolor=st["background"], squeeze=False)
        for ax, (t, c) in zip(axes[0], chosen):
            ax.imshow(project(c, args.k, args.style), extent=(0, 1, 0, 1), interpolation="bilinear")
            ax.set_title(f"t = {t:.2f} s", color=st["text"], fontsize=11)
            ax.set_xticks([])
            ax.set_yticks([])
            for spine in ax.spines.values():
                spine.set_edgecolor((0.4, 0.4, 0.4))
        if args.title:
            fig.suptitle(args.title, color=st["text"], fontsize=13)
        fig.tight_layout()
        args.out.parent.mkdir(parents=True, exist_ok=True)
        fig.savefig(args.out, dpi=150, facecolor=st["background"])
        plt.close(fig)
        print(f"Slika: {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
