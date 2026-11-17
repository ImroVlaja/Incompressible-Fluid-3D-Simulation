# -*- coding: utf-8 -*-
"""Priprema sobe iz .glb modela za scenarij S9 (soba + hodnik, dim ulazi kroz vrata).

Iz jednog .glb fajla pravi dvije stvari, obje vec u koordinatama simulacije (kutija [0,1]^3, z gore):

  models/soba/room_collision.obj   zatvorena mreza za rjesavac (zidovi, plafon, vrata, namjestaj, kanta)
                                   S9 je ucitava sa --mesh-size 1, centar 0.5 (bez skaliranja)
  models/soba/visual/              mreza za prikaz (ParaView / VTK): jedan .vtp po dijelu modela,
                                   teksture (.jpg) i scene.json sa bojama i teksturama

Raspored (jedinice modela, 1 jedinica ~ 10 cm; soba je ~6 x 4.6 x 2.6 m):
  - soba se zaokrene oko vertikale tako da zidovi budu paralelni osama (u modelu je nagnuta ~2.3 stepena);
  - lijevo od zida sa vratima je dodan hodnik sirine CORRIDOR_W; hodnik ide od kraja kutije (iza zadnjeg
    zida sobe) do malo iza vrata (CORRIDOR_END_Z), gdje je zatvoren zidom: dim iz hodnika nema kud nego
    u sobu (sa hodnikom cijelom duzinom vecina dima je otisla u prednji dio hodnika);
  - na kraju hodnika (iza zadnjeg zida) stoji kanta iz koje izlazi dim; izvor u S9 je tik iznad nje;
  - plafon sobe i hodnika je na visini vrha zidova; sve iznad je cvrsto (u prikazu se ne crta, pa se
    u sobu vidi odozgo i sprijeda, kao u presjeku);
  - prednja i desna strana sobe nemaju zid u modelu: tu su zidovi kutije simulacije (nevidljivi).

Pokretanje (obicni python; treba: numpy, trimesh, scipy, scikit-image, pillow, vtk):
    pip install numpy trimesh scipy scikit-image pillow vtk
    python tools/prepare_room.py models/soba/simple_sias_room.glb
Skripta ispise kljucne mjere (vrata, izvor) u koordinatama simulacije; vrijednosti za S9 u
SimConfig.cpp su prepisane odatle.

Model: "Simple Sia's Room" (EnyongSia, Sketchfab), licenca CC-BY-4.0.
"""
import argparse
import json
import os
import sys

import numpy as np
import trimesh
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

# ----------------------------------------------------------------------------------------------
# Mjere sobe poslije poravnanja (jedinice modela; x desno, y gore, z prema kameri), procitane iz modela
FLOOR_TOP = 0.57          # pod (plocice); trake plocica uz zidove idu do 1.42
WALL_TOP = 27.70          # vrh zidova = plafon
WALL_X0, WALL_X1 = -29.09, -27.80     # lijevi zid (sa vratima i prozorom)
BACK_Z0, BACK_Z1 = -24.95, -23.10     # zadnji zid
ROOM_X1 = 29.05           # desni (otvoreni) rub poda
ROOM_Z1 = 23.11           # prednji (otvoreni) rub poda
DOOR_Z0, DOOR_Z1 = -21.50, -11.80     # otvor vrata po z
DOOR_TOP = 26.40          # vrh otvora: krilo vrata ide do 22.3, iznad je resetka za ventilaciju (propusta dim)

CORRIDOR_W = 14.0         # sirina hodnika
CORRIDOR_END_Z = -9.5     # unutrasnja strana zida na prednjem kraju hodnika (izmedju vrata i prozora)
WALL_T = 1.3              # debljina dodatih zidova (samo prikaz)
BIN = dict(z=-36.0, r=2.2, h=5.5)     # kanta sa dimom, u sredini hodnika po x

# Dijelovi modela koji ulaze u mrezu za rjesavac kao prepreke (ostalo je sitno ili na zidu)
COLLISION_OBJECTS = {
    "Object_7": "hull",      # krilo vrata (otvoreno)
    "Object_20": "voxel",    # dva stola
    "Object_5": "voxel",     # dusek na stolu
    "Object_33": "voxel",    # polica (okvir)
    "Object_12": "voxel", "Object_13": "voxel", "Object_14": "voxel",   # letve i ploca police
}
VOXEL_PITCH = 0.4         # rezolucija za pretvaranje namjestaja u zatvorenu povrs

