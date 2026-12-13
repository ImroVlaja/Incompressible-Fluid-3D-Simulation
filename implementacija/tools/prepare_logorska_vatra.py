#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Priprema modela logorske vatre za scenarije S7 i S8 (isti put prikaza kao animirani zmaj S12).

    pip install numpy pillow
    python tools/prepare_logorska_vatra.py                      # models/camp_fire -> models/logorska_vatra
    python tools/prepare_logorska_vatra.py --src models/camp_fire --out models/logorska_vatra

Model: "Camp fire" (https://sketchfab.com/3d-models/camp-fire-abff5851ea734cbfa2d9a025425ae5b9) autora Joe
(https://sketchfab.com/jhepic), CC-BY-4.0. Model nije nas; vidi models/camp_fire/license.txt. Izvor je glTF koji
Sketchfab daje za preuzimanje (raspakovan u models/camp_fire: scene.gltf, scene.bin, textures/).

Sta se pravi (sve u koordinatama simulacije, kutija [0,1]^3, z gore):
  kolizija.stl   prepreka za rjesavac: svi zatvoreni dijelovi modela (kamenje, panjevi, grancice). Ravna ploca
                 pepela unutar kruga nije zatvorena i lezi na tlu, pa se samo crta.
  prikaz.bin     mreza za prikaz u formatu animiranog zmaja (tools/prepare_fatalis.py, AnimatedMesh.h), sa jednim
                 uzorkom: model vatre (materijal 0) i tlo oko vatre (materijal 1, krug poluprecnika GROUND_R).
  meta.txt       uzorak_dt (trazi ga citac) i postavljanje modela.
  textures/vatra.jpg  osnovna boja modela sa "upecenim" zarom: emisiona tekstura iz glTF-a je tamna (u glTF-u se
                 samo dodaje boji), pa se ovdje pojaca i doda osnovnoj boji, da drva u mraku svijetle.
  textures/tlo.jpg    sumsko tlo (proceduralno, ovaj alat): tamna zemlja, borove iglice, grancice, kamencici, mahovina
                 dalje od vatre, pepeo i gar oko kruga; prema rubu kruga tamni, pa se rub stapa sa pozadinom noci.
  vatra.vtp, tlo.vtp  ista mreza kao PolyData sa TCoords, za ParaView (src/paraview_zmaj_cajnik.py).
  license.txt    zasluga autora modela (CC-BY-4.0 trazi navodjenje).

Na kraju ispisuje sidro vatre (izvor dima) u koordinatama simulacije; isto je u setupCamp() u src/SimConfig.cpp.
"""
from __future__ import annotations

import argparse
import base64
import json
import shutil
import struct
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent

# Postavljanje: najveca vodoravna dimenzija modela (krug kamenja) je SIZE metara; sredina ogradjujuceg kvadra je pri
# (CX, CY), a donja strana kamenja (z = -35.4 u jedinicama modela, poslije y -> z) na podu kutije.
SIZE = 0.50
CX, CY = 0.30, 0.50
Z_BASE_MODEL = -35.4
GROUND_R = 0.80           # poluprecnik teksturisanog tla oko vatre [m] (samo prikaz)
GROUND_FAR = 6.0          # tlo se dalje nastavlja tamno do ovog poluprecnika (dalek, ravan horizont)
TEX_FIRE = 2048
TEX_GROUND = 2048
EMBER_GAIN = 3.2          # pojacanje emisione teksture prije dodavanja osnovnoj boji


# ---- glTF ---------------------------------------------------------------------------------------------------------

def load_gltf(src: Path):
    g = json.loads((src / "scene.gltf").read_text(encoding="utf-8"))
    buf = (src / g["buffers"][0]["uri"]).read_bytes()

    def acc(i):
        a = g["accessors"][i]
        bv = g["bufferViews"][a["bufferView"]]
        n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
        dt = np.dtype({5126: np.float32, 5125: np.uint32, 5123: np.uint16, 5121: np.uint8}[a["componentType"]])
        off = bv.get("byteOffset", 0) + a.get("byteOffset", 0)
        stride = bv.get("byteStride", 0) or n * dt.itemsize
        arr = np.ndarray((a["count"], n), dtype=dt, buffer=buf, offset=off, strides=(stride, dt.itemsize)).copy()
        return arr if n > 1 else arr[:, 0]

    def local(node):
        if "matrix" in node:
            return np.array(node["matrix"], float).reshape(4, 4).T     # glTF: po kolonama
        m = np.eye(4)
        if "scale" in node:
            m = np.diag(list(node["scale"]) + [1.0]) @ m
        if "rotation" in node:
            x, y, z, w = node["rotation"]
            r = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                          [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                          [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
            rr = np.eye(4)
            rr[:3, :3] = r
            m = rr @ m
        if "translation" in node:
            t = np.eye(4)
            t[:3, 3] = node["translation"]
            m = t @ m
        return m

    pos, uv, tri = [], [], []
    def walk(idx, parent):
        node = g["nodes"][idx]
        world = parent @ local(node)
        if "mesh" in node:
            for prim in g["meshes"][node["mesh"]]["primitives"]:
                p = acc(prim["attributes"]["POSITION"]).astype(float)
                p = (world @ np.c_[p, np.ones(len(p))].T).T[:, :3]
                base = sum(len(q) for q in pos)
                pos.append(p)
                uv.append(acc(prim["attributes"]["TEXCOORD_0"]).astype(float))
                tri.append(acc(prim["indices"]).reshape(-1, 3).astype(np.int64) + base)
        for c in node.get("children", []):
            walk(c, world)
    for root in g["scenes"][g.get("scene", 0)]["nodes"]:
        walk(root, np.eye(4))
    p = np.concatenate(pos)
    p = np.c_[p[:, 0], -p[:, 2], p[:, 1]]                   # glTF je y gore -> z gore
    t = np.concatenate(uv)
    t[:, 1] = 1.0 - t[:, 1]                                 # glTF: v od vrha slike; VTK: od dna
    mat = g["materials"][0]
    imgs = [im["uri"] for im in g["images"]]
    tex = {
        "base": imgs[g["textures"][mat["pbrMetallicRoughness"]["baseColorTexture"]["index"]]["source"]],
        "emissive": imgs[g["textures"][mat["emissiveTexture"]["index"]]["source"]] if "emissiveTexture" in mat else None,
    }
    return p, t, np.concatenate(tri), tex


def components(tris: np.ndarray, npts: int, pos: np.ndarray) -> np.ndarray:
    """Oznaka povezanog dijela po trouglu (tacke se spajaju po polozaju: glTF cijepa tacke na sivovima teksture)."""
    key = np.round(pos / (1e-6 * np.ptp(pos, axis=0).max()), 0).astype(np.int64)
    _, weld = np.unique(key, axis=0, return_inverse=True)
    weld = weld.ravel()
    parent = np.arange(weld.max() + 1)

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a
    for a, b, c in weld[tris]:
        ra, rb, rc = find(a), find(b), find(c)
        parent[rb] = ra
        parent[find(rc)] = ra
    roots = np.array([find(a) for a in range(len(parent))])
    return roots[weld[tris[:, 0]]]


def is_closed(tris: np.ndarray, pos: np.ndarray) -> bool:
    key = np.round(pos / (1e-6 * np.ptp(pos, axis=0).max()), 0).astype(np.int64)
    _, weld = np.unique(key, axis=0, return_inverse=True)
    t = weld.ravel()[tris]
    e = np.sort(np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]]), axis=1)
    _, cnt = np.unique(e, axis=0, return_counts=True)
    return bool(np.all(cnt == 2))


# ---- teksture ------------------------------------------------------------------------------------------------------

def fire_texture(src: Path, tex: dict, out: Path) -> None:
    base = Image.open(src / tex["base"]).convert("RGB").resize((TEX_FIRE, TEX_FIRE), Image.LANCZOS)
    b = np.asarray(base, np.float32) / 255.0
    if tex["emissive"]:
        em = Image.open(src / tex["emissive"]).convert("RGB").resize((TEX_FIRE, TEX_FIRE), Image.LANCZOS)
        e = np.asarray(em, np.float32) / 255.0
        e = np.clip(e * EMBER_GAIN, 0.0, 1.0)
        # topliji zar: crveni kanal se prelije u zeleni (narandzasto), kao zar koji tinja
        e[..., 1] = np.maximum(e[..., 1], 0.45 * e[..., 0] ** 1.5)
        b = 1.0 - (1.0 - b) * (1.0 - e)                     # "screen": svijetlo se dodaje bez tvrdog odsijecanja
    Image.fromarray(np.uint8(np.clip(b, 0, 1) * 255 + 0.5)).save(out, quality=90)


def fbm(size: int, rng: np.random.Generator, octaves=(8, 16, 32, 64, 128, 256), weights=None) -> np.ndarray:
    """Sum u vise razmjera (vrijednosti 0..1): nasumicna mreza za svaku oktavu, bikubicno uvecana."""
    weights = weights or [1.0 / (i + 1) ** 0.9 for i in range(len(octaves))]
    acc = np.zeros((size, size), np.float32)
    for o, w in zip(octaves, weights):
        small = Image.fromarray(np.float32(rng.random((o, o))), mode="F")
        acc += w * np.asarray(small.resize((size, size), Image.BICUBIC), np.float32)
    acc -= acc.min()
    return acc / max(acc.max(), 1e-6)


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def ground_texture(out: Path, ring_r: float, seed: int = 7) -> None:
    """Sumsko tlo oko vatre. Tekstura pokriva kvadrat [-GROUND_R, GROUND_R]^2 oko sredine vatre."""
    n = TEX_GROUND
    rng = np.random.default_rng(seed)
    px = 2.0 * GROUND_R / n                                  # metara po pikselu
    yy, xx = np.mgrid[0:n, 0:n]
    x = (xx + 0.5) * px - GROUND_R
    y = GROUND_R - (yy + 0.5) * px
    r = np.hypot(x, y)

    soil_dark, soil_light = np.array([0.20, 0.15, 0.10]), np.array([0.40, 0.31, 0.20])
    n1, n2, n3 = fbm(n, rng), fbm(n, rng, (4, 8, 16)), fbm(n, rng, (64, 128, 256, 512))
    col = soil_dark + (soil_light - soil_dark) * (0.35 * n1 + 0.65 * n3)[..., None] ** 1.2
    # mahovina i trava u mrljama, samo dalje od vatre (blizu je tlo izgorjelo i utabano)
    moss = smoothstep(0.55, 0.75, n2) * smoothstep(ring_r * 1.6, ring_r * 2.4, r)
    moss_col = np.array([0.16, 0.22, 0.09]) + np.array([0.08, 0.10, 0.03]) * n3[..., None]
    col = col * (1 - moss[..., None]) + moss_col * moss[..., None]
    # pepeo i gar: svijetlo sivi pepeo tik uz kamenje, tamna gar nesto dalje
    ash = smoothstep(ring_r * 1.30, ring_r * 0.95, r + 0.04 * (n2 - 0.5)) * (0.5 + 0.5 * n3)
    soot = smoothstep(ring_r * 2.0, ring_r * 1.1, r + 0.06 * (n1 - 0.5)) * (0.5 + 0.5 * n1)
    col = col * (1 - 0.65 * soot[..., None])
    col = col * (1 - ash[..., None]) + (np.array([0.27, 0.26, 0.25]) * (0.45 + 0.7 * n3[..., None] ** 2)) * ash[..., None]
    img = Image.fromarray(np.uint8(np.clip(col, 0, 1) * 255)).convert("RGBA")

    over = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(over)
    r_px = ring_r / px

    def far_from_fire(cx, cy, k=1.05):
        return np.hypot(cx - n / 2, cy - n / 2) > k * r_px

    # borove iglice: kratke tanke crte, smede do narandzaste, gusce dalje od vatre
    for _ in range(60000):
        cx, cy = rng.uniform(0, n, 2)
        if not far_from_fire(cx, cy, 1.0 + 0.6 * rng.random()):
            continue
        a, ln = rng.uniform(0, np.pi), rng.uniform(12, 30)
        c = np.array([0.42, 0.27, 0.13]) * rng.uniform(0.55, 1.15) + rng.normal(0, 0.03, 3)
        dx, dy = 0.5 * ln * np.cos(a), 0.5 * ln * np.sin(a)
        d.line([(cx - dx, cy - dy), (cx + dx, cy + dy)], fill=tuple(np.uint8(np.clip(c, 0, 1) * 255)) + (170,),
               width=2 if rng.random() < 0.3 else 1)
    # grancice
    for _ in range(500):
        cx, cy = rng.uniform(0, n, 2)
        if not far_from_fire(cx, cy, 1.1):
            continue
        a, ln = rng.uniform(0, np.pi), rng.uniform(40, 140)
        pts = [(cx, cy)]
        for _ in range(4):
            a += rng.normal(0, 0.25)
            pts.append((pts[-1][0] + ln / 4 * np.cos(a), pts[-1][1] + ln / 4 * np.sin(a)))
        c = np.array([0.24, 0.16, 0.10]) * rng.uniform(0.7, 1.2)
        d.line(pts, fill=tuple(np.uint8(np.clip(c, 0, 1) * 255)) + (220,), width=int(rng.integers(2, 5)))
    # kamencici: nepravilni, tamno sivo-smedji, rijetki (ne u pepelu)
    for _ in range(700):
        cx, cy = rng.uniform(0, n, 2)
        if not far_from_fire(cx, cy, 1.3):
            continue
        rad = rng.uniform(2.0, 7.0) * (1.0 + 1.5 * (rng.random() < 0.08))
        g0 = rng.uniform(0.17, 0.33)
        tint = np.array([1.0, 0.96, 0.90]) * g0
        k = int(rng.integers(5, 9))
        ang = np.sort(rng.uniform(0, 2 * np.pi, k))
        poly = [(cx + rad * rng.uniform(0.7, 1.1) * np.cos(a), cy + rad * rng.uniform(0.6, 0.95) * np.sin(a)) for a in ang]
        d.polygon(poly, fill=tuple(np.uint8(tint * 255)) + (225,))
        d.line(poly + poly[:1], fill=(18, 15, 12, 140), width=1)
    # suho lisce: male tamne mrlje
    for _ in range(2500):
        cx, cy = rng.uniform(0, n, 2)
        if not far_from_fire(cx, cy, 1.4):
            continue
        rad = rng.uniform(4, 10)
        a = rng.uniform(0, np.pi)
        c = np.array([0.35, 0.20, 0.08]) * rng.uniform(0.5, 1.1)
        poly = [(cx + rad * np.cos(a + t) * (1.0 if k % 2 == 0 else 0.45), cy + rad * np.sin(a + t) * (1.0 if k % 2 == 0 else 0.45))
                for k, t in enumerate(np.linspace(0, 2 * np.pi, 9)[:-1])]
        d.polygon(poly, fill=tuple(np.uint8(np.clip(c, 0, 1) * 255)) + (200,))
    over = over.filter(ImageFilter.GaussianBlur(0.6))
    img = Image.alpha_composite(img, over).convert("RGB")

    a = np.asarray(img, np.float32) / 255.0
    a *= (0.85 + 0.3 * fbm(n, rng, (16, 32, 64)))[..., None]     # neravnomjerno osvjetljenje (udubljenja, sjene)
    a *= smoothstep(GROUND_R, 0.55 * GROUND_R, r)[..., None] ** 1.1   # rub kruga se gubi u mraku
    Image.fromarray(np.uint8(np.clip(a, 0, 1) * 255)).save(out, quality=90)


# ---- izlazni fajlovi -----------------------------------------------------------------------------------------------

def ground_mesh(cx: float, cy: float, rings: int = 40, segs: int = 96, far_rings: int = 8):
    """Krug tla na z = 0 (gusta mreza, da svjetlo vatre na tlu bude glatko); uv preko kvadrata [-R, R]^2.
    Izvan R tlo se nastavlja do GROUND_FAR u mrak (uv na crnom uglu teksture), pa je horizont dalek i ravan umjesto
    zakrivljenog ruba kruga koji bi odavao "maketu"."""
    pts, uv = [(cx, cy, 0.0)], [(0.5, 0.5)]
    # (poluprecnik, tamno): prsten na R je dvaput, sa uv teksture i sa crnim uv, da trouglovi izmedju teksturisanog i
    # tamnog dijela ne razvlace uv preko cijele teksture
    radii = [(GROUND_R * (i / rings) ** 1.3, False) for i in range(1, rings + 1)]
    radii += [(GROUND_R, True)] + [(GROUND_R * (GROUND_FAR / GROUND_R) ** (i / far_rings), True)
                                   for i in range(1, far_rings + 1)]
    for rr, dark in radii:
        for k in range(segs):
            a = 2 * np.pi * k / segs
            x, y = rr * np.cos(a), rr * np.sin(a)
            pts.append((cx + x, cy + y, 0.0))
            uv.append((0.004, 0.004) if dark else (0.5 + x / (2 * GROUND_R), 0.5 + y / (2 * GROUND_R)))
    tris = []
    for k in range(segs):
        tris.append((0, 1 + k, 1 + (k + 1) % segs))
    for i in range(1, len(radii)):
        if radii[i][1] and not radii[i - 1][1]:
            continue                                  # isti poluprecnik: nema trouglova izmedju dvije kopije
        a0, a1 = 1 + (i - 1) * segs, 1 + i * segs
        for k in range(segs):
            k1 = (k + 1) % segs
            tris += [(a0 + k, a1 + k, a1 + k1), (a0 + k, a1 + k1, a0 + k1)]
    return np.array(pts), np.array(uv), np.array(tris)


def write_stl(path: Path, pos: np.ndarray, tris: np.ndarray) -> None:
    with open(path, "wb") as f:
        f.write(b"FluidSim3D logorska vatra (CC-BY-4.0, Joe / Sketchfab)".ljust(80, b" "))
        f.write(struct.pack("<I", len(tris)))
        for a, b, c in tris:
            pa, pb, pc = pos[a], pos[b], pos[c]
            nrm = np.cross(pb - pa, pc - pa)
            nrm = nrm / (np.linalg.norm(nrm) or 1.0)
            f.write(struct.pack("<12fH", *nrm, *pa, *pb, *pc, 0))


def write_prikaz(path: Path, pos: np.ndarray, uv: np.ndarray, tris: np.ndarray, mat: np.ndarray, textures) -> None:
    with open(path, "wb") as f:
        f.write(b"FATALIS1")
        f.write(struct.pack("<4I", len(pos), len(tris), 1, len(textures)))
        for t in textures:
            raw = t.encode("ascii")
            f.write(struct.pack("<I", len(raw)) + raw)
        f.write(np.asarray(uv, "<f4").tobytes())
        f.write(np.asarray(tris, "<u4").tobytes())
        f.write(np.asarray(mat, np.uint8).tobytes())
        f.write(np.asarray(pos, "<f4").tobytes())


def write_vtp(path: Path, pos: np.ndarray, uv: np.ndarray, tris: np.ndarray) -> None:
    def blob(a: np.ndarray) -> str:
        raw = np.ascontiguousarray(a).tobytes()
        return base64.b64encode(struct.pack("<I", len(raw)) + raw).decode("ascii")
    xml = f"""<?xml version="1.0"?>
<VTKFile type="PolyData" version="1.0" byte_order="LittleEndian" header_type="UInt32">
  <PolyData>
    <Piece NumberOfPoints="{len(pos)}" NumberOfPolys="{len(tris)}">
      <PointData TCoords="uv">
        <DataArray type="Float32" Name="uv" NumberOfComponents="2" format="binary">{blob(np.asarray(uv, '<f4'))}</DataArray>
      </PointData>
      <Points>
        <DataArray type="Float32" NumberOfComponents="3" format="binary">{blob(np.asarray(pos, '<f4'))}</DataArray>
      </Points>
      <Polys>
        <DataArray type="Int32" Name="connectivity" format="binary">{blob(np.asarray(tris, '<i4').ravel())}</DataArray>
        <DataArray type="Int32" Name="offsets" format="binary">{blob(np.arange(3, 3 * len(tris) + 1, 3, dtype='<i4'))}</DataArray>
      </Polys>
    </Piece>
  </PolyData>
</VTKFile>
"""
    path.write_text(xml, encoding="ascii")


def ray_down(pos: np.ndarray, tris: np.ndarray, x: float, y: float) -> float:
    """Najvisa tacka mreze ispod/iznad (x, y) (Moller-Trumbore, zraka odozgo nadolje); -inf ako je nema."""
    o, dvec = np.array([x, y, 10.0]), np.array([0.0, 0.0, -1.0])
    a, b, c = pos[tris[:, 0]], pos[tris[:, 1]], pos[tris[:, 2]]
    e1, e2 = b - a, c - a
    p = np.cross(dvec, e2)
    det = np.einsum("ij,ij->i", e1, p)
    ok = np.abs(det) > 1e-12
    inv = np.where(ok, 1.0 / np.where(ok, det, 1.0), 0.0)
    s = o - a
    u = np.einsum("ij,ij->i", s, p) * inv
    q = np.cross(s, e1)
    v = (q @ dvec) * inv
    t = np.einsum("ij,ij->i", e2, q) * inv
    hit = ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 0)
    return float(10.0 - t[hit].min()) if hit.any() else -np.inf


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--src", default=str(ROOT / "models" / "camp_fire"))
    ap.add_argument("--out", default=str(ROOT / "models" / "logorska_vatra"))
    args = ap.parse_args()
    src, out = Path(args.src), Path(args.out)
    (out / "textures").mkdir(parents=True, exist_ok=True)

    pos, uv, tris, tex = load_gltf(src)
    lo, hi = pos.min(0), pos.max(0)
    ext = max(hi[0] - lo[0], hi[1] - lo[1])
    scale = SIZE / ext
    centre = np.array([0.5 * (lo[0] + hi[0]), 0.5 * (lo[1] + hi[1]), Z_BASE_MODEL])
    sim = (pos - centre) * scale + np.array([CX, CY, 0.0])

    # zatvoreni dijelovi -> kolizija; ravni otvoreni dio (pepeo) samo za prikaz
    lab = components(tris, len(pos), pos)
    closed = np.zeros(len(tris), bool)
    for l in np.unique(lab):
        sel = lab == l
        if is_closed(tris[sel], pos):
            closed[sel] = True
    # Par kamenova je u modelu malo utonulo (do ~8 mm ispod poda): za rjesavac se dno podigne na pod, da mreza ne izlazi
    # iz kutije (fluid_serial bi to javio upozorenjem); prikaz ostaje kakav jeste (tlo na z = 0 sakrije utonuli dio).
    col = sim.copy()
    col[:, 2] = np.maximum(col[:, 2], 0.0005)
    write_stl(out / "kolizija.stl", col, tris[closed])

    # zar (emisiona tekstura) -> sredina vatre: tezisni centar tacaka sa jakom emisijom
    em = np.asarray(Image.open(src / tex["emissive"]).convert("L"), np.float32) / 255.0
    h, w = em.shape
    e = em[((1.0 - np.mod(uv[:, 1], 1.0)) * (h - 1)).astype(int), (np.mod(uv[:, 0], 1.0) * (w - 1)).astype(int)]
    wgt = e * (e > 0.08)
    fire_xy = (sim[:, :2] * wgt[:, None]).sum(0) / wgt.sum()
    top = ray_down(sim, tris[closed], *fire_xy)
    ring_r = 0.5 * SIZE * 0.80                        # unutrasnji rub kruga kamenja (kamenje je ~20 % sirine)

    fire_texture(src, tex, out / "textures" / "vatra.jpg")
    ground_texture(out / "textures" / "tlo.jpg", ring_r)
    gp, guv, gt = ground_mesh(*fire_xy)
    allp = np.concatenate([sim, gp])
    alluv = np.concatenate([uv, guv])
    allt = np.concatenate([tris, gt + len(sim)])
    mat = np.r_[np.zeros(len(tris), np.uint8), np.ones(len(gt), np.uint8)]
    write_prikaz(out / "prikaz.bin", allp, alluv, allt, mat, ["textures/vatra.jpg", "textures/tlo.jpg"])
    write_vtp(out / "vatra.vtp", sim, uv, tris)
    write_vtp(out / "tlo.vtp", gp, guv, gt)
    (out / "meta.txt").write_text(
        "model Camp fire (Joe, Sketchfab, CC-BY-4.0)\nuzoraka 1\nuzorak_dt 1.0\n"
        f"scale {scale:.8f}\noffset {CX} {CY} 0.0\nsredina_vatre {fire_xy[0]:.5f} {fire_xy[1]:.5f}\n"
        f"vrh_drva {top:.5f}\nprecnik_kruga {SIZE}\ntlo_r {GROUND_R}\n", encoding="ascii")
    lic = src / "license.txt"
    if lic.exists():
        shutil.copy(lic, out / "license.txt")

    used = np.unique(tris[closed])
    lo2, hi2 = col[used].min(0), col[used].max(0)
    print("kolizija: %d trouglova (od %d), kvadar %s - %s" % (closed.sum(), len(tris), lo2.round(3), hi2.round(3)))
    print("prikaz:   %d tacaka, %d trouglova (vatra + tlo)" % (len(allp), len(allt)))
    print("sidro vatre (sredina zara): x = %.4f, y = %.4f; vrh drva iznad nje z = %.4f" % (fire_xy[0], fire_xy[1], top))


if __name__ == "__main__":
    main()
