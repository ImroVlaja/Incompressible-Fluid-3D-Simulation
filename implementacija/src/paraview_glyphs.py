# -*- coding: utf-8 -*-
# ParaView skripta: strelice brzine (glyph) iz fluid_serial.
#
# Pokretanje: u ParaView-u  View -> Python Shell -> dugme "Run Script" -> izaberi ovaj fajl,
#             ili:  pvpython paraview_glyphs.py   /   paraview --script=paraview_glyphs.py
# Prije toga podesi SOURCE ispod.
#
#   MODE = "glyph"   strelice brzine (Cell Data to Point Data -> Glyph, Orientation = velocity)
#   MODE = "slice"   presjek (normala Y) obojen sa c
#   MODE = "both"    presjek dima + strelice brzine preko njega
#
# Ulaz (SOURCE), bilo koje od:
#   - fluid_<S>_N<n>.pvd     kolekcija koju pise fluid_serial --export on
#   - fluid_<S>_N<n>.vtkhdf  jedan fajl, iz tools/vti_to_vtkhdf.py (ParaView >= 5.12)
#   - obrazac "fluid_S2_N32_*.vti"
#
# Za S2 se prepreka (solid) prikazuje sivo, racuna se jednom iz prvog koraka.
# Izvezi polja c, velocity i solid:
#   fluid_serial S2 64 400 --export on --export-fields c,velocity,solid

import glob
import os

from paraview.simple import *

# ----------------------------- podesavanja -----------------------------------
try:
    _HERE = os.path.dirname(os.path.abspath(__file__))
except NameError:
    _HERE = os.getcwd()
SOURCE = os.path.join(_HERE, "..", "output", "fluid_S1_N32.pvd")   # <-- PROMIJENI (.pvd, .vtkhdf ili *.vti)
MODE = "glyph"                                    # "glyph", "slice" ili "both"
SAVE_FRAMES = False                               # True: snimi PNG sliku za svaki korak
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(SOURCE)), "frames")
RESOLUTION = [1280, 1280]
CACHE_ANIMATION = True
CACHE_LIMIT_MB = 2048

# --- strelice ---
GLYPH_STRIDE = 1            # crtaj svaku N-tu tacku (povecaj ako je previse strelica, npr. 2 ili 3)
ARROW_SIZE = 0.06           # velicina strelice (kutija je 1x1x1)
SCALE_BY_SPEED = False      # True: duzina strelice proporcionalna brzini
C_MIN = 0.02                # crtaj strelice samo gdje je dim c >= C_MIN (None = svugdje)
COLOR_BY_SPEED = True       # True: boja po brzini; False: sve crvene
VEL_RANGE = None            # npr. [0.0, 2.0] za fiksan raspon boja; None = prati podatke kroz vrijeme

# --- presjek (slice) ---
SLICE_NORMAL = [0.0, 1.0, 0.0]
SLICE_ORIGIN = [0.5, 0.5, 0.5]
# -----------------------------------------------------------------------------


def open_source(src):
    """Otvori seriju; vraca (citac, prvi_fajl_za_staticne_podatke)."""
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
    """Ucitaj samo navedene celijske nizove (naziv svojstva zavisi od citaca/verzije)."""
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


def threshold_above(inp, array, value, name):
    """Zadrzi samo tacke gdje je array >= value (radi i sa starim i sa novim ParaView-om)."""
    th = Threshold(registrationName=name, Input=inp)
    th.Scalars = ["POINTS", array]
    try:                                           # ParaView >= 5.10
        th.LowerThreshold = value
        th.UpperThreshold = 1.0e30
        th.ThresholdMethod = "Between"
    except Exception:                              # stariji
        th.ThresholdRange = [value, 1.0e30]
    return th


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
        gs.AnimationGeometryCacheLimit = CACHE_LIMIT_MB * 1024   # u kB
    except Exception:
        pass

view = GetActiveViewOrCreate("RenderView")

reader, first = open_source(SOURCE)
RenameSource("fluid", reader)
select_cell_arrays(reader, ["c", "velocity"])
_tv = getattr(reader, "TimestepValues", None)
times = [_tv] if isinstance(_tv, (int, float)) else list(_tv or [])

# --- staticni dio (prepreka, okvir): citac zakucan na prvi korak ---
static_reader = OpenDataFile(first)
RenameSource("fluid_staticno", static_reader)
select_cell_arrays(static_reader, ["solid"])
static = ForceTime(registrationName="prvi_korak", Input=static_reader)
static.ForcedTime = times[0] if times else 0.0
static.IgnorePipelineTime = 1
static.UpdatePipeline()
has_solid = "solid" in static.CellData.keys()

pts = cell_point_data(reader, "pts")              # polja su po celijama; glyph i slice trebaju tacke

if MODE not in ("glyph", "slice", "both"):
    raise RuntimeError('MODE mora biti "glyph", "slice" ili "both"')

