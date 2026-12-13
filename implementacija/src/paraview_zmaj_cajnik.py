# -*- coding: utf-8 -*-
# ParaView skripta za S10 (zmaj), S11 (cajnik) i S7/S8 (logorska vatra): obojen/teksturisan model + dim kao volumen.
# Kod zmaja je svjez dim narandzast (vatra) i blijedi u sivo (FIRE = False iskljucuje).
#
# Pokretanje: ParaView -> View -> Python Shell -> "Run Script" -> izaberi ovaj fajl,
#             ili:  pvpython paraview_zmaj_cajnik.py   /   paraview --script=paraview_zmaj_cajnik.py
# Prije toga (iz foldera implementacija):
#     fluid_serial S10 64 --export on --export-dir output/zmaj
#     fluid_serial S11 64 --export on --export-dir output/cajnik
# i podesi SOURCE ispod (scena se prepoznaje iz imena fajla: S10 = zmaj, S11 = cajnik).
#
# Dim se crta kao volumen direktno iz polja c (64^3 tacaka, bez gusce mreze, bez slojeva i bez zagladjivanja),
# pa nema vidljivih slojeva, a ParaView po frejmu radi samo jedno citanje .vti i jednu interpolaciju na tacke.
# Ranija verzija (14 iso slojeva na 129^3 + numpy zagladjivanje + kes geometrije svih frejmova) je trosila
# i preko 10 GB RAM-a i ucitavala se frejm po frejm.
#
# Model se crta iz models/zmaj_boja.vtp ili models/cajnik_boja.vtp (boja po vrhu, niz "rgb"); polozaj se uzima
# iz obstacle.stl koji fluid_serial upise pored .pvd. Ako .vtp ne postoji, crta se siva mreza iz obstacle.stl.

import os
import re
import sys

from paraview.simple import *

try:
    _HERE = os.path.dirname(os.path.abspath(__file__))
except NameError:                                  # "Run Script" u nekim verzijama nema __file__
    _HERE = os.getcwd()
SOURCE = os.path.join(_HERE, "..", "output", "cajnik", "fluid_S11_N64.pvd")   # <-- PROMIJENI
SCENE = None              # "zmaj", "cajnik", "kamp", "kamp_tinja"; None = iz imena fajla (S10, S11, S7, S8)
MODELS_DIR = os.path.join(_HERE, "..", "models")

VOLUME_MAPPER = "Smart"   # "Smart" = graficka kartica; "Ray Cast Only" = procesor (ako GPU javlja gresku)
DENSITY = 1.0             # mnozi providnost dima (npr. 1.4 = gusci dim, 0.7 = prozirniji)
SHADE = True              # sjencenje volumena: vide se pramenovi i uvijanje; False = mekse, ravnije
SHOW_BOX = False          # True: tanak okvir kutije simulacije
SAVE_FRAMES = False       # True: PNG za svaki korak (folder frames pored .pvd)
PLAYBACK_SECONDS = None
RESOLUTION = [1280, 1280]

# Kamera po sceni (zmaj iz profila; cajnik sprijeda i malo sa strane sipke).
CAMERA = {
    "zmaj": dict(position=[2.05, -1.55, 0.95], focal=[0.55, 0.48, 0.40], angle=28.0),
    "cajnik": dict(position=[1.15, -1.60, 0.78], focal=[0.42, 0.50, 0.42], angle=30.0),
    # S7/S8 logorska vatra: sprijeda, vatra lijevo, vjetar nosi dim udesno (S8 ima nizak dim, pa je kamera bliza)
    "kamp": dict(position=[0.86, -1.05, 0.62], focal=[0.52, 0.50, 0.30], angle=40.0),
    "kamp_tinja": dict(position=[0.80, -0.70, 0.40], focal=[0.50, 0.50, 0.10], angle=36.0),
}
# Obojeni model po sceni (models/<ime>_boja.vtp). Logorska vatra ima teksturisan model u models/logorska_vatra
# (vatra.vtp + tlo.vtp sa teksturama, tools/prepare_logorska_vatra.py), vec u koordinatama simulacije.
MODEL = {"zmaj": "zmaj", "cajnik": "cajnik"}
TEXTURED = {"kamp": "logorska_vatra", "kamp_tinja": "logorska_vatra"}
# Kamp: dim izlazi kroz zid x = 1 (vjetar); od x = FADE_X do zida se postepeno prozire (samo prikaz), da se ne vidi
# ravna ivica gdje dim nestaje. None = bez toga.
FADE_X = {"kamp": 0.88, "kamp_tinja": 0.88}
# Dim: (c, providnost). Rijetki rubovi skoro nevidljivi, jezgro poluprozirno.
OPACITY = [(0.0, 0.0), (0.03, 0.0), (0.10, 0.03), (0.30, 0.12), (0.60, 0.30), (1.0, 0.60)]
# Dim: (c, r, g, b). Rijedak dim malo plavkasto-siv, gust bijel.
COLORS = [(0.0, 0.78, 0.80, 0.85), (0.3, 0.93, 0.94, 0.96), (1.0, 1.0, 1.0, 1.0)]
OPACITY_UNIT_CELLS = 2.0  # duzina (u celijama) na kojoj dim ima providnost iz tabele

