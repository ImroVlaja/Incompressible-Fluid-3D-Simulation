# -*- coding: utf-8 -*-
# ParaView skripta: efektan prikaz dima iz fluid_serial.
#
# Pokretanje: u ParaView-u  View -> Python Shell -> dugme "Run Script" -> izaberi ovaj fajl,
#             ili:  pvpython paraview_plume.py   /   paraview --script=paraview_plume.py
# Prije toga podesi SOURCE ispod.
#
#   MODE = "iso"    poluprozirne izopovrsine dima (vise nivoa), boja po visini + siva prepreka (S2)
#   MODE = "volume" volumni prikaz dima (bez izopovrsina)
#
# Ulaz (SOURCE), bilo koje od:
#   - fluid_<S>_N<n>.pvd     kolekcija koju pise fluid_serial --export on (preporuceno: fizicko vrijeme)
#   - fluid_<S>_N<n>.vtkhdf  jedan fajl, iz tools/vti_to_vtkhdf.py (ParaView >= 5.12)
#   - obrazac "fluid_S2_N32_*.vti" (stari nacin; radi i sa starim ASCII fajlovima)
#
# Prepreka zadana mrezom: fluid_serial ... --mesh model.stl --export on upisuje obstacle.stl pored .pvd
# (vec u koordinatama simulacije); skripta ga sama pronalazi i crta kao glatku povrs.
#
# Zbog brzine ucitavanja i reprodukcije:
#   - cita se samo polje "c" (velocity se za prikaz ne koristi: 3/5 podataka manje po frameu);
#   - prepreka (solid) i okvir kutije se racunaju JEDNOM iz prvog koraka (ForceTime), ne u svakom frameu;
#   - CellDatatoPointData ne prosljedjuje celijske nizove dalje (manje memorije i kopiranja);
#   - kesiranje geometrije animacije: drugo i svako sljedece pustanje ne cita fajlove ponovo.
# Za najbrze ucitavanje izvozi u binarnom formatu (podrazumijevano u fluid_serial):
#   fluid_serial S2 64 400 --export on --export-fields c,solid

import glob
import os

from paraview.simple import *

try:
    _HERE = os.path.dirname(os.path.abspath(__file__))
except NameError:                                  # "Run Script" u nekim verzijama nema __file__
    _HERE = os.getcwd()
SOURCE = os.path.join(_HERE, "..", "output", "fluid_S9_N64.pvd")   # <-- PROMIJENI (.pvd, .vtkhdf ili *.vti)
MODE = "iso"                                      # "iso" ili "volume"
SAVE_FRAMES = False                               # True: snimi PNG sliku za svaki korak
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(SOURCE)), "frames")
RESOLUTION = [1280, 1280]                         # parni brojevi (zbog videa)
MESH_FILE = os.path.join(os.path.dirname(os.path.abspath(SOURCE)), "obstacle.stl")   # pise fluid_serial --mesh ... --export on
CACHE_ANIMATION = True                            # drzi geometriju frameova u memoriji (brzo ponovno pustanje)
CACHE_LIMIT_MB = 2048                             # gornja granica tog kesa

# nivoi dima i njihova prozirnost (od spoljnjeg, rijetkog ka gustom jezgru)
ISO_LEVELS = [(0.05, 0.18), (0.15, 0.28), (0.35, 0.45), (0.60, 0.70)]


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


def set_preset(lut, name_list):
    """Primijeni prvu paletu koju ova verzija ParaView-a poznaje."""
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
select_cell_arrays(reader, ["c"])                 # samo dim; brzina se ne crta
_tv = getattr(reader, "TimestepValues", None)
times = [_tv] if isinstance(_tv, (int, float)) else list(_tv or [])

# Staticni dio (prepreka, okvir): drugi citac zakucan na prvi korak, racuna se jednom
static_reader = OpenDataFile(first)
RenameSource("fluid_staticno", static_reader)
select_cell_arrays(static_reader, ["solid"])
static = ForceTime(registrationName="prvi_korak", Input=static_reader)
static.ForcedTime = times[0] if times else 0.0
static.IgnorePipelineTime = 1
static.UpdatePipeline()
has_solid = "solid" in static.CellData.keys()

pts = cell_point_data(reader, "pts")              # polja su po celijama; izopovrsine trebaju tacke

