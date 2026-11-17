# -*- coding: utf-8 -*-
# ParaView skripta za S9 (hodnik + soba): soba kao teksturisana mreza, dim kao bijeli slojevi ili volumen.
#
# Pokretanje: ParaView -> View -> Python Shell -> "Run Script" -> izaberi ovaj fajl,
#             ili:  pvpython paraview_room.py   /   paraview --script=paraview_room.py
# Prije toga:
#     fluid_serial --scenario S9 --N 64 --export on        (iz foldera implementacija)
# i po potrebi podesi SOURCE ispod.
#
# Soba se crta iz models/soba/visual (scene.json + .vtp + teksture; pravi tools/prepare_room.py iz .glb),
# a ne iz output/obstacle.stl: obstacle.stl je pojednostavljena mreza za rjesavac (kvadri, bez boja),
# koja se ovdje ne prikazuje. Nema okvira kutije ni plafona, pa se u sobu i hodnik vidi kao u presjeku.
#
# Za video bez ParaView GUI-ja (isti izgled, radi i sa obicnim pythonom + vtk):
#     python ../viz/render_room.py output/fluid_S9_N96.pvd --video S9.mp4

import json
import os
import sys

from paraview.simple import *

try:
    _HERE = os.path.dirname(os.path.abspath(__file__))
except NameError:                                  # "Run Script" u nekim verzijama nema __file__
    _HERE = os.getcwd()
SOURCE = os.path.join(_HERE, "..", "output", "fluid_S9_N64.pvd")   # <-- PROMIJENI ako treba
ROOM_DIR = os.path.join(_HERE, "..", "models", "soba", "visual")
SMOKE_MODE = "volume"     # "volume": volumni prikaz - izgleda kao dim (kao u videu iz viz/render_room.py)
                          # "iso": slojevi poluprozirnih izopovrsina (brze, ali izgleda kao slojevi plastike)
                          # "none": samo soba (provjera da se soba ucita)
VOLUME_MAPPER = "Smart"   # "Smart" = graficka kartica (kao paraview_gui_lagano.py, brzo);
                          # "Ray Cast Only" = procesor (sporo, ali radi svuda)
ROOM_MODE = "lagano"      # "lagano": kao dnevna soba u mesh grani (scene_dnevna_lagana): ~26 neprozirnih STL-ova
                          #           iz models/soba/lagano, svaki jedne boje, ukupno ~15 000 trouglova, bez
                          #           tekstura i bez providnih povrsina (isti pristup kao dnevna_lagana, koja radi bez --mesa)
                          # "merged": jedan objekat sa bojom po vrhu (soba.vtp, ~600 000 trouglova, sa plocicama)
                          # "parts":  49 zasebnih dijelova (sa teksturama ako je USE_TEXTURES = True)
USE_TEXTURES = False      # samo za "parts": prave teksture umjesto boja po vrhu
SAFE_RENDERING = True     # iskljuci depth peeling i FXAA: na nekim karticama (ParaView 6.2) javljaju
                          # "Hardware does not support the number of textures defined" i ParaView padne.
                          # Bez depth peelinga se poluprovidni slojevi dima malo losije preklapaju.
SAVE_FRAMES = False                               # True: PNG za svaki korak u output/frames_S9
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(SOURCE)), "frames_S9")
RESOLUTION = [1600, 900]
PREVIEW_SIZE = None          # npr. [1280, 720]: zakljuca velicinu prikaza (View -> Preview). Iskljuceno, jer uz
                             # skaliranje ekrana u Windowsu prikaz ispadne malen i u lijevom uglu.
CACHE_ANIMATION = True       # geometrija frameova ostaje u memoriji: drugo pustanje ide ravnomjerno
DENSITY = 1.0                                     # mnozi providnost dima (manje = prozirniji dim)
# Ako ParaView padne: pokreni iz terminala  pvpython src\paraview_room.py  - zadnja poruka [paraview_room]
# kaze gdje; pa probaj SMOKE_MODE = "none" (samo soba). Ako ni to ne radi, pokreni ParaView sa
# softverskim crtanjem (bez graficke kartice):  pvpython.exe --mesa src\paraview_room.py  /  paraview.exe --mesa
SHOW_BOX = True           # tanak okvir u obliku pravougaonika oko sobe i hodnika, do visine plafona
                          # (dio kutije u kojem je zrak); False = bez okvira