# ----------------------------------------------------------------------------------------------
X_MIN = WALL_X0 - CORRIDOR_W          # unutrasnja strana vanjskog zida hodnika = x = 0 u simulaciji
L = ROOM_X1 - X_MIN                   # stranica kutije simulacije u jedinicama modela
Z_MIN = ROOM_Z1 - L                   # kraj hodnika (iza sobe)
BIN_X = 0.5 * (X_MIN + WALL_X0)


def to_sim(p):
    """jedinice modela (x, y gore, z) -> simulacija [m] (X, Y, Z gore), kutija [0,1]^3."""
    p = np.asarray(p, dtype=np.float64)
    out = np.empty_like(p)
    out[..., 0] = (p[..., 0] - X_MIN) / L
    out[..., 1] = (ROOM_Z1 - p[..., 2]) / L
    out[..., 2] = (p[..., 1] - FLOOR_TOP) / L
    return out


def align_matrix(scene):
    """Rotacija oko y (i pomak) koja poravna pod sobe sa osama (orijentisani kvadar poda)."""
    T, g = scene.graph["Object_3"]
    floor = scene.geometry[g].copy()
    floor.apply_transform(T)
    T2, _ = trimesh.bounds.oriented_bounds_2D(floor.vertices[:, [0, 2]])
    c, s = T2[0, 0], T2[1, 0]
    M = np.eye(4)
    M[0, 0], M[0, 2], M[2, 0], M[2, 2] = c, -s, s, c
    M[0, 3], M[2, 3] = T2[0, 2], T2[1, 2]
    return M


def box(lo, hi):
    """Zatvoren kvadar (normale prema van) u jedinicama modela."""
    lo, hi = np.asarray(lo, float), np.asarray(hi, float)
    b = trimesh.creation.box(extents=hi - lo)
    b.apply_translation(0.5 * (lo + hi))
    return b


def cylinder(center_xz, r, y0, y1, sections=40):
    c = trimesh.creation.cylinder(radius=r, height=y1 - y0, sections=sections)
    c.apply_transform(trimesh.transformations.rotation_matrix(-np.pi / 2, [1, 0, 0]))   # osa z -> y
    c.apply_translation([center_xz[0], 0.5 * (y0 + y1), center_xz[1]])
    return c


def outward(m):
    m = m.copy()
    if m.volume < 0:
        m.invert()
    return m


def voxel_closed(mesh, pitch):
    """Povrs -> vokseli (popunjene zatvorene supljine) -> marching cubes: uvijek zatvorena mreza.
    Pod je dno kutije simulacije, pa se vokseli ispod poda (noge stolova idu malo ispod) izbace, a donja
    ravan dobijene povrsi se spusti tacno na pod."""
    from scipy import ndimage
    from skimage import measure
    vg = mesh.voxelized(pitch)
    mat = ndimage.binary_fill_holes(vg.matrix)
    origin = vg.transform[:3, 3]                       # centar voksela (0, 0, 0)
    below = origin[1] + pitch * np.arange(mat.shape[1]) < FLOOR_TOP
    mat[:, below, :] = False
    mat = np.pad(mat, 1)
    verts, faces, _, _ = measure.marching_cubes(mat.astype(np.float32), 0.5)
    verts = (verts - 1.0) * pitch + origin
    if below.any():
        bottom = verts[:, 1] < verts[:, 1].min() + 1e-6 * pitch
        verts[bottom, 1] = FLOOR_TOP
    return outward(trimesh.Trimesh(verts, faces, process=True))


# ----------------------------------------------------------------------------------------------
def srgb(rgb_linear):
    return [float(np.clip(c, 0, 1) ** (1 / 2.2)) for c in rgb_linear]


