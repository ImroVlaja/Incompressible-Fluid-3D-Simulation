# -*- coding: utf-8 -*-
"""Priprema animiranog zmaja (Fatalis, animacija mo_0077_btl_0005) za scenarij sa pokretnim izvorom dima.

Pokrece se BLENDER-om (treba mu uvoz glTF-a i kostur), ne obicnim Pythonom:

    "C:/Program Files/Blender Foundation/Blender 3.3/blender.exe" -b --python tools/prepare_fatalis.py -- [opcije]

    --gltf     models/fatalis/scene.gltf     (izvor; raspakovan models/fatalis.zip)
    --out      models/fatalis_anim           (izlaz)
    --action   mo_0077_btl_0005              (ime akcije u glTF-u)
    --slow     2.0                            (usporenje: 1 s animacije traje 2 s u simulaciji)
    --hz       12                             (uzoraka po sekundi SIMULACIJSKOG vremena)
    --remesh   0.12                           (velicina voksela za zatvaranje kolizione mreze, u jedinicama modela)

Model: "Fatalis" (https://sketchfab.com/3d-models/fatalis-8ef30ab4d0e34c74ab1df461ef43eb4c) autora sharksly
(https://sketchfab.com/sharksly), CC-BY-4.0; postavljac navodi da model potice iz igre "Monster Hunter Riders".
Model nije nas; vidi models/fatalis/license.txt.

Sta se pravi (sve u koordinatama simulacije, kutija [0,1]^3, z gore):
  kolizija_NNNN.stl  zatvorena mreza tijela za rjesavac, po jedan fajl za svaki uzorak. Izvorna mreza iz igre NIJE
                     zatvorena (otvorene ivice na svim dijelovima), a voxelizer odredjuje unutrasnjost brojem
                     namotaja, pa bi "unutra" curilo duz zraka. Zato se tijelo zatvori voxel remesh-om (OpenVDB).
                     Krila (kosti _j060.._j073 i njihova djeca) NISU u koliziji: membrana je tanja od celije, a
                     mahanje bez brzine zida bi samo brisalo dim. Krila se samo crtaju.
  prikaz.bin         mreza za prikaz (svi dijelovi, i krila): ista topologija u svakom uzorku, pa se cuva jednom,
                     a polozaji tacaka za svaki uzorak (format dolje).
  usta.csv           za svaki uzorak: vrijeme, polozaj izvora (izlaz iz usta), smjer usta, otvorenost 0..1,
                     te vrhovi gornje i donje vilice.
  meta.txt           parametri (broj uzoraka, dt uzorka, transformacija, ...).
  textures/          teksture kopirane iz glTF-a (za prikaz).

prikaz.bin (little-endian):
  char[8] "FATALIS1"; uint32 nPoints, nTris, nFrames, nMats
  nMats x { uint32 len; char[len] ime teksture (relativno na out) }
  float32[nPoints*2] uv; uint32[nTris*3] indeksi; uint8[nTris] materijal
  nFrames x float32[nPoints*3] polozaji
"""
from __future__ import annotations

import math
import os
import shutil
import struct
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Matrix, Vector

# --- argumenti -------------------------------------------------------------------------------------------------
ROOT = Path(__file__).resolve().parent.parent
args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
opt = {"gltf": str(ROOT / "models/fatalis/scene.gltf"), "out": str(ROOT / "models/fatalis_anim"),
       "action": "mo_0077_btl_0005", "slow": "2.0", "hz": "12", "remesh": "0.12"}
for i in range(0, len(args) - 1, 2):
    opt[args[i].lstrip("-")] = args[i + 1]
SLOW, HZ, REMESH = float(opt["slow"]), float(opt["hz"]), float(opt["remesh"])
OUT = Path(opt["out"])

# --- postavljanje u kutiju ----------------------------------------------------------------------------------------
# p_sim = OFFSET + SCALE * Rz(YAW) * p_model. Model gleda prema -y, z je gore. Zmaj se okrene za -45 stepeni oko z:
# glava gleda prema uglu (0, 0) kutije, rep ide prema (1, 1), pa ispred usta ostane dijagonala (~0.45 m).
# OFFSET je izabran tako da kolizija (tijelo i rep kroz cijelu animaciju) ostane unutar x, y <= 0.97.
YAW_DEG = -45.0
SCALE = 0.045            # [m po jedinici modela]; razmak otvorenih vilica ~6.6 cm (4 celije pri N = 64)
OFFSET = Vector((0.538, 0.548, 0.02))