BOX_COLOR = [0.85, 0.85, 0.9]

# slojevi za SMOKE_MODE = "iso" (nivo c, providnost): rijetki vanjski slojevi vrlo prozirni, jezgro gusce
ISO_LEVELS = [(0.03, 0.06), (0.08, 0.08), (0.15, 0.11), (0.25, 0.15), (0.40, 0.20), (0.60, 0.28), (0.80, 0.38)]

# providnost dima po koncentraciji c za "volume" (c, providnost): malo dima je skoro providno
OPACITY = [(0.0, 0.0), (0.012, 0.0), (0.05, 0.10), (0.15, 0.30), (0.35, 0.60), (0.7, 0.85), (1.0, 0.95)]


def set_prop(obj, prop, value):
    try:
        setattr(obj, prop, value)
        return True
    except Exception:
        return False


def select_cell_arrays(reader, names):
    for prop in ("CellArrayStatus", "CellArrays", "CellData"):
        try:
            if prop in reader.ListProperties():
                setattr(reader, prop, names)
                return True
        except Exception:
            pass
    return False


def step(msg):
    # ako ParaView padne, zadnja ispisana poruka kaze gdje (pokreni preko pvpython da se ispis vidi)
    print("[paraview_room] " + msg)
    try:
        sys.stdout.flush()
    except Exception:
        pass


if CACHE_ANIMATION:
    try:
        gs = GetSettingsProxy("GeneralSettings")
        gs.CacheGeometryForAnimation = 1
        gs.AnimationGeometryCacheLimit = 4096 * 1024     # u kB
    except Exception:
        pass

view = GetActiveViewOrCreate("RenderView")
if PREVIEW_SIZE:
    # bez ovoga se slika "razvuce" kad se promijeni velicina prozora (npr. zatvori Python Shell),
    # jer kamera drzi isti vertikalni ugao, a prozor dobije drugi odnos sirine i visine
    try:
        GetLayout().PreviewMode = PREVIEW_SIZE
    except Exception:
        pass
else:
    try:
        GetLayout().PreviewMode = [0, 0]      # iskljuci preview ako je ostao od ranijeg pokretanja
    except Exception:
        pass
step("pocinjem; soba: %s, dim: %s, sigurno crtanje: %s" % (ROOM_MODE, SMOKE_MODE, SAFE_RENDERING))
if SAFE_RENDERING:
    # mora prije prvog crtanja
    set_prop(view, "UseDepthPeeling", 0)
    set_prop(view, "UseFXAA", 0)
    set_prop(view, "UseToneMapping", 0)
    set_prop(view, "UseSSAO", 0)
    set_prop(view, "EnableOSPRay", 0)
    set_prop(view, "UseColorPaletteForBackground", 0)
    view.Background = [0.0, 0.0, 0.0]


def show_rgb(src, name):
    """Boja po vrhu iz niza "rgb" (0-255), direktno, bez mape boja i bez teksture."""
    disp = Show(src, view)
    disp.Representation = "Surface"
    ColorBy(disp, ("POINTS", "rgb"))
    set_prop(disp, "MapScalars", 0)
    set_prop(disp, "InterpolateScalarsBeforeMapping", 0)   # inace ParaView boje crta preko 1D teksture
    disp.SetScalarBarVisibility(view, False)
    disp.AmbientColor = [1.0, 1.0, 1.0]
    disp.DiffuseColor = [1.0, 1.0, 1.0]
    disp.Specular = 0.1
    set_prop(disp, "Interpolation", "Gouraud")
    set_prop(disp, "Pickable", 0)
    return disp


# --- soba ---
with open(os.path.join(ROOM_DIR, "scene.json")) as f:
    meta = json.load(f)
textures = {}