# Vatra (samo zmaj): svjez dim tik iz usta je narandzast, pa kako se hladi blijedi u sivo.
# "Starost" dima = theta / c (oboje izlaze zajedno iz usta, a theta se hladi): ~1 tik iz usta, pa pada.
# Dim se dijeli na dva volumena: vatra = c * f (narandzasto, bez sjencenja, "svijetli") i dim = c * (1 - f)
# (sivo, sa sjencenjem), gdje je f udio vatre (1 za svjez, 0 za ohladjen dim, glatki prelaz izmedju).
FIRE = True               # False: zmaj ima obican sivi dim kao cajnik
FIRE_START = 0.55         # starost ispod koje je dim potpuno siv
FIRE_FULL = 0.92          # starost iznad koje je dim potpuno vatra
FIRE_RATIO = 24.0 / 28.0  # thetaRate / smokeRate iz S10 (SimConfig.cpp): theta / c tik iz usta
FIRE_COLORS = [(0.0, 0.62, 0.10, 0.03), (0.2, 0.90, 0.28, 0.05), (0.5, 1.0, 0.55, 0.12), (1.0, 1.0, 0.86, 0.48)]
FIRE_OPACITY = [(0.0, 0.0), (0.03, 0.0), (0.10, 0.04), (0.30, 0.15), (0.60, 0.35), (1.0, 0.65)]
# sivi dim poslije vatre: gusci i malo svjetliji od obicnog, da se jasno vidi pored vatre
FIRE_SMOKE_COLORS = [(0.0, 0.68, 0.69, 0.72), (0.3, 0.86, 0.87, 0.89), (1.0, 0.97, 0.97, 0.98)]
FIRE_SMOKE_OPACITY = [(0.0, 0.0), (0.02, 0.0), (0.08, 0.05), (0.25, 0.20), (0.50, 0.42), (1.0, 0.75)]

# Programmable Filter: nizovi "vatra" i "dim" iz c i theta (po tackama).
# Pazi: ParaView u Programmable Filter uveze paraview.vtk.numpy_interface.algorithms, cije max/min/sum
# zamijene Pythonove, pa se ovdje koristi samo np.* i obicna aritmetika.
FIRE_SCRIPT = """
import numpy as np
src = inputs[0]
c = np.asarray(src.PointData['c'], dtype=np.float32)
try:
    th = np.asarray(src.PointData['theta'], dtype=np.float32)
    age = th / (c + 0.02) / %(ratio)r
    f = np.clip((age - %(a0)r) / (%(a1)r - %(a0)r), 0.0, 1.0)
    f = f * f * (3.0 - 2.0 * f)
except Exception as exc:
    print('[zmaj_cajnik] vatra: nema theta (%%s) - samo sivi dim' %% exc)
    f = np.zeros_like(c)
fade_x = %(fade)r
if fade_x is not None:
    x = np.asarray(src.Points, dtype=np.float32)[:, 0]
    t = np.clip((1.0 - x) / (1.0 - fade_x), 0.0, 1.0)
    c = c * (t * t * (3.0 - 2.0 * t))
output.PointData.append((c * f).astype(np.float32), 'vatra')
output.PointData.append((c * (1.0 - f)).astype(np.float32), 'dim')
"""


def set_prop(obj, prop, value):
    try:
        setattr(obj, prop, value)
        return True
    except Exception:
        return False


def step(msg):
    print("[zmaj_cajnik] " + msg)
    try:
        sys.stdout.flush()
    except Exception:
        pass


def bounds_of(src):
    src.UpdatePipeline()
    return src.GetDataInformation().GetBounds()


if not os.path.exists(SOURCE):
    raise RuntimeError("Ne postoji %s - pokreni fluid_serial S10/S11 ... --export on i podesi SOURCE" % SOURCE)
base = os.path.basename(SOURCE)
scene_name = SCENE
if scene_name is None:
    m = re.search(r"fluid_(S\d+)_N", base)
    scene_name = {"S10": "zmaj", "S11": "cajnik", "S7": "kamp", "S8": "kamp_tinja"}.get(m.group(1) if m else "", "zmaj")