# Kosti krila (i sva njihova djeca) ne ulaze u koliziju.
WING_ROOTS = ("_j060_018", "_j070_024")
JAW_TIP = ("Object_78", 341)     # vrh donje vilice (dominantna kost _j004_037)
SNOUT_TIP = ("Object_78", 224)   # vrh gornje vilice (dominantna kost _j003_036)
JAW_BONE, HEAD_BONE = "_j004_037", "_j003_036"
# Izvor nije na samim vrhovima (vidio bi se kao lopta ispred usta), nego malo unutra: udio puta od vrhova ka zglobu.
SOURCE_BACK = 0.25

R = Matrix.Rotation(math.radians(YAW_DEG), 3, "Z")


def to_sim(p: Vector) -> Vector:
    return OFFSET + SCALE * (R @ p)


def dir_to_sim(d: Vector) -> Vector:
    return (R @ d).normalized()


# --- ucitavanje ---------------------------------------------------------------------------------------------------
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=opt["gltf"])
sc = bpy.context.scene
arm = next(o for o in bpy.data.objects if o.type == "ARMATURE")
act = next((a for a in bpy.data.actions if opt["action"] in a.name), None)
if act is None:
    sys.exit("Nema akcije " + opt["action"] + "; postoje: " + ", ".join(a.name for a in bpy.data.actions))
arm.animation_data.action = act
fps = sc.render.fps / sc.render.fps_base
f0, f1 = act.frame_range
anim_seconds = (f1 - f0) / fps
sim_seconds = anim_seconds * SLOW
n_samples = int(math.floor(sim_seconds * HZ)) + 1
meshes = [o for o in bpy.data.objects if o.type == "MESH"]
print(f"akcija {act.name}: {f1 - f0:.1f} frejmova @ {fps:g} fps = {anim_seconds:.2f} s; "
      f"simulacija {sim_seconds:.2f} s, {n_samples} uzoraka")

wing_bones = set()
for b in arm.data.bones:
    p = b
    while p is not None:
        if p.name in WING_ROOTS:
            wing_bones.add(b.name)
            break
        p = p.parent


def wing_vertex_mask(o) -> list[bool]:
    names = [g.name for g in o.vertex_groups]
    mask = []
    for v in o.data.vertices:
        w_wing = sum(g.weight for g in v.groups if names[g.group] in wing_bones)
        w_all = sum(g.weight for g in v.groups)
        mask.append(w_all > 0 and w_wing / w_all > 0.5)
    return mask


wing_mask = {o.name: wing_vertex_mask(o) for o in meshes}

# --- mreza za prikaz: topologija jednom ------------------------------------------------------------------------
OUT.mkdir(parents=True, exist_ok=True)
(OUT / "textures").mkdir(exist_ok=True)
mat_names: list[str] = []
uv_all: list[tuple[float, float]] = []
tris_all: list[tuple[int, int, int]] = []
tri_mat: list[int] = []
point_src: list[tuple[str, int]] = []      # (objekat, indeks tacke) za svaku tacku prikaza
for o in meshes:
    me = o.data
    me.calc_loop_triangles()
    mat = o.active_material
    img = None
    if mat and mat.use_nodes:
        img = next((n.image for n in mat.node_tree.nodes if n.type == "TEX_IMAGE" and n.image), None)
    tex = ""
    if img is not None:
        src = Path(bpy.path.abspath(img.filepath))
        tex = "textures/" + src.name
        if src.exists():
            shutil.copyfile(src, OUT / tex)
    if tex not in mat_names:
        mat_names.append(tex)
    mid = mat_names.index(tex)
    uvl = me.uv_layers.active.data if me.uv_layers.active else None
    # glTF uvoz cijepa tacke na sivovima teksture, pa je uv po tacki jednoznacan; uzme se iz prve petlje.
    base = len(point_src)
    uv_pt = [(0.0, 0.0)] * len(me.vertices)
    if uvl is not None:
        for lp in me.loops:
            u, v = uvl[lp.index].uv
            uv_pt[lp.vertex_index] = (u, v)
    for i in range(len(me.vertices)):
        point_src.append((o.name, i))
        uv_all.append(uv_pt[i])
    for t in me.loop_triangles:
        tris_all.append(tuple(base + i for i in t.vertices))
        tri_mat.append(mid)