def header_color(path):
    """Boja iz zaglavlja STL-a ("COLOR=r,g,b"), kao u viz/paraview_gui_lagano.py."""
    import re
    with open(path, "rb") as fh:
        head = fh.read(80).decode("ascii", "ignore")
    m = re.search(r"COLOR=([0-9.]+),([0-9.]+),([0-9.]+)", head)
    return [float(m.group(i)) for i in (1, 2, 3)] if m else [0.7, 0.7, 0.7]


if ROOM_MODE == "lagano":
    light_dir = os.path.join(ROOM_DIR, "..", "lagano")
    with open(os.path.join(light_dir, "lagano.json")) as f:
        light = json.load(f)
    for item in light["files"]:
        path = os.path.join(light_dir, item["file"])
        disp = Show(STLReader(registrationName="soba_" + os.path.splitext(item["file"])[0], FileNames=[path]), view)
        try:
            ColorBy(disp, None)
        except Exception:
            pass
        col = header_color(path)
        disp.DiffuseColor = col
        disp.AmbientColor = col
        disp.Opacity = 1.0
        set_prop(disp, "Pickable", 0)
elif ROOM_MODE == "merged":
    mg = meta["merged"]
    show_rgb(XMLPolyDataReader(registrationName="soba", FileName=[os.path.join(ROOM_DIR, mg["opaque"])]), "soba")
    glass_file = os.path.join(ROOM_DIR, mg["translucent"])
    if os.path.exists(glass_file):
        glass = Show(XMLPolyDataReader(registrationName="soba_zid_hodnika", FileName=[glass_file]), view)
        glass.Representation = "Surface"
        glass.ColorArrayName = ["POINTS", ""]
        glass.AmbientColor = mg["translucent_color"]
        glass.DiffuseColor = mg["translucent_color"]
        glass.Opacity = mg["translucent_opacity"]
else:
    for part in meta["parts"]:
        src = XMLPolyDataReader(registrationName="soba_" + os.path.splitext(part["file"])[0],
                                FileName=[os.path.join(ROOM_DIR, part["file"])])
        tex = part.get("texture")
        if tex and not USE_TEXTURES:
            show_rgb(src, part["file"])
            continue
        disp = Show(src, view)
        disp.Representation = "Surface"
        disp.ColorArrayName = ["POINTS", ""]
        disp.AmbientColor = part["color"]
        disp.DiffuseColor = part["color"]
        disp.Specular = part.get("specular", 0.1)
        disp.Opacity = part.get("opacity", 1.0)
        set_prop(disp, "Interpolation", "Gouraud")
        set_prop(disp, "Pickable", 0)
        if tex:
            if tex not in textures:
                textures[tex] = CreateTexture(os.path.join(ROOM_DIR, tex))
            disp.Texture = textures[tex]
step("soba ucitana (%s, %s)" % (ROOM_MODE, ROOM_DIR))
Render()
step("soba nacrtana")

# --- dim ---
if SMOKE_MODE != "none":
    if not os.path.exists(SOURCE):
        raise RuntimeError("Ne postoji %s - pokreni: fluid_serial --scenario S9 --N 64 --export on" % SOURCE)
    reader = OpenDataFile(SOURCE)
    RenameSource("dim_S9", reader)
    select_cell_arrays(reader, ["c"])
    pts = CellDatatoPointData(registrationName="dim_tacke", Input=reader)
    set_prop(pts, "PassCellData", 0)
    step("ucitan %s" % SOURCE)

if SMOKE_MODE == "iso":
    n_lev = len(ISO_LEVELS)
    for i, (value, opacity) in enumerate(ISO_LEVELS):
        iso = Contour(registrationName="dim_%g" % value, Input=pts)
        iso.ContourBy = ["POINTS", "c"]
        iso.Isosurfaces = [value]
        set_prop(iso, "ComputeScalars", 0)
        d = Show(iso, view)
        d.Representation = "Surface"
        d.ColorArrayName = ["POINTS", ""]
        g = 0.82 + 0.18 * i / max(n_lev - 1, 1)          # rijetki dim malo sivlji, jezgro bijelo
        d.AmbientColor = [g, g, g]
        d.DiffuseColor = [g, g, g]
        d.Opacity = min(1.0, opacity * DENSITY)
        d.Specular = 0.0
        set_prop(d, "Ambient", 0.35)
        set_prop(d, "Interpolation", "Gouraud")
    step("dim: %d izopovrsina" % n_lev)