m_n = re.search(r"_N(\d+)", base)
n_cells = int(m_n.group(1)) if m_n else 64      # celije po osi; kutija je [0,1]^3
h = 1.0 / n_cells
cam = CAMERA[scene_name]
step("scena: %s, N = %d" % (scene_name, n_cells))

# Bez kesa geometrije za animaciju: za volumen ne pomaze, a drzi sve frejmove u RAM-u.
try:
    GetSettingsProxy("GeneralSettings").CacheGeometryForAnimation = 0
except Exception:
    pass

view = GetActiveViewOrCreate("RenderView")

# --- model ---
mesh_file = os.path.join(os.path.dirname(os.path.abspath(SOURCE)), "obstacle.stl")
vtp_file = os.path.join(MODELS_DIR, MODEL.get(scene_name, scene_name) + "_boja.vtp")
if not os.path.exists(mesh_file):
    raise RuntimeError("Nema %s (fluid_serial ga pise uz --export on)" % mesh_file)
placed = STLReader(registrationName="prepreka_stl", FileNames=[mesh_file])
tex_dir = os.path.join(MODELS_DIR, TEXTURED[scene_name]) if scene_name in TEXTURED else None
if tex_dir and os.path.exists(os.path.join(tex_dir, "vatra.vtp")):
    # teksturisan model (vatra sa zarom + sumsko tlo); nocna scena: tamna pozadina
    for part, tex in (("vatra", "vatra.jpg"), ("tlo", "tlo.jpg")):
        part_src = XMLPolyDataReader(registrationName=part, FileName=[os.path.join(tex_dir, part + ".vtp")])
        part_disp = Show(part_src, view)
        part_disp.Representation = "Surface"
        ColorBy(part_disp, None)
        part_disp.Texture = CreateTexture(os.path.join(tex_dir, "textures", tex))
        set_prop(part_disp, "RepeatTextures", 1)
        part_disp.Ambient = 0.32
        part_disp.Diffuse = 0.95
        part_disp.Specular = 0.2
    Hide(placed, view)
    step("model: %s (teksture)" % tex_dir)
elif os.path.exists(vtp_file):
    # p_sim = centar + s * p_fajl: mjerilo i pomak iz ogradjujucih kvadara (model je samo skaliran i pomjeren)
    model = XMLPolyDataReader(registrationName=scene_name + "_boja", FileName=[vtp_file])
    b0, b1 = bounds_of(model), bounds_of(placed)
    ext0 = max(b0[1] - b0[0], b0[3] - b0[2], b0[5] - b0[4])
    ext1 = max(b1[1] - b1[0], b1[3] - b1[2], b1[5] - b1[4])
    s = ext1 / ext0
    c0 = [0.5 * (b0[0] + b0[1]), 0.5 * (b0[2] + b0[3]), 0.5 * (b0[4] + b0[5])]
    c1 = [0.5 * (b1[0] + b1[1]), 0.5 * (b1[2] + b1[3]), 0.5 * (b1[4] + b1[5])]
    moved = Transform(registrationName=scene_name, Input=model)
    moved.Transform = "Transform"
    moved.Transform.Scale = [s, s, s]                  # ParaView: prvo mjerilo, pa pomak
    moved.Transform.Translate = [c1[i] - s * c0[i] for i in range(3)]
    disp = Show(moved, view)
    disp.Representation = "Surface"
    ColorBy(disp, ("POINTS", "rgb"))
    set_prop(disp, "MapScalars", 0)                    # "rgb" su vec boje (0-255)
    set_prop(disp, "InterpolateScalarsBeforeMapping", 0)
    disp.SetScalarBarVisibility(view, False)
    disp.Specular = 0.35
    set_prop(disp, "SpecularPower", 30.0)
    Hide(placed, view)
    step("model: %s" % vtp_file)
else:
    smooth = SurfaceNormals(registrationName="prepreka_normale", Input=placed)
    disp = Show(smooth, view)
    disp.Representation = "Surface"
    disp.AmbientColor = [0.78, 0.78, 0.82]
    disp.DiffuseColor = [0.78, 0.78, 0.82]
    step("model: %s (sivo)" % mesh_file)

# --- dim / para: volumen ---
use_fire = FIRE and scene_name in ("zmaj", "kamp", "kamp_tinja")
reader = OpenDataFile(SOURCE)
RenameSource("dim_" + scene_name, reader)
try:
    reader.CellArrays = ["c", "theta"] if use_fire else ["c"]   # brzina i ostalo se ne citaju
except Exception:
    pass
pts = CellDatatoPointData(registrationName="dim_tacke", Input=reader)
set_prop(pts, "PassCellData", 0)