def write_vtp(path, verts, faces, normals=None, uv=None, rgb=None):
    from vtkmodules.util import numpy_support as ns
    from vtkmodules.vtkCommonCore import vtkPoints
    from vtkmodules.vtkCommonDataModel import vtkCellArray, vtkPolyData
    from vtkmodules.vtkIOXML import vtkXMLPolyDataWriter

    pd = vtkPolyData()
    pts = vtkPoints()
    pts.SetData(ns.numpy_to_vtk(np.ascontiguousarray(verts, dtype=np.float32), deep=1))
    pd.SetPoints(pts)
    offsets = np.arange(0, 3 * len(faces) + 1, 3, dtype=np.int64)
    cells = vtkCellArray()
    cells.SetData(ns.numpy_to_vtkIdTypeArray(offsets, deep=1),
                  ns.numpy_to_vtkIdTypeArray(np.ascontiguousarray(faces, dtype=np.int64).ravel(), deep=1))
    pd.SetPolys(cells)
    if normals is not None:
        n = ns.numpy_to_vtk(np.ascontiguousarray(normals, dtype=np.float32), deep=1)
        n.SetName("Normals")
        pd.GetPointData().SetNormals(n)
    if uv is not None:
        t = ns.numpy_to_vtk(np.ascontiguousarray(uv, dtype=np.float32), deep=1)
        t.SetName("TCoords")
        pd.GetPointData().SetTCoords(t)
    if rgb is not None:
        c = ns.numpy_to_vtk(np.ascontiguousarray(rgb, dtype=np.uint8), deep=1)
        c.SetName("rgb")
        pd.GetPointData().AddArray(c)
    w = vtkXMLPolyDataWriter()
    w.SetFileName(path)
    w.SetInputData(pd)
    w.SetDataModeToAppended()
    w.SetCompressorTypeToZLib()
    if not w.Write():
        raise RuntimeError("ne mogu upisati " + path)


BAKE_EDGE = 0.35          # najveca ivica trougla (jedinice modela) za boje po vrhu na teksturisanim dijelovima


def subdivide_attrs(m, uv, nrm, max_edge):
    """Dijeli trouglove dok ivice ne budu <= max_edge; uv i normale se interpoliraju baricentricno.
    Vrhovi se ne dijele izmedju trouglova (teksturni savovi ostaju ispravni)."""
    nv, nf, idx = trimesh.remesh.subdivide_to_size(m.vertices, m.faces, max_edge=max_edge, max_iter=14,
                                                    return_index=True)
    tri_new = nv[nf]                                   # (k, 3, 3)
    orig = m.faces[idx]                                # (k, 3) indeksi originalnog trougla
    tri_old = m.vertices[orig]
    k = len(nf)
    bary = trimesh.triangles.points_to_barycentric(np.repeat(tri_old, 3, axis=0), tri_new.reshape(-1, 3))
    bary = bary.reshape(k, 3, 3)
    uv_new = np.einsum("kij,kjd->kid", bary, uv[orig]).reshape(-1, 2)
    nrm_new = None
    if nrm is not None:
        nn = np.einsum("kij,kjd->kid", bary, nrm[orig]).reshape(-1, 3)
        nrm_new = nn / np.maximum(np.linalg.norm(nn, axis=1, keepdims=True), 1e-12)
    verts = tri_new.reshape(-1, 3)
    # spoji vrhove sa istim polozajem, uv i normalom (dijele se svuda osim na teksturnim savovima)
    key = np.c_[verts, uv_new] if nrm_new is None else np.c_[verts, uv_new, nrm_new]
    _, first, inverse = np.unique(np.round(key, 5), axis=0, return_index=True, return_inverse=True)
    inverse = inverse.ravel()
    faces = inverse.reshape(k, 3)
    return verts[first], faces, uv_new[first], (None if nrm_new is None else nrm_new[first])


def sample_texture(img, uv):
    """Bilinearno uzorkovanje (tekstura se ponavlja); uv kao u VTK-u: v = 0 je donji red slike."""
    h, w, _ = img.shape
    x = np.mod(uv[:, 0], 1.0) * (w - 1)
    y = (1.0 - np.mod(uv[:, 1], 1.0)) * (h - 1)
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    x1, y1 = np.minimum(x0 + 1, w - 1), np.minimum(y0 + 1, h - 1)
    fx, fy = (x - x0)[:, None], (y - y0)[:, None]
    c = (img[y0, x0] * (1 - fx) * (1 - fy) + img[y0, x1] * fx * (1 - fy) +
         img[y1, x0] * (1 - fx) * fy + img[y1, x1] * fx * fy)
    return np.clip(np.rint(c), 0, 255).astype(np.uint8)