# ----------------------------- presjek dima ----------------------------------
if MODE in ("slice", "both"):
    sl = Slice(registrationName="presjek", Input=pts)
    sl.SliceType = "Plane"
    sl.SliceType.Origin = SLICE_ORIGIN
    sl.SliceType.Normal = SLICE_NORMAL
    sl_disp = Show(sl, view)
    sl_disp.Representation = "Surface"
    ColorBy(sl_disp, ("POINTS", "c"))
    c_lut = GetColorTransferFunction("c")
    c_lut.AutomaticRescaleRangeMode = "Never"
    c_lut.RescaleTransferFunction(0.0, 1.0)         # isti raspon u svim koracima
    set_preset(c_lut, ["Turbo", "Jet", "Rainbow Uniform"])
    sl_disp.SetScalarBarVisibility(view, True)

# ----------------------------- strelice brzine -------------------------------
if MODE in ("glyph", "both"):
    glyph_in = pts
    if C_MIN is not None:
        glyph_in = threshold_above(pts, "c", C_MIN, "samo_gdje_ima_dima")

    gl = Glyph(registrationName="strelice", Input=glyph_in, GlyphType="Arrow")
    gl.OrientationArray = ["POINTS", "velocity"]
    if SCALE_BY_SPEED:
        gl.ScaleArray = ["POINTS", "velocity"]
        try:
            gl.VectorScaleMode = "Scale by Magnitude"
        except Exception:
            pass
    else:
        gl.ScaleArray = ["POINTS", "No scale array"]
    gl.ScaleFactor = ARROW_SIZE
    for prop, value in (("GlyphMode", "Every Nth Point"), ("Stride", GLYPH_STRIDE)):
        try:
            setattr(gl, prop, value)
        except Exception:
            pass

    gl_disp = Show(gl, view)
    gl_disp.Representation = "Surface"
    gl_disp.Specular = 0.3
    if COLOR_BY_SPEED:
        ColorBy(gl_disp, ("POINTS", "velocity", "Magnitude"))
        v_lut = GetColorTransferFunction("velocity")
        if VEL_RANGE is not None:
            v_lut.AutomaticRescaleRangeMode = "Never"
            v_lut.RescaleTransferFunction(VEL_RANGE[0], VEL_RANGE[1])
        else:
            v_lut.AutomaticRescaleRangeMode = "Grow and update every timestep"
        set_preset(v_lut, ["Inferno (matplotlib)", "Plasma (matplotlib)", "Black-Body Radiation"])
        gl_disp.SetScalarBarVisibility(view, True)
    else:
        ColorBy(gl_disp, None)
        gl_disp.DiffuseColor = [0.8, 0.05, 0.1]
        gl_disp.AmbientColor = [0.8, 0.05, 0.1]

# ----------------------------- prepreka i okvir ------------------------------
if has_solid:
    obstacle = Contour(registrationName="prepreka", Input=cell_point_data(static, "pts_staticno"))
    obstacle.ContourBy = ["POINTS", "solid"]
    obstacle.Isosurfaces = [0.5]
    obs_disp = Show(obstacle, view)
    obs_disp.ColorArrayName = ["POINTS", ""]
    obs_disp.AmbientColor = [0.78, 0.78, 0.82]
    obs_disp.DiffuseColor = [0.78, 0.78, 0.82]
    obs_disp.Specular = 0.6

box = Outline(registrationName="kutija", Input=static)
box_disp = Show(box, view)
box_disp.DiffuseColor = [0.6, 0.65, 0.8]
box_disp.AmbientColor = [0.6, 0.65, 0.8]

# ----------------------------- pogled ----------------------------------------
view.OrientationAxesVisibility = 0
view.CameraPosition = [1.9, -1.9, 0.9]
view.CameraFocalPoint = [0.5, 0.5, 0.45]
view.CameraViewUp = [0.0, 0.0, 1.0]               # z je "gore"
view.CameraViewAngle = 30

try:
    view.UseColorPaletteForBackground = 0
except Exception:
    pass
try:
    view.BackgroundColorMode = "Gradient"
except Exception:
    try:
        view.UseGradientBackground = 1
    except Exception:
        pass
for prop, value in (("Background", [0.04, 0.05, 0.09]), ("Background2", [0.20, 0.22, 0.30])):
    try:
        setattr(view, prop, value)
    except Exception:
        pass

# ----------------------------- animacija -------------------------------------
scene = GetAnimationScene()
scene.UpdateAnimationUsingDataTimeSteps()          # "Snap To TimeSteps"
scene.GoToLast()                                   # prikazi zadnji korak; Play pusta od pocetka
Render()

if SAVE_FRAMES:
    os.makedirs(OUT_DIR, exist_ok=True)
    SaveAnimation(os.path.join(OUT_DIR, "glyphs.png"), view, ImageResolution=RESOLUTION, FrameRate=15)
    print("Slike su u: %s  (video: ffmpeg -framerate 15 -i glyphs.%%04d.png -pix_fmt yuv420p glyphs.mp4)" % OUT_DIR)