elif SMOKE_MODE == "volume":
    vol = Show(pts, view)
    vol.SetRepresentationType("Volume")
    set_prop(vol, "VolumeRenderingMode", VOLUME_MAPPER)
    ColorBy(vol, ("POINTS", "c"))
    vol.SetScalarBarVisibility(view, False)
    lut = GetColorTransferFunction("c")
    lut.AutomaticRescaleRangeMode = "Never"
    lut.RescaleTransferFunction(0.0, 1.0)
    lut.RGBPoints = [0.0, 0.86, 0.87, 0.89, 0.3, 0.96, 0.96, 0.97, 1.0, 1.0, 1.0, 1.0]
    pwf = GetOpacityTransferFunction("c")
    pwf.RescaleTransferFunction(0.0, 1.0)
    points = []
    for c, a in OPACITY:
        points += [c, min(1.0, a * DENSITY), 0.5, 0.0]
    pwf.Points = points
    try:
        ext = reader.GetDataInformation().GetExtent()     # celije 0..N, kutija [0,1]^3
        h = 1.0 / max(int(ext[1] - ext[0]), 1)
    except Exception:
        h = 1.0 / 64
    set_prop(vol, "ScalarOpacityUnitDistance", 1.5 * h)
    set_prop(vol, "Shade", 1)
    step("dim: volumen (%s)" % VOLUME_MAPPER)

if SHOW_BOX:
    # Kutija simulacije je kocka 1 x 1 x 1 m, ali iznad plafona (z = ceiling_z) je sve cvrsto,
    # pa se crta samo dio sa zrakom: pravougaonik 1 x 1 x ceiling_z.
    cz = meta.get("ceiling_z", 0.376)
    box_src = Box(registrationName="okvir_sobe", XLength=1.0, YLength=1.0, ZLength=cz, Center=[0.5, 0.5, 0.5 * cz])
    box_disp = Show(Outline(registrationName="okvir", Input=box_src), view)
    try:
        ColorBy(box_disp, None)
    except Exception:
        pass
    box_disp.DiffuseColor = BOX_COLOR
    box_disp.AmbientColor = BOX_COLOR
    set_prop(box_disp, "LineWidth", 1.5)

# --- pogled ---
view.OrientationAxesVisibility = 0
cam = meta["camera"]
view.CameraPosition = cam["position"]
view.CameraFocalPoint = cam["focal_point"]
view.CameraViewUp = [0.0, 0.0, 1.0]
view.CameraViewAngle = cam.get("view_angle", 30.0)
set_prop(view, "UseColorPaletteForBackground", 0)
set_prop(view, "BackgroundColorMode", "Single Color")
set_prop(view, "UseGradientBackground", 0)
view.Background = [0.0, 0.0, 0.0]
if not SAFE_RENDERING:
    set_prop(view, "UseDepthPeeling", 1)            # poluprovidni slojevi dima i zid na kraju hodnika
    set_prop(view, "MaximumNumberOfPeels", 30)
    set_prop(view, "UseDepthPeelingForVolumes", 0)  # peeling + volumen zna srusiti ParaView
set_prop(view, "EnableRenderOnInteraction", 0)

scene = GetAnimationScene()
scene.UpdateAnimationUsingDataTimeSteps()
scene.GoToFirst()                                  # t = 0; Play pusta od pocetka
Render()
step("gotovo; Play pusta animaciju od pocetka")

if SAVE_FRAMES:
    os.makedirs(OUT_DIR, exist_ok=True)
    SaveAnimation(os.path.join(OUT_DIR, "S9.png"), view, ImageResolution=RESOLUTION, FrameRate=30)
    print("Slike su u: %s  (video: ffmpeg -framerate 30 -i S9.%%04d.png -pix_fmt yuv420p S9.mp4)" % OUT_DIR)