# Lagana verzija prikaza (kao assets/dl_*.stl dnevne sobe u mesh grani): nekoliko neprozirnih binarnih STL-ova,
# svaki jedne boje (u zaglavlju "COLOR=r,g,b"), bez tekstura, bez providnih povrsina, oko 15 000 trouglova.
LIGHT_GROUPS = [
    ("pod", ["Object_3", "hodnik_pod"]),
    ("zidovi", ["Object_22", "hodnik_zid_vanjski", "hodnik_zid_kraj", "hodnik_zid_desni"]),
    ("ivice", ["Object_39", "ivica_0", "ivica_1", "ivica_2", "ivica_3", "iza_sobe_pod"]),
    ("vrata", ["Object_7", "Object_21", "Object_10", "Object_19", "Object_38"]),
    ("stolovi", ["Object_20", "Object_5"]),
    ("polica", ["Object_33", "Object_12", "Object_13", "Object_14"]),
    ("kanta", ["kanta"]),
    ("zar", ["kanta_zar"]),
]
LIGHT_MAX_FACES = 1500     # najvise trouglova po dijelu (veci se decimiraju)
LIGHT_SMALL_FACES = 250    # sitni ukrasi na zidu (sat, slika, biljke na slici)


def write_color_stl(path, verts, faces, color):
    import struct
    tri = verts[faces]
    n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    ln = np.linalg.norm(n, axis=1, keepdims=True)
    n = np.where(ln > 0, n / np.where(ln > 0, ln, 1), 0)
    header = ("COLOR=%.3f,%.3f,%.3f OPACITY=1.00" % tuple(color)).encode("ascii")
    rec = np.zeros(len(faces), dtype=[("n", "<f4", 3), ("v", "<f4", (3, 3)), ("a", "<u2")])
    rec["n"], rec["v"] = n, tri
    with open(path, "wb") as f:
        f.write(header.ljust(80, b" "))
        f.write(struct.pack("<I", len(faces)))
        f.write(rec.tobytes())


def decimate(m, target):
    if len(m.faces) <= target:
        return m.vertices, m.faces
    try:
        import fast_simplification
    except ImportError:
        print("  (fast-simplification nije instaliran: %d trouglova ostaje)" % len(m.faces))
        return m.vertices, m.faces
    v, f = fast_simplification.simplify(m.vertices.astype(np.float32), m.faces.astype(np.int32),
                                        target_count=target, agg=5)
    return np.asarray(v, dtype=float), np.asarray(f, dtype=np.int64)


def write_light(parts, out_dir):
    os.makedirs(out_dir, exist_ok=True)
    for old in os.listdir(out_dir):
        if old.endswith(".stl"):
            os.remove(os.path.join(out_dir, old))
    group_of = {n: g for g, names in LIGHT_GROUPS for n in names}
    buckets = {}
    for p in parts:
        if p["opacity"] < 1.0:
            continue                       # bez providnih povrsina (zid na kraju hodnika se izostavi)
        m = p["mesh"]
        small = m.extents.max() < 4.0
        v, f = decimate(m, LIGHT_SMALL_FACES if small else LIGHT_MAX_FACES)
        group = group_of.get(p["name"], "dekor")
        key = (group, tuple(np.round(np.asarray(p["color"]), 2)))
        b = buckets.setdefault(key, ([], [], [0]))
        b[0].append(to_sim(v))
        b[1].append(np.asarray(f) + b[2][0])
        b[2][0] += len(v)
    files, total = [], 0
    counters = {}
    for (group, color), (vs, fs, _) in sorted(buckets.items()):
        i = counters.get(group, 0)
        counters[group] = i + 1
        name = "%s_%d.stl" % (group, i)
        v, f = np.vstack(vs), np.vstack(fs)
        write_color_stl(os.path.join(out_dir, name), v, f, color)
        files.append(dict(file=name, color=[float(c) for c in color], faces=int(len(f))))
        total += len(f)
    with open(os.path.join(out_dir, "lagano.json"), "w", encoding="utf-8") as fjs:
        json.dump(dict(files=files, faces=total), fjs, indent=1)
    return len(files), total