# --- uzorci -------------------------------------------------------------------------------------------------------
positions: list[list[Vector]] = []
mouth_rows = []
coll_lo = Vector((1e9, 1e9, 1e9)); coll_hi = -coll_lo
draw_lo = Vector((1e9, 1e9, 1e9)); draw_hi = -draw_lo
open_dist_max = 1e-9
raw_mouth = []
volumes = []
for s in range(n_samples):
    t_sim = s / HZ
    frame = f0 + (t_sim / SLOW) * fps
    fi = int(math.floor(frame))
    sc.frame_set(fi, subframe=frame - fi)
    dg = bpy.context.evaluated_depsgraph_get()

    # prikaz
    eval_pts = {}
    for o in meshes:
        e = o.evaluated_get(dg)
        m = e.to_mesh()
        eval_pts[o.name] = [to_sim(o.matrix_world @ v.co) for v in m.vertices]
        e.to_mesh_clear()
    frame_pts = [eval_pts[on][i] for (on, i) in point_src]
    positions.append(frame_pts)
    for p in frame_pts:
        for k in range(3):
            draw_lo[k] = min(draw_lo[k], p[k]); draw_hi[k] = max(draw_hi[k], p[k])

    # kolizija: tijelo bez krila, zatvoreno remesh-om
    bm = bmesh.new()
    for o in meshes:
        e = o.evaluated_get(dg)
        m = e.to_mesh()
        part = bmesh.new()
        part.from_mesh(m)
        mask = wing_mask[o.name]
        part.verts.ensure_lookup_table()
        bmesh.ops.delete(part, geom=[v for v in part.verts if mask[v.index]], context="VERTS")
        part.transform(o.matrix_world)
        # Rupe (sivovi izmedju dijelova i rupe na mjestu izbrisanih krila) se zatvore PRIJE remesh-a. Voxel remesh
        # otvorene povrsi daje zatvorenu, ali SUPLJU ljusku debljine jednog voksela (rub rupe spaja unutrasnji i
        # spoljasnji zid), pa bi tijelo u simulaciji bilo prazno (zapremina ~6x manja, nijedna puna celija).
        bmesh.ops.remove_doubles(part, verts=part.verts, dist=1e-4)
        bmesh.ops.holes_fill(part, edges=part.edges, sides=0)
        bmesh.ops.triangulate(part, faces=part.faces)
        bmesh.ops.recalc_face_normals(part, faces=part.faces)
        tmp = bpy.data.meshes.new("tmp")
        part.to_mesh(tmp)
        bm.from_mesh(tmp)
        bpy.data.meshes.remove(tmp)
        part.free()
        e.to_mesh_clear()
    cm = bpy.data.meshes.new("kolizija")
    bm.to_mesh(cm)
    bm.free()
    co = bpy.data.objects.new("kolizija", cm)
    sc.collection.objects.link(co)
    co.data.remesh_voxel_size = REMESH
    co.data.use_remesh_fix_poles = False
    with bpy.context.temp_override(object=co, active_object=co, selected_objects=[co]):
        bpy.ops.object.voxel_remesh()
    # broj trouglova: decimacija na ~20 % (voxel remesh daje gustu mrezu sa ravnim plohama)
    dec = co.modifiers.new("dec", "DECIMATE")
    dec.ratio = 0.25
    dg2 = bpy.context.evaluated_depsgraph_get()
    ce = co.evaluated_get(dg2)
    cmesh = ce.to_mesh()
    cmesh.calc_loop_triangles()
    cbm = bmesh.new(); cbm.from_mesh(cmesh)
    open_edges = sum(1 for ed in cbm.edges if len(ed.link_faces) != 2)
    cbm.free()
    verts = [to_sim(v.co) for v in cmesh.vertices]
    with open(OUT / f"kolizija_{s:04d}.stl", "wb") as fh:
        fh.write(b"fatalis kolizija".ljust(80, b" "))
        fh.write(struct.pack("<I", len(cmesh.loop_triangles)))
        for t in cmesh.loop_triangles:
            a, b, c = (verts[i] for i in t.vertices)
            nrm = (b - a).cross(c - a)
            nrm = nrm.normalized() if nrm.length > 0 else nrm
            fh.write(struct.pack("<12fH", *nrm, *a, *b, *c, 0))
    for p in verts:
        for k in range(3):
            coll_lo[k] = min(coll_lo[k], p[k]); coll_hi[k] = max(coll_hi[k], p[k])
    ntri = len(cmesh.loop_triangles)
    # zapremina [m^3]; suplja ljuska bi dala ~6x manju vrijednost (vidi zatvaranje rupa gore)
    vol = sum(verts[t.vertices[0]].dot(verts[t.vertices[1]].cross(verts[t.vertices[2]])) for t in cmesh.loop_triangles) / 6.0
    volumes.append(vol)
    ce.to_mesh_clear()
    bpy.data.objects.remove(co)
    bpy.data.meshes.remove(cm)

    # usta (u koordinatama modela, pa u simulaciju)
    snout = eval_pts[SNOUT_TIP[0]][SNOUT_TIP[1]]
    jaw = eval_pts[JAW_TIP[0]][JAW_TIP[1]]
    hinge = to_sim(arm.matrix_world @ arm.pose.bones[JAW_BONE].head)
    mid = 0.5 * (snout + jaw)
    d = (mid - hinge).normalized()
    src = mid + SOURCE_BACK * (hinge - mid)
    gap = (snout - jaw).length
    open_dist_max = max(open_dist_max, gap)
    raw_mouth.append((t_sim, src, d, gap, snout, jaw))
    if s % 10 == 0 or s == n_samples - 1:
        print(f"  uzorak {s:4d}/{n_samples - 1}  t={t_sim:5.2f} s  kolizija {ntri} trouglova, otvorenih ivica {open_edges}, zapremina {vol * 1e6:.0f} cm^3")

