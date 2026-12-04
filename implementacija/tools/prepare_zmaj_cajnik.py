#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Priprema modela za scenarije S10 (zmaj) i S11 (cajnik): models/zmaj.stl i models/cajnik.stl.

    pip install numpy scipy trimesh fast-simplification rtree
    python tools/prepare_zmaj_cajnik.py                    # skine izvorne modele i napravi oba
    python tools/prepare_zmaj_cajnik.py --dragon xyzrgb_dragon.obj --teapot teapot.obj

Izvori (javni modeli, preuzimaju se sa GitHub-a ako nisu zadani):
  - zmaj:   Stanford "xyzrgb_dragon" (Stanford 3D Scanning Repository, slobodno za istrazivanje/nastavu),
            kopija u alecjacobson/common-3d-test-models
  - cajnik: Utah teapot (Martin Newell, 1975), ista kopija

Sta se radi (solver trazi ZATVORENU mrezu, jer unutrasnjost odredjuje brojem namotaja, vidi MeshVoxelizer.cpp):
  zmaj    ostavi najvecu povezanu komponentu (izbaci zalutale trouglove), pojednostavi na 40 000 trouglova
          (quadric decimation), provjeri da je mreza i dalje zatvorena.
  cajnik  originalna povrs je OTVORENA (rub tijela, donja strana poklopca, krajevi rucke i sipke, otvor sipke);
          svaka rupa se zatvori lepezom trouglova. Tijelo, poklopac, rucka i sipka ostaju zasebni zatvoreni
          dijelovi koji se preklapaju; unija se dobija brojem namotaja, pa preklapanje ne smeta.
  oba     rotacija tako da je osa "gore" = z (model je y-up: (x, y, z) -> (x, -z, y)), zmaj se jos zaokrene
          oko z za DRAGON_YAW_DEG (glava gleda dijagonalno kroz kutiju, pa ima vise mjesta ispred usta i
          moze biti veci), centar ogradjujuceg kvadra u ishodistu i najveca dimenzija tacno 1. Zato je
          polozaj tacke iz fajla u simulaciji
              p_sim = (cx, cy, cz) + size * p_fajl
          gdje su cx, cy, cz, size iz cfg.mesh. Isto pravilo koristi makeScenario() za izvor dima.
  boje    pored .stl (za rjesavac) pise i models/zmaj_boja.vtp i models/cajnik_boja.vtp: ista mreza u istim
          koordinatama, sa glatkim normalama i bojom po vrhu (niz "rgb", 0-255). Samo za prikaz
          (src/paraview_zmaj_cajnik.py); bez tekstura, pa ParaView crta boje direktno (MapScalars = 0).
          zmaj:   ledja tamnozelena, trbuh i donja strana zlatno-smedja, unutrasnjost usta tamnocrvena
          cajnik: crvena glazura, zlatna dugmad na poklopcu i zlatni rub, tamna rucka

