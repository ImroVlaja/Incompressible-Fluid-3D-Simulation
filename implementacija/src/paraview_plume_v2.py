# -*- coding: utf-8 -*-
# ParaView skripta v2: dim iz fluid_serial. Temelji se na paraview_plume.py (isto ponasanje),
# a izgled dima se poboljsava postepeno, svaka izmjena ima svoj prekidac.
#
# Pokretanje: ParaView -> View -> Python Shell -> "Run Script" -> izaberi ovaj fajl,
#             ili:  pvpython paraview_plume_v2.py
# Ispis (opsezi c po koracima) se pojavi u Python Shell prozoru ili u terminalu (pvpython).
#
#   MODE = "iso"     vise slojeva poluprozirnih sivih izopovrsina (cesto izgleda kao dim, robustno)
#   MODE = "volume"  volumni prikaz (osjetljiviji na postavke; vidi napomene u kodu)
#
# Ako nesto izgleda lose, podesi prekidace od "sigurnog" prema "naprednom":
#   UPSAMPLE = 1, SMOOTH_SIGMA = 0, COLOR_BY_HEIGHT = True  ->  isto kao paraview_plume.py

import glob
import os

from paraview.simple import *

# ----------------------------- podesavanja -----------------------------------
try:
    _HERE = os.path.dirname(os.path.abspath(__file__))
except NameError:
    _HERE = os.getcwd()
SOURCE = os.path.join(_HERE, "..", "output", "fluid_S4_N32.pvd")   # <-- PROMIJENI
MODE = "iso"                  # "iso" ili "volume"
THEME = "dark"                # "dark" ili "light"
SAVE_FRAMES = False
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(SOURCE)), "frames")
RESOLUTION = [1280, 1280]
CACHE_ANIMATION = True
CACHE_LIMIT_MB = 2048

UPSAMPLE = 2           # gusce uzorkovanje (1 = iskljuceno). Glada povrsine; za N=64 dovoljno 2.
SMOOTH_SIGMA = 0.7     # Gaussovo zagladjivanje u vokselima (0 = iskljuceno)
COLOR_BY_HEIGHT = False  # True: boja po visini kao u staroj skripti; False: siva/bijela
PRINT_STATS = True     # ispisi min/max polja c za prvi, srednji i zadnji korak

# slojevi dima (nivo c, providnost): rijetki vanjski slojevi vrlo prozirni, jezgro gusce.
# Vise slojeva s malom providnoscu = mekan prelaz, slicno volumnom prikazu.
ISO_LEVELS = [(0.04, 0.05), (0.08, 0.06), (0.14, 0.08), (0.22, 0.10), (0.32, 0.13),
              (0.44, 0.17), (0.58, 0.22), (0.74, 0.30), (0.90, 0.40)]

# samo za MODE = "volume"
VOLUME_UNIT_DISTANCE = 0.25
VOLUME_OPACITY_SCALE = 0.6
# -----------------------------------------------------------------------------


def open_source(src):
    if any(ch in src for ch in "*?"):
        files = sorted(glob.glob(src))
        if not files:
            raise RuntimeError("Nema fajlova: %s" % src)
        print("Ucitavam %d fajl(ova), prvi: %s" % (len(files), files[0]))
        return OpenDataFile(files), files[0]
    if not os.path.exists(src):
        raise RuntimeError("Ne postoji: %s" % src)
    print("Ucitavam %s" % src)
    return OpenDataFile(src), src


def select_cell_arrays(reader, names):
    for prop in ("CellArrayStatus", "CellArrays", "CellData"):
        try:
            if prop in reader.ListProperties():
                setattr(reader, prop, names)
                return True
        except Exception:
            pass
    return False


def cell_point_data(inp, name):
    pts = CellDatatoPointData(registrationName=name, Input=inp)
    for prop, value in (("PassCellData", 0), ("ProcessAllArrays", 1)):
        try:
            setattr(pts, prop, value)
        except Exception:
            pass
    return pts


def set_prop(obj, prop, value):
    try:
        setattr(obj, prop, value)
        return True
    except Exception:
        return False


def set_preset(lut, name_list):
    for name in name_list:
        try:
            if lut.ApplyPreset(name, True):
                return
        except Exception:
            pass