def show_volume(src, array, colors, opacity, shade):
    """Jedan volumen obojen nizom array (tacke), raspon 0..1, bez legende."""
    rep_ = Show(src, view)
    rep_.SetRepresentationType("Volume")
    set_prop(rep_, "VolumeRenderingMode", VOLUME_MAPPER)
    ColorBy(rep_, ("POINTS", array))
    rep_.SetScalarBarVisibility(view, False)
    lut_ = GetColorTransferFunction(array)
    lut_.AutomaticRescaleRangeMode = "Never"
    lut_.RescaleTransferFunction(0.0, 1.0)
    lut_.RGBPoints = [v for point in colors for v in point]
    pwf_ = GetOpacityTransferFunction(array)
    pwf_.RescaleTransferFunction(0.0, 1.0)
    pwf_.Points = [v for c, a in opacity for v in (c, min(1.0, a * DENSITY), 0.5, 0.0)]
    set_prop(rep_, "ScalarOpacityUnitDistance", OPACITY_UNIT_CELLS * h)
    set_prop(rep_, "Shade", 1 if shade else 0)
    set_prop(rep_, "Ambient", 0.45)
    set_prop(rep_, "Diffuse", 0.7)
    set_prop(rep_, "Specular", 0.0)
    return rep_


if use_fire:
    split = ProgrammableFilter(registrationName="vatra_i_dim", Input=pts)
    set_prop(split, "OutputDataSetType", "Same as Input")
    set_prop(split, "CopyArrays", 0)
    split.Script = FIRE_SCRIPT % {"ratio": float(FIRE_RATIO), "a0": float(FIRE_START), "a1": float(FIRE_FULL),
                                  "fade": FADE_X.get(scene_name)}
    show_volume(split, "dim", FIRE_SMOKE_COLORS, FIRE_SMOKE_OPACITY, SHADE)
    # isti podaci jos jednom (ParaView ne moze isti izvor dvaput u istom pogledu): kopija samo za vatru
    flame = Calculator(registrationName="vatra", Input=split)
    set_prop(flame, "AttributeType", "Point Data")
    flame.ResultArrayName = "plamen"
    flame.Function = "vatra"
    show_volume(flame, "plamen", FIRE_COLORS, FIRE_OPACITY, False)   # bez sjencenja: vatra "svijetli"
    step("dim: volumen + vatra (%s)" % VOLUME_MAPPER)
else:
    show_volume(pts, "c", COLORS, OPACITY, SHADE)
    step("dim: volumen (%s)" % VOLUME_MAPPER)

if SHOW_BOX:
    box = Outline(registrationName="kutija", Input=reader)
    box_disp = Show(box, view)
    box_disp.DiffuseColor = [0.55, 0.60, 0.75]
    box_disp.AmbientColor = [0.55, 0.60, 0.75]
    set_prop(box_disp, "Opacity", 0.6)

# --- pogled ---
view.OrientationAxesVisibility = 0
view.CameraPosition = cam["position"]
view.CameraFocalPoint = cam["focal"]
view.CameraViewUp = [0.0, 0.0, 1.0]
view.CameraViewAngle = cam["angle"]
set_prop(view, "UseColorPaletteForBackground", 0)
if not set_prop(view, "BackgroundColorMode", "Gradient"):
    set_prop(view, "UseGradientBackground", 1)
night = scene_name in TEXTURED      # logorska vatra: noc (tamnija pozadina, kao fluid_app)
set_prop(view, "Background", [0.003, 0.004, 0.006] if night else [0.04, 0.05, 0.09])
set_prop(view, "Background2", [0.003, 0.004, 0.006] if night else [0.20, 0.22, 0.30])   # noc: jednobojno, bez linije horizonta

scene = GetAnimationScene()
scene.UpdateAnimationUsingDataTimeSteps()
scene.GoToFirst()
#scene.GoToLast()                                       # zadnji korak (dim se odmah vidi); Play pusta od pocetka
Render()
try:
    times = list(reader.TimestepValues)
    reader.UpdatePipeline(times[-1])
    lo, hi = reader.CellData["c"].GetRange()
    step("zadnji korak t = %.2f s: c u [%.4f, %.4f]" % (times[-1], lo, hi))
except Exception as exc:
    step("provjera opsega c nije uspjela (%s)" % exc)
step("gotovo; Play za animaciju od pocetka")

if SAVE_FRAMES:
    out_dir = os.path.join(os.path.dirname(os.path.abspath(SOURCE)), "frames")
    os.makedirs(out_dir, exist_ok=True)
    SaveAnimation(os.path.join(out_dir, scene_name + ".png"), view, ImageResolution=RESOLUTION, FrameRate=20)
    step("slike: %s (video: ffmpeg -framerate 20 -i %s.%%04d.png -pix_fmt yuv420p %s.mp4)"
         % (out_dir, scene_name, scene_name))