if MODE == "iso":
    for value, opacity in ISO_LEVELS:
        iso = Contour(registrationName="iso_%g" % value, Input=pts)
        iso.ContourBy = ["POINTS", "c"]
        iso.Isosurfaces = [value]

        # boja po visini (z): hladno pri dnu, toplo pri vrhu
        calc = Calculator(registrationName="visina_%g" % value, Input=iso)
        calc.AttributeType = "Point Data"
        calc.Function = "coordsZ"
        calc.ResultArrayName = "height"

        disp = Show(calc, view)
        disp.Representation = "Surface"
        ColorBy(disp, ("POINTS", "height"))
        disp.Opacity = opacity
        disp.Specular = 0.4
        disp.SetScalarBarVisibility(view, False)

    height_lut = GetColorTransferFunction("height")
    height_lut.AutomaticRescaleRangeMode = "Never"
    height_lut.RescaleTransferFunction(0.0, 1.0)
    set_preset(height_lut, ["Turbo", "Jet", "Rainbow Uniform"])

    # prepreka (S2): maska solid = 1, iz prvog koraka (ne mijenja se u vremenu)
    # (ako postoji obstacle.stl, prepreka se crta kao glatka mreza ispod, a ne kao maska celija)
    if has_solid and not os.path.exists(MESH_FILE):
        obstacle = Contour(registrationName="prepreka", Input=cell_point_data(static, "pts_staticno"))
        obstacle.ContourBy = ["POINTS", "solid"]
        obstacle.Isosurfaces = [0.5]
        obs_disp = Show(obstacle, view)

        obs_disp.ColorArrayName = ["POINTS", ""]
        obs_disp.AmbientColor = [0.78, 0.78, 0.82]
        obs_disp.DiffuseColor = [0.78, 0.78, 0.82]
        obs_disp.Specular = 0.6 

elif MODE == "volume":
    vol = Show(pts, view)
    vol.SetRepresentationType("Volume")
    ColorBy(vol, ("POINTS", "c"))
    c_lut = GetColorTransferFunction("c")
    c_lut.AutomaticRescaleRangeMode = "Never"
    c_lut.RescaleTransferFunction(0.0, 1.0)
    set_preset(c_lut, ["Turbo", "Jet", "Rainbow Uniform"])
    # providnost: (c, providnost, sredina, ostrina); malo dima = skoro providno
    c_pwf = GetOpacityTransferFunction("c")
    c_pwf.Points = [0.0, 0.0, 0.5, 0.0,
                    0.05, 0.0, 0.5, 0.0,
                    0.30, 0.35, 0.5, 0.0,
                    1.00, 0.90, 0.5, 0.0]
else:
    raise RuntimeError('MODE mora biti "iso" ili "volume"')

# prepreka zadana mrezom (--mesh): originalna trouglasta povrs, ne maska celija; ne mijenja se u vremenu
if os.path.exists(MESH_FILE):
    mesh_src = OpenDataFile(MESH_FILE)
    RenameSource("prepreka_mreza", mesh_src)
    mesh_smooth = SurfaceNormals(registrationName="prepreka_normale", Input=mesh_src)   # glatko sjencenje
    mesh_disp = Show(mesh_smooth, view)
    mesh_disp.Representation = "Surface"
    mesh_disp.ColorArrayName = ["POINTS", ""]
    mesh_disp.AmbientColor = [0.78, 0.78, 0.82]
    mesh_disp.DiffuseColor = [0.78, 0.78, 0.82]
    mesh_disp.Specular = 0.6
    print("Prepreka (mreza): %s" % MESH_FILE)

# okvir kutije (staticno)
box = Outline(registrationName="kutija", Input=static)
box_disp = Show(box, view)
box_disp.DiffuseColor = [0.6, 0.65, 0.8]
box_disp.AmbientColor = [0.6, 0.65, 0.8]

view.OrientationAxesVisibility = 0
view.CameraPosition = [1.9, -1.9, 0.9]
view.CameraFocalPoint = [0.5, 0.5, 0.45]
view.CameraViewUp = [0.0, 0.0, 1.0]               # z je "gore"
view.CameraViewAngle = 30

# tamna pozadina sa prelivom (nazivi svojstava se razlikuju po verzijama ParaView-a)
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

# ispravne poluprozirne povrsi (vise slojeva dima); peeling staje cim nema vise slojeva
for prop, value in (("UseDepthPeeling", 1), ("MaximumNumberOfPeels", 50)):
    try:
        setattr(view, prop, value)
    except Exception:
        pass

scene = GetAnimationScene()
scene.UpdateAnimationUsingDataTimeSteps()          # "Snap To TimeSteps": tacno vremena iz fajla
scene.GoToLast()                                   # prikazi zadnji korak; Play pusta od pocetka
Render()

if SAVE_FRAMES:
    os.makedirs(OUT_DIR, exist_ok=True)
    SaveAnimation(os.path.join(OUT_DIR, "plume.png"), view, ImageResolution=RESOLUTION, FrameRate=15)
    print("Slike su u: %s  (video: ffmpeg -framerate 15 -i plume.%%04d.png -pix_fmt yuv420p plume.mp4)" % OUT_DIR)