if CACHE_ANIMATION:
    try:
        gs = GetSettingsProxy("GeneralSettings")
        gs.CacheGeometryForAnimation = 1
        gs.AnimationGeometryCacheLimit = CACHE_LIMIT_MB * 1024
    except Exception:
        pass

view = GetActiveViewOrCreate("RenderView")

reader, first = open_source(SOURCE)
RenameSource("fluid", reader)
select_cell_arrays(reader, ["c"])
_tv = getattr(reader, "TimestepValues", None)
times = [_tv] if isinstance(_tv, (int, float)) else list(_tv or [])

# --- dijagnostika: sta zaista pise u polju c (otkriva da li je problem u podacima ili u prikazu) ---
if PRINT_STATS and times:
    picks = sorted(set([times[0], times[len(times) // 2], times[-1]]))
    for t in picks:
        try:
            reader.UpdatePipeline(t)
            lo, hi = reader.CellData["c"].GetRange()
            print("[stats] t = %-8g  c: min = %.5f  max = %.5f" % (t, lo, hi))
        except Exception as e:
            print("[stats] t = %g: nije uspjelo (%s)" % (t, e))

# --- staticni dio (prepreka, okvir) ---
static_reader = OpenDataFile(first)
RenameSource("fluid_staticno", static_reader)
select_cell_arrays(static_reader, ["solid"])
static = ForceTime(registrationName="prvi_korak", Input=static_reader)
static.ForcedTime = times[0] if times else 0.0
static.IgnorePipelineTime = 1
static.UpdatePipeline()
has_solid = "solid" in static.CellData.keys()

pts = cell_point_data(reader, "pts")

# --- gusce uzorkovanje + zagladjivanje ---
smoke = pts
if UPSAMPLE > 1:
    try:
        ext = reader.GetDataInformation().GetExtent()
        n = int(ext[1] - ext[0])
    except Exception:
        n = 32
    dim = max(n * UPSAMPLE, 2) + 1
    smoke = ResampleToImage(registrationName="gusta_mreza", Input=pts)
    set_prop(smoke, "UseInputBounds", 1)
    set_prop(smoke, "SamplingDimensions", [dim, dim, dim])
    print("ResampleToImage: %d^3 -> %d^3" % (n, dim))
if SMOOTH_SIGMA > 0:
    try:
        sm = ImageGaussianSmooth(registrationName="zagladjeno", Input=smoke)
        set_prop(sm, "StandardDeviation", [SMOOTH_SIGMA] * 3)
        set_prop(sm, "RadiusFactor", 2.0)
        smoke = sm
    except Exception:
        print("ImageGaussianSmooth nije dostupan - preskacem zagladjivanje")

dark = THEME != "light"

if MODE == "iso":
    shades = [0.55 + 0.45 * i / max(len(ISO_LEVELS) - 1, 1) for i in range(len(ISO_LEVELS))]
    if not dark:
        shades = [0.65 - 0.5 * i / max(len(ISO_LEVELS) - 1, 1) for i in range(len(ISO_LEVELS))]
    for (value, opacity), g in zip(ISO_LEVELS, shades):
        iso = Contour(registrationName="iso_%g" % value, Input=smoke)
        iso.ContourBy = ["POINTS", "c"]
        iso.Isosurfaces = [value]
        if COLOR_BY_HEIGHT:
            calc = Calculator(registrationName="visina_%g" % value, Input=iso)
            calc.AttributeType = "Point Data"
            calc.Function = "coordsZ"
            calc.ResultArrayName = "height"
            disp = Show(calc, view)
            ColorBy(disp, ("POINTS", "height"))
            disp.SetScalarBarVisibility(view, False)
        else:
            disp = Show(iso, view)
            disp.ColorArrayName = ["POINTS", ""]
            col = [g, g, min(g * 1.03, 1.0)]
            disp.AmbientColor = col
            disp.DiffuseColor = col
        disp.Representation = "Surface"
        disp.Opacity = opacity
        disp.Specular = 0.15
        set_prop(disp, "Interpolation", "Gouraud")
    if COLOR_BY_HEIGHT:
        height_lut = GetColorTransferFunction("height")
        height_lut.AutomaticRescaleRangeMode = "Never"
        height_lut.RescaleTransferFunction(0.0, 1.0)
        set_preset(height_lut, ["Turbo", "Jet", "Rainbow Uniform"])

elif MODE == "volume":
    vol = Show(smoke, view)
    vol.SetRepresentationType("Volume")
    ColorBy(vol, ("POINTS", "c"))
    vol.SetScalarBarVisibility(view, False)
    c_lut = GetColorTransferFunction("c")
    c_lut.AutomaticRescaleRangeMode = "Never"
    c_lut.RescaleTransferFunction(0.0, 1.0)
    c_lut.RGBPoints = ([0.0, 0.45, 0.47, 0.52, 0.5, 0.78, 0.80, 0.84, 1.0, 1.0, 1.0, 1.0] if dark
                       else [0.0, 0.55, 0.57, 0.62, 0.5, 0.28, 0.29, 0.32, 1.0, 0.10, 0.10, 0.12])
    s = VOLUME_OPACITY_SCALE
    c_pwf = GetOpacityTransferFunction("c")
    c_pwf.Points = [0.00, 0.0, 0.5, 0.0,
                    0.08, 0.0, 0.5, 0.0,
                    0.25, min(0.10 * s, 1), 0.5, 0.0,
                    0.50, min(0.35 * s, 1), 0.5, 0.0,
                    0.80, min(0.65 * s, 1), 0.5, 0.0,
                    1.00, min(0.85 * s, 1), 0.5, 0.0]
    set_prop(vol, "ScalarOpacityUnitDistance", VOLUME_UNIT_DISTANCE)
else:
    raise RuntimeError('MODE mora biti "iso" ili "volume"')

# prepreka (S2)
if has_solid:
    obstacle = Contour(registrationName="prepreka", Input=cell_point_data(static, "pts_staticno"))
    obstacle.ContourBy = ["POINTS", "solid"]
    obstacle.Isosurfaces = [0.5]
    obs_disp = Show(obstacle, view)
    obs_disp.ColorArrayName = ["POINTS", ""]
    obs_disp.AmbientColor = [0.55, 0.55, 0.60]
    obs_disp.DiffuseColor = [0.55, 0.55, 0.60]
    obs_disp.Specular = 0.5

# okvir kutije
frame_rgb = [0.55, 0.60, 0.75] if dark else [0.45, 0.48, 0.55]
box = Outline(registrationName="kutija", Input=static)
box_disp = Show(box, view)
box_disp.DiffuseColor = frame_rgb
box_disp.AmbientColor = frame_rgb
set_prop(box_disp, "Opacity", 0.6)

# ----------------------------- pogled ----------------------------------------
view.OrientationAxesVisibility = 0
view.CameraPosition = [1.9, -1.9, 0.9]
view.CameraFocalPoint = [0.5, 0.5, 0.45]
view.CameraViewUp = [0.0, 0.0, 1.0]
view.CameraViewAngle = 30

set_prop(view, "UseColorPaletteForBackground", 0)
if not set_prop(view, "BackgroundColorMode", "Gradient"):
    set_prop(view, "UseGradientBackground", 1)
set_prop(view, "Background", [0.04, 0.05, 0.09] if dark else [0.82, 0.85, 0.90])
set_prop(view, "Background2", [0.20, 0.22, 0.30] if dark else [0.97, 0.98, 1.0])

if MODE == "iso":
    set_prop(view, "UseDepthPeeling", 1)
    set_prop(view, "MaximumNumberOfPeels", 50)

# ----------------------------- animacija -------------------------------------
scene = GetAnimationScene()
scene.UpdateAnimationUsingDataTimeSteps()
scene.GoToLast()
Render()

if SAVE_FRAMES:
    os.makedirs(OUT_DIR, exist_ok=True)
    SaveAnimation(os.path.join(OUT_DIR, "plume.png"), view, ImageResolution=RESOLUTION, FrameRate=15)
    print("Slike su u: %s  (video: ffmpeg -framerate 15 -i plume.%%04d.png -pix_fmt yuv420p plume.mp4)" % OUT_DIR)