# otvorenost: razmak vilica, 0 kad su zatvorena (najmanji razmak), 1 pri najvecem
gap_min = min(r[3] for r in raw_mouth)
with open(OUT / "usta.csv", "w", encoding="utf-8") as fh:
    fh.write("uzorak,t,x,y,z,dx,dy,dz,otvorenost,gornja_x,gornja_y,gornja_z,donja_x,donja_y,donja_z\n")
    for s, (t, src, d, gap, sn, jw) in enumerate(raw_mouth):
        op = (gap - gap_min) / max(1e-9, open_dist_max - gap_min)
        fh.write(f"{s},{t:.5f},{src.x:.6f},{src.y:.6f},{src.z:.6f},{d.x:.6f},{d.y:.6f},{d.z:.6f},{op:.4f},"
                 f"{sn.x:.6f},{sn.y:.6f},{sn.z:.6f},{jw.x:.6f},{jw.y:.6f},{jw.z:.6f}\n")

with open(OUT / "prikaz.bin", "wb") as fh:
    fh.write(b"FATALIS1")
    fh.write(struct.pack("<4I", len(point_src), len(tris_all), n_samples, len(mat_names)))
    for nm in mat_names:
        b = nm.encode("utf-8")
        fh.write(struct.pack("<I", len(b))); fh.write(b)
    fh.write(struct.pack(f"<{2 * len(uv_all)}f", *[c for uv in uv_all for c in uv]))
    fh.write(struct.pack(f"<{3 * len(tris_all)}I", *[i for t in tris_all for i in t]))
    fh.write(bytes(tri_mat))
    for frame_pts in positions:
        fh.write(struct.pack(f"<{3 * len(frame_pts)}f", *[c for p in frame_pts for c in p]))

with open(OUT / "meta.txt", "w", encoding="utf-8") as fh:
    fh.write(f"akcija {act.name}\nusporenje {SLOW}\nuzoraka {n_samples}\nuzorak_dt {1.0 / HZ:.8f}\n"
             f"trajanje {sim_seconds:.5f}\nyaw_deg {YAW_DEG}\nscale {SCALE}\n"
             f"offset {OFFSET.x} {OFFSET.y} {OFFSET.z}\nremesh {REMESH}\n")

fmt = lambda v: "(" + ", ".join(f"{c:.3f}" for c in v) + ")"
print(f"kolizija kvadar {fmt(coll_lo)} - {fmt(coll_hi)}")
print(f"prikaz   kvadar {fmt(draw_lo)} - {fmt(draw_hi)}")
src_lo = Vector([min(r[1][k] for r in raw_mouth) for k in range(3)])
src_hi = Vector([max(r[1][k] for r in raw_mouth) for k in range(3)])
print(f"izvor    kvadar {fmt(src_lo)} - {fmt(src_hi)}")
print(f"zapremina kolizije {min(volumes) * 1e6:.0f} .. {max(volumes) * 1e6:.0f} cm^3")
print(f"razmak vilica {gap_min:.4f} .. {open_dist_max:.4f} m")
print("gotovo:", OUT)