class VisualWriter:
    def __init__(self, out_dir, max_tex):
        self.dir = out_dir
        self.max_tex = max_tex
        self.parts = []
        self.textures = {}
        self.images = {}
        self.light = []
        os.makedirs(out_dir, exist_ok=True)

    def texture(self, img):
        key = id(img)
        if key not in self.textures:
            name = "tex_%02d.jpg" % len(self.textures)
            im = img.convert("RGB")
            if max(im.size) > self.max_tex:
                im.thumbnail((self.max_tex, self.max_tex), Image.LANCZOS)
            im.save(os.path.join(self.dir, name), quality=88)
            self.textures[key] = name
            self.images[name] = np.asarray(Image.open(os.path.join(self.dir, name)).convert("RGB"), dtype=np.float32)
        return self.textures[key]

    def add(self, name, mesh_model, color=(0.8, 0.8, 0.8), texture=None, uv=None, specular=0.1, smooth=True,
            opacity=1.0):
        """mesh_model je u jedinicama modela (poravnat); upisuje se u koordinatama simulacije.
        Dijelovi sa teksturom dobijaju i boju po vrhu (niz "rgb", tekstura uzorkovana u vrhovima): neke graficke
        kartice u ParaView-u ne podnose teksture (ParaView 6.2: "Hardware does not support the number of
        textures defined" i pad), pa paraview_room.py podrazumijevano crta "rgb". Da bi se uzorak (plocice)
        vidio i na velikim trouglovima, takvi dijelovi se prvo podijele na trouglove sa ivicom <= BAKE_EDGE."""
        m = mesh_model
        nrm = m.vertex_normals if smooth else None
        verts, faces, rgb = m.vertices, m.faces, None
        if texture is not None and uv is not None:
            verts, faces, uv, nrm = subdivide_attrs(m, uv, nrm, BAKE_EDGE)
            rgb = sample_texture(self.images[texture], uv)
        # y gore -> z gore je rotacija, pa se normale samo preslikaju istim osama
        if nrm is not None:
            nrm = np.stack([nrm[:, 0], -nrm[:, 2], nrm[:, 1]], axis=1)
        fname = "%s.vtp" % name
        write_vtp(os.path.join(self.dir, fname), to_sim(verts), faces, nrm, uv, rgb)
        self.parts.append(dict(file=fname, color=[round(c, 4) for c in color], texture=texture,
                               specular=specular, opacity=opacity))
        # za laganu verziju: jedna boja po dijelu (prosjek teksture po povrsini), bez podjele trouglova
        plain = list(color)
        if rgb is not None:
            w = np.repeat(np.abs(trimesh.triangles.area(verts[faces])) / 3.0, 3)
            plain = (np.bincount(faces.ravel(), weights=w, minlength=len(verts))[:, None] * rgb).sum(0)
            plain = list(plain / max(w.sum(), 1e-12) / 255.0)
        self.light.append(dict(name=name, mesh=mesh_model, color=plain, opacity=opacity))

    def finish(self, extra):
        merged = self.write_merged()
        meta = dict(parts=self.parts, merged=merged, **extra)
        with open(os.path.join(self.dir, "scene.json"), "w", encoding="utf-8") as f:
            json.dump(meta, f, indent=1)

    def write_merged(self):
        """Svi dijelovi spojeni u jedan .vtp sa bojom po vrhu ("rgb") i normalama: soba.vtp (neprozirni dijelovi)
        i soba_providno.vtp (poluprovidni zid). ParaView ih crta kao dva objekta umjesto 49, bez tekstura i bez
        mape boja - najmanje sto graficka kartica moze dobiti."""
        from vtkmodules.util import numpy_support as ns
        from vtkmodules.vtkFiltersCore import vtkAppendPolyData, vtkPolyDataNormals
        from vtkmodules.vtkIOXML import vtkXMLPolyDataReader, vtkXMLPolyDataWriter

        groups = {"soba.vtp": vtkAppendPolyData(), "soba_providno.vtp": vtkAppendPolyData()}
        for part in self.parts:
            r = vtkXMLPolyDataReader()
            r.SetFileName(os.path.join(self.dir, part["file"]))
            r.Update()
            pd = r.GetOutput()
            if pd.GetPointData().GetNormals() is None:
                nf = vtkPolyDataNormals()
                nf.SetInputData(pd)
                nf.SetFeatureAngle(30.0)
                nf.SplittingOn()
                nf.Update()
                pd = nf.GetOutput()
            out = type(pd)()
            out.SetPoints(pd.GetPoints())
            out.SetPolys(pd.GetPolys())
            out.GetPointData().SetNormals(pd.GetPointData().GetNormals())
            rgb = pd.GetPointData().GetArray("rgb")
            if rgb is None:
                col = np.tile(np.rint(np.asarray(part["color"]) * 255).astype(np.uint8), (pd.GetNumberOfPoints(), 1))
                rgb = ns.numpy_to_vtk(col, deep=1)
                rgb.SetName("rgb")
            out.GetPointData().AddArray(rgb)
            key = "soba.vtp" if part.get("opacity", 1.0) >= 1.0 else "soba_providno.vtp"
            groups[key].AddInputData(out)
        written = {}
        for name, app in groups.items():
            if app.GetNumberOfInputConnections(0) == 0:
                continue
            app.Update()
            w = vtkXMLPolyDataWriter()
            w.SetFileName(os.path.join(self.dir, name))
            w.SetInputData(app.GetOutput())
            w.SetDataModeToAppended()
            w.SetCompressorTypeToZLib()
            w.Write()
            written[name] = app.GetOutput().GetNumberOfCells()
        return dict(opaque="soba.vtp", translucent="soba_providno.vtp", translucent_color=[0.75, 0.82, 0.88],
                    translucent_opacity=0.15, cells=written)