Na kraju ispisuje sidra (usta zmaja, otvor sipke cajnika) u koordinatama fajla; ista sidra su u SimConfig.cpp.
"""
from __future__ import annotations

import argparse
import base64
import json
import struct
import urllib.request
from pathlib import Path

import numpy as np
import trimesh

BASE = "https://raw.githubusercontent.com/alecjacobson/common-3d-test-models/master/data/"
DRAGON_URL, TEAPOT_URL = BASE + "xyzrgb_dragon.obj", BASE + "teapot.obj"
DRAGON_FACES = 40000

# Sidra u koordinatama izvornih modela (y gore). Odredjena iz presjeka i udaljenosti do povrsi (vidi dolje).
#  zmaj:   duboko u ustima, izmedju gornje i donje vilice i iza obraza (~9 jedinica iza ranijeg sidra
#          (90, 13, 9), koje je bilo skoro na liniji usana pa se izvor vidio); osa usta ide naprijed (+x)
#          i malo nadole
#  cajnik: sredina otvora sipke (krug u ravni y = 2.4), sipka na kraju ide gore i malo od tijela (+x)
DRAGON_MOUTH = np.array([81.3, 14.9, 8.3])
DRAGON_MOUTH_DIR = np.array([1.0, -0.12, 0.0])
DRAGON_YAW_DEG = 45.0     # rotacija oko z (poslije y -> z): glava gleda prema uglu (+x, +y) kutije
TEAPOT_SPOUT = np.array([3.0, 2.46, 0.0])
TEAPOT_SPOUT_DIR = np.array([0.30, 1.0, 0.0])


def fetch(path: str | None, url: str, name: str) -> Path:
    if path:
        return Path(path)
    dst = Path(__file__).resolve().parent / "_download" / name
    if not dst.exists():
        dst.parent.mkdir(exist_ok=True)
        print(f"Preuzimam {url}")
        urllib.request.urlretrieve(url, dst)
    return dst


def y_up_to_z_up(mesh: trimesh.Trimesh) -> np.ndarray:
    """(x, y, z) -> (x, -z, y): rotacija +90 stepeni oko x (zadrzava orijentaciju trouglova)."""
    return np.array([[1, 0, 0], [0, 0, -1], [0, 1, 0]], dtype=float)


def yaw(deg: float) -> np.ndarray:
    t = np.radians(deg)
    return np.array([[np.cos(t), -np.sin(t), 0], [np.sin(t), np.cos(t), 0], [0, 0, 1]], dtype=float)


def normalise(mesh: trimesh.Trimesh, anchors: dict[str, np.ndarray], yaw_deg: float = 0.0):
    """z gore, (zaokret oko z), centar kvadra u 0, najveca dimenzija 1. Vraca (mreza, sidra u novim koordinatama)."""
    R = yaw(yaw_deg) @ y_up_to_z_up(mesh)
    v = mesh.vertices @ R.T
    lo, hi = v.min(0), v.max(0)
    centre, scale = 0.5 * (lo + hi), float((hi - lo).max())
    out = trimesh.Trimesh((v - centre) / scale, mesh.faces, process=False)
    new = {k: ((R @ a) - centre) / scale if k.endswith("pos") else (R @ a) / np.linalg.norm(a) for k, a in anchors.items()}
    return out, new


def prepare_dragon(src: Path):
    raw = trimesh.load(src, process=False, force="mesh")
    raw.merge_vertices()
    big = max(raw.split(only_watertight=False), key=lambda p: len(p.faces))     # izbaci zalutale trouglove
    import fast_simplification as fs
    v, f = fs.simplify(np.asarray(big.vertices, float), np.asarray(big.faces, np.int64), target_count=DRAGON_FACES, agg=5)
    mesh = trimesh.Trimesh(v, f, process=True)
    if not mesh.is_watertight:
        raise SystemExit("Pojednostavljeni zmaj nije zatvoren; promijeni DRAGON_FACES.")
    # provjera sidra: tacka mora biti u slobodnom prostoru, s dovoljno mjesta oko sebe
    from scipy import ndimage as ndi
    pitch = 0.5
    vox = mesh.voxelized(pitch).fill()
    free = ndi.distance_transform_edt(~vox.matrix) * pitch
    idx = tuple(np.round((DRAGON_MOUTH - vox.transform[:3, 3]) / pitch).astype(int))
    clearance = float(free[idx])
    if vox.matrix[idx] or clearance < 3.0:
        raise SystemExit(f"Sidro usta nije u slobodnom prostoru (razmak {clearance:.1f}).")
    print(f"zmaj: {len(mesh.faces)} trouglova, zatvoren, razmak sidra do povrsi {clearance:.1f} (od ~200 duzine)")
    out, an = normalise(mesh, {"pos": DRAGON_MOUTH, "dir": DRAGON_MOUTH_DIR}, DRAGON_YAW_DEG)
    return out, an, dragon_colours(out, an["pos"])


def cap_open_loops(mesh: trimesh.Trimesh) -> trimesh.Trimesh:
    """Svaku rupu (zatvorenu petlju otvorenih ivica) zatvori lepezom oko centra petlje."""
    f = mesh.faces
    e = np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
    key = np.sort(e, axis=1)
    uniq, inv, cnt = np.unique(key, axis=0, return_inverse=True, return_counts=True)
    open_edges = e[cnt[inv.ravel()] == 1]                       # u smjeru u kom ih trougao ima
    nxt = {int(a): int(b) for a, b in open_edges}
    verts = [np.asarray(mesh.vertices)]
    new_faces, seen, nv = [], set(), len(mesh.vertices)
    for start in list(nxt):
        if start in seen:
            continue
        loop, cur = [], start
        while cur not in seen:
            seen.add(cur)
            loop.append(cur)
            cur = nxt[cur]
        centre = mesh.vertices[loop].mean(0)
        verts.append(centre[None])
        for a, b in zip(loop, loop[1:] + loop[:1]):
            new_faces.append([nv, b, a])                         # suprotan smjer od susjednog trougla
        nv += 1
    out = trimesh.Trimesh(np.vstack(verts), np.vstack([f, new_faces]), process=False)
    return out


def prepare_teapot(src: Path):
    raw = trimesh.load(src, process=False, force="mesh")
    raw.merge_vertices()
    parts = []
    for p in raw.split(only_watertight=False):                   # tijelo, poklopac, rucka, sipka
        p = cap_open_loops(p)
        if not p.is_watertight:
            raise SystemExit("Dio cajnika se nije dao zatvoriti.")
        if p.volume < 0:                                         # normale prema unutra: okreni
            p.invert()
        parts.append(p)
    mesh = trimesh.util.concatenate(parts)
    print(f"cajnik: {len(parts)} zatvorena dijela, {len(mesh.faces)} trouglova, zapremine " +
          ", ".join(f"{p.volume:.2f}" for p in parts))
    part_of_vertex = np.concatenate([np.full(len(p.vertices), i) for i, p in enumerate(parts)])
    out, an = normalise(mesh, {"pos": TEAPOT_SPOUT, "dir": TEAPOT_SPOUT_DIR})
    return out, an, teapot_colours(out, part_of_vertex, [p.volume for p in parts])


# ---------------------------------------------------------------------------------------------------------
# Boje za prikaz (samo .vtp; rjesavac ih ne koristi)

def smooth_normals(mesh: trimesh.Trimesh) -> np.ndarray:
    """Normale po vrhu (prosjek normala susjednih trouglova, tezinski po povrsini)."""
    return np.asarray(mesh.vertex_normals, float)


def smoothstep(a: float, b: float, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def mix(c0, c1, t):
    return np.asarray(c0)[None] * (1.0 - t[:, None]) + np.asarray(c1)[None] * t[:, None]


def dragon_colours(mesh: trimesh.Trimesh, mouth: np.ndarray) -> np.ndarray:
    v, n = np.asarray(mesh.vertices), smooth_normals(mesh)
    back, belly, bone = (0.06, 0.36, 0.20), (0.86, 0.64, 0.26), (0.92, 0.86, 0.70)
    col = mix(belly, back, smoothstep(-0.55, -0.05, n[:, 2]))
    # tamnije pri dnu (sjena prema podu)
    z = (v[:, 2] - v[:, 2].min()) / np.ptp(v[:, 2])
    col *= (0.70 + 0.30 * smoothstep(0.0, 0.5, z))[:, None]
    # rogovi, siljci na ledjima, kandze i zubi: tanki dijelovi (zraka iz vrha prema unutra brzo izadje
    # na drugu stranu) dobiju boju kosti
    origins = v - 1e-4 * n
    thick = np.full(len(v), 1.0)
    for s in range(0, len(v), 2000):                       # u dijelovima (cijeli skup trazi puno memorije)
        hits, rays, _ = mesh.ray.intersects_location(origins[s:s + 2000], -n[s:s + 2000], multiple_hits=False)
        thick[s + rays] = np.linalg.norm(hits - origins[s + rays], axis=1)
    col = mix(col, bone, smoothstep(0.022, 0.010, thick))
    # unutrasnjost usta: vrhovi blizu sidra cija normala gleda prema sidru
    to_mouth = mouth[None] - v
    dist = np.linalg.norm(to_mouth, axis=1)
    facing = np.einsum("ij,ij->i", n, to_mouth / np.maximum(dist, 1e-9)[:, None])
    inner = smoothstep(0.075, 0.035, dist) * smoothstep(0.0, 0.4, facing)
    col = mix(col, (0.45, 0.06, 0.05), inner)
    return np.clip(col, 0.0, 1.0)


def teapot_colours(mesh: trimesh.Trimesh, part: np.ndarray, volumes: list[float]) -> np.ndarray:
    """Dijelovi po zapremini: najveci je tijelo; sipka i rucka su uski dijelovi sa strane (x > 0 sipka,
    x < 0 rucka), poklopac je dio na vrhu."""
    v, n = np.asarray(mesh.vertices), smooth_normals(mesh)
    order = np.argsort(volumes)[::-1]
    body = order[0]
    centres = {i: v[part == i].mean(0) for i in range(len(volumes))}
    rest = [i for i in order[1:]]
    lid = max(rest, key=lambda i: centres[i][2])
    others = [i for i in rest if i != lid]
    spout = max(others, key=lambda i: centres[i][0])
    handle = min(others, key=lambda i: centres[i][0])
    red, gold, dark = (0.62, 0.10, 0.08), (0.86, 0.66, 0.24), (0.16, 0.10, 0.08)
    col = np.tile(np.asarray(red, float), (len(v), 1))
    # glazura: svjetlije gore, tamnije pri dnu
    z = (v[:, 2] - v[:, 2].min()) / np.ptp(v[:, 2])
    col *= (0.75 + 0.35 * z)[:, None]
    col[part == handle] = dark
    lid_v = part == lid
    zl = v[lid_v, 2]
    knob = smoothstep(zl.min() + 0.70 * np.ptp(zl), zl.min() + 0.80 * np.ptp(zl), zl)
    col[lid_v] = mix(col[lid_v], gold, knob)
    body_v = part == body
    zb = v[body_v, 2]
    rim = smoothstep(zb.max() - 0.035, zb.max() - 0.015, zb)       # zlatni rub oko otvora tijela
    col[body_v] = mix(col[body_v], gold, rim)
    print(f"  boje cajnika: tijelo {body}, poklopac {lid}, sipka {spout}, rucka {handle}")
    return np.clip(col, 0.0, 1.0)


def write_vtp(path: Path, mesh: trimesh.Trimesh, rgb: np.ndarray) -> None:
    """PolyData (.vtp, XML, binarno base64) sa nizovima "rgb" (UInt8, 3) i "Normals" (Float32, 3)."""
    v = np.asarray(mesh.vertices, np.float32)
    f = np.asarray(mesh.faces, np.int32)
    nrm = smooth_normals(mesh).astype(np.float32)
    col = np.round(rgb * 255.0).astype(np.uint8)

    def blob(a: np.ndarray) -> str:
        raw = np.ascontiguousarray(a).tobytes()
        return base64.b64encode(struct.pack("<I", len(raw)) + raw).decode("ascii")

    xml = f"""<?xml version="1.0"?>
<VTKFile type="PolyData" version="1.0" byte_order="LittleEndian" header_type="UInt32">
  <PolyData>
    <Piece NumberOfPoints="{len(v)}" NumberOfPolys="{len(f)}">
      <PointData Normals="Normals" Scalars="rgb">
        <DataArray type="UInt8" Name="rgb" NumberOfComponents="3" format="binary">{blob(col)}</DataArray>
        <DataArray type="Float32" Name="Normals" NumberOfComponents="3" format="binary">{blob(nrm)}</DataArray>
      </PointData>
      <Points>
        <DataArray type="Float32" NumberOfComponents="3" format="binary">{blob(v)}</DataArray>
      </Points>
      <Polys>
        <DataArray type="Int32" Name="connectivity" format="binary">{blob(f.ravel())}</DataArray>
        <DataArray type="Int32" Name="offsets" format="binary">{blob(np.arange(3, 3 * len(f) + 1, 3, dtype=np.int32))}</DataArray>
      </Polys>
    </Piece>
  </PolyData>
</VTKFile>
"""
    path.write_text(xml, encoding="ascii")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dragon")
    ap.add_argument("--teapot")
    ap.add_argument("--out", default=str(Path(__file__).resolve().parent.parent / "models"))
    a = ap.parse_args()
    out = Path(a.out)
    out.mkdir(exist_ok=True)

    anchors = {}
    for name, fn, src in (("zmaj", prepare_dragon, fetch(a.dragon, DRAGON_URL, "xyzrgb_dragon.obj")),
                          ("cajnik", prepare_teapot, fetch(a.teapot, TEAPOT_URL, "teapot.obj"))):
        mesh, an, rgb = fn(src)
        b = mesh.bounds
        assert np.allclose(b[0] + b[1], 0, atol=1e-9) and abs((b[1] - b[0]).max() - 1) < 1e-9
        mesh.export(out / f"{name}.stl")
        write_vtp(out / f"{name}_boja.vtp", mesh, rgb)
        anchors[name] = {"pos": an["pos"].round(5).tolist(), "dir": an["dir"].round(5).tolist(),
                         "extent": (b[1] - b[0]).round(5).tolist()}
        print(f"  -> {out / (name + '.stl')}  ({mesh.is_watertight=}, zapremina {mesh.volume:.5f})")
    print(json.dumps(anchors, indent=2))


if __name__ == "__main__":
    main()