def flat_shaded(m):
    """Kvadri iz trimesh-a dijele vrhove izmedju strana; za ostre ivice svaki trougao dobija svoje vrhove."""
    v = m.vertices[m.faces].reshape(-1, 3)
    f = np.arange(len(v)).reshape(-1, 3)
    return trimesh.Trimesh(v, f, process=False)


# ----------------------------------------------------------------------------------------------
def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("glb", nargs="?", default=os.path.join(ROOT, "models", "soba", "simple_sias_room.glb"))
    ap.add_argument("--out", default=os.path.join(ROOT, "models", "soba"))
    ap.add_argument("--max-texture", type=int, default=1024, help="najveca stranica teksture u pikselima")
    args = ap.parse_args()

    scene = trimesh.load(args.glb, force="scene")
    M = align_matrix(scene)
    print("Model: %s | %d dijelova | stranica kutije L = %.2f jedinica" % (args.glb, len(scene.graph.nodes_geometry), L))

    vis = VisualWriter(os.path.join(args.out, "visual"), args.max_texture)
    collision = []
    furniture = []
    floor_tex = None
    floor_uv_fit = None

    for node in sorted(scene.graph.nodes_geometry):
        T, gname = scene.graph[node]
        geo = scene.geometry[gname]
        if not isinstance(geo, trimesh.Trimesh):
            continue   # linije (npr. konopac slike) se ne crtaju
        m = geo.copy()
        m.apply_transform(T)
        m.apply_transform(M)

        mat = getattr(geo.visual, "material", None)
        tex_img = getattr(mat, "baseColorTexture", None)
        uv = getattr(geo.visual, "uv", None)
        bcf = getattr(mat, "baseColorFactor", None)
        color = srgb(np.asarray(bcf[:3], float) / 255.0) if bcf is not None else [0.9, 0.9, 0.9]
        if tex_img is not None and uv is not None and len(uv) == len(m.vertices):
            tname = vis.texture(tex_img)
            vis.add(node, m, color=[1, 1, 1], texture=tname, uv=uv)
            if node == "Object_3":   # pod: tekstura plocica i preslikavanje (x, z) -> uv za pod hodnika
                floor_tex = tname
                big = m.faces[(m.area_faces > 100.0) & (m.face_normals[:, 1] > 0.9)]   # velika gornja povrs
                ids = np.unique(big)
                A = np.c_[m.vertices[ids][:, [0, 2]], np.ones(len(ids))]
                floor_uv_fit, *_ = np.linalg.lstsq(A, uv[ids], rcond=None)
        else:
            vis.add(node, m, color=color)

        kind = COLLISION_OBJECTS.get(node)
        if kind == "hull":
            collision.append(outward(m.convex_hull))
        elif kind == "voxel":
            furniture.append(m)

    # --- dodatna geometrija za prikaz: hodnik ---
    wall_col = srgb([0.791, 0.730, 0.584])        # boja zidova sobe (Material.004)
    edge_col = srgb([0.296, 0.296, 0.296])        # tamne ivice zidova (Material.034)
    y_floor_bottom = -0.20
    # pod hodnika (tekstura plocica kao u sobi)
    z_front = CORRIDOR_END_Z + WALL_T
    fl = flat_shaded(box([X_MIN - WALL_T, y_floor_bottom, Z_MIN - WALL_T], [WALL_X0, FLOOR_TOP, z_front]))
    if floor_tex is not None:
        uvf = np.c_[fl.vertices[:, [0, 2]], np.ones(len(fl.vertices))] @ floor_uv_fit
        vis.add("hodnik_pod", fl, color=[1, 1, 1], texture=floor_tex, uv=uvf, smooth=False)
    else:
        vis.add("hodnik_pod", fl, color=[0.6, 0.6, 0.62], smooth=False)
    # pod iza sobe (ispod bloka iza zadnjeg zida) da ivica ne visi u zraku
    vis.add("iza_sobe_pod", flat_shaded(box([WALL_X0, y_floor_bottom, Z_MIN - WALL_T], [ROOM_X1, FLOOR_TOP, BACK_Z0])),
            color=edge_col, smooth=False)
    # vanjski zid hodnika, zid na kraju hodnika, zid hodnika iza sobe (nastavak lijevog zida)
    vis.add("hodnik_zid_vanjski", flat_shaded(box([X_MIN - WALL_T, FLOOR_TOP, Z_MIN - WALL_T], [X_MIN, WALL_TOP, z_front])),
            color=wall_col, smooth=False)
    # zid na prednjem kraju hodnika je okrenut kameri: poluprovidan (kao staklo), da se vidi dim u hodniku
    vis.add("hodnik_zid_prednji", flat_shaded(box([X_MIN - WALL_T, FLOOR_TOP, CORRIDOR_END_Z], [WALL_X0, WALL_TOP, z_front])),
            color=[0.75, 0.82, 0.88], smooth=False, opacity=0.15)
    vis.add("hodnik_zid_kraj", flat_shaded(box([X_MIN, FLOOR_TOP, Z_MIN - WALL_T], [ROOM_X1, WALL_TOP, Z_MIN])),
            color=wall_col, smooth=False)
    vis.add("hodnik_zid_desni", flat_shaded(box([WALL_X0, FLOOR_TOP, Z_MIN], [WALL_X1, WALL_TOP, BACK_Z0])),
            color=wall_col, smooth=False)
    # gornje ivice dodatih zidova (tamne, kao na zidovima sobe)
    for i, (lo, hi) in enumerate([([X_MIN - WALL_T, WALL_TOP, Z_MIN - WALL_T], [X_MIN, WALL_TOP + 0.05, z_front]),
                                  ([X_MIN, WALL_TOP, CORRIDOR_END_Z], [WALL_X0, WALL_TOP + 0.05, z_front]),
                                  ([X_MIN, WALL_TOP, Z_MIN - WALL_T], [ROOM_X1, WALL_TOP + 0.05, Z_MIN]),
                                  ([WALL_X0, WALL_TOP, Z_MIN], [WALL_X1, WALL_TOP + 0.05, BACK_Z0])]):
        vis.add("ivica_%d" % i, flat_shaded(box(lo, hi)), color=edge_col, smooth=False)
    # kanta iz koje izlazi dim
    bin_body = cylinder((BIN_X, BIN["z"]), BIN["r"], FLOOR_TOP, FLOOR_TOP + BIN["h"])
    vis.add("kanta", bin_body, color=[0.22, 0.24, 0.26], specular=0.5)
    ember = cylinder((BIN_X, BIN["z"]), BIN["r"] * 0.85, FLOOR_TOP + BIN["h"], FLOOR_TOP + BIN["h"] + 0.05)
    vis.add("kanta_zar", ember, color=[0.95, 0.35, 0.08], specular=0.0)

    # --- mreza za rjesavac ---
    ceil_y1 = FLOOR_TOP + L
    # Dijelovi se malo preklapaju (preklapanje ne smeta, unutrasnjost se racuna brojem namotaja), da
    # nijedan vrh jednog kvadra ne padne tacno na vrh ili ivicu drugog: inace bi spajanje vrhova pri
    # ucitavanju napravilo ivice sa 4 trougla i program bi upozoravao da mreza nije zatvorena.
    ceil_y1 = FLOOR_TOP + L
    e = 0.3
    # namjestaj se vokselizuje zajedno: dijelovi koji se dodiruju (polica i njene letve) bi kao zasebne
    # povrsi na istoj resetki imali zajednicke vrhove
    collision.append(voxel_closed(trimesh.util.concatenate(furniture), VOXEL_PITCH))
    collision += [
        box([X_MIN, WALL_TOP, Z_MIN], [ROOM_X1, ceil_y1, ROOM_Z1]),                         # plafon i sve iznad
        box([WALL_X0, FLOOR_TOP, DOOR_Z1], [WALL_X1, WALL_TOP + e, ROOM_Z1]),               # lijevi zid ispred vrata (i prozor)
        box([WALL_X0, DOOR_TOP, DOOR_Z0 - e], [WALL_X1, WALL_TOP + e, DOOR_Z1 + e]),        # nadvratnik
        box([WALL_X0, FLOOR_TOP, BACK_Z1 - e], [WALL_X1, WALL_TOP + e, DOOR_Z0]),           # zid izmedju vrata i ugla
        box([WALL_X0, FLOOR_TOP, Z_MIN], [ROOM_X1, WALL_TOP + e, BACK_Z1]),                 # zadnji zid i sve iza sobe
        box([X_MIN, FLOOR_TOP, CORRIDOR_END_Z], [WALL_X0 + e, WALL_TOP + e, ROOM_Z1]),      # ispred kraja hodnika
        outward(cylinder((BIN_X, BIN["z"]), BIN["r"], FLOOR_TOP, FLOOR_TOP + BIN["h"])),   # kanta
    ]
    col = trimesh.util.concatenate(collision)
    # Opseg mreze mora biti tacno [0,1]^3 (S9 je postavlja sa size 1, centar 0.5).
    col_sim = trimesh.Trimesh(to_sim(col.vertices), col.faces, process=False)
    lo, hi = col_sim.bounds
    print("Mreza za rjesavac: %d trouglova, opseg [%.4f %.4f %.4f] - [%.4f %.4f %.4f]" % (len(col_sim.faces), *lo, *hi))
    col_path = os.path.join(args.out, "room_collision.obj")
    with open(col_path, "w", encoding="utf-8") as f:
        f.write("# soba + hodnik za S9, koordinate simulacije; napravio tools/prepare_room.py\n")
        for v in col_sim.vertices:
            f.write("v %.6f %.6f %.6f\n" % tuple(v))
        for t in col_sim.faces + 1:
            f.write("f %d %d %d\n" % tuple(t))

    door_lo = to_sim([WALL_X0, FLOOR_TOP, DOOR_Z1])
    door_hi = to_sim([WALL_X1, DOOR_TOP, DOOR_Z0])
    bin_top = to_sim([BIN_X, FLOOR_TOP + BIN["h"], BIN["z"]])
    info = dict(
        model_units_per_meter=L,
        ceiling_z=float(to_sim([0, WALL_TOP, 0])[2]),
        door=dict(lo=door_lo.round(4).tolist(), hi=door_hi.round(4).tolist()),
        bin_top=bin_top.round(4).tolist(),
        corridor_x=[0.0, float(to_sim([WALL_X0, 0, 0])[0])],
        corridor_y=[float(to_sim([0, 0, CORRIDOR_END_Z])[1]), 1.0],
        # kamera sprijeda-lijevo i odozgo: vidi se hodnik sa kantom, vrata i soba (koordinate simulacije)
        camera=dict(position=[0.40, -1.05, 1.50], focal_point=[0.57, 0.52, 0.06], view_angle=34.0),
        source="Simple Sia's Room, EnyongSia (Sketchfab), CC-BY-4.0",
    )
    vis.finish(info)
    nfile, nface = write_light(vis.light, os.path.join(args.out, "lagano"))
    print("Lagani prikaz: %d STL-ova, %d trouglova -> %s" % (nfile, nface, os.path.join(args.out, "lagano")))
    print("Prikaz: %d dijelova, %d tekstura -> %s" % (len(vis.parts), len(vis.textures), vis.dir))
    print("Plafon z = %.4f m | vrata x %.4f-%.4f, y %.4f-%.4f, z 0-%.4f" % (
        info["ceiling_z"], door_lo[0], door_hi[0], door_lo[1], door_hi[1], door_hi[2]))
    print("Kanta: vrh u (%.4f, %.4f, %.4f) m | hodnik x 0-%.4f m" % (*bin_top, info["corridor_x"][1]))


if __name__ == "__main__":
    sys.exit(main())
