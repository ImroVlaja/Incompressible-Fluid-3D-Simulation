# -*- coding: utf-8 -*-
# ParaView skripta: efektan prikaz dima iz fluid_serial (.vti serija).
#
# Pokretanje: u ParaView-u  View -> Python Shell -> dugme "Run Script" -> izaberi ovaj fajl.
# Prije toga podesi FOLDER i PATTERN ispod.
#
#   MODE = "iso"    poluprozirne izopovrsine dima (vise nivoa), boja po visini + siva prepreka (S2)
#   MODE = "volume" volumni prikaz dima (bez izopovrsina)
#
# Napomena: ova skripta nije isprobana u samom ParaView-u (u okruzenju u kojem je pisana ParaView nije
# dostupan). Isti nacin crtanja (izopovrsine + dubinsko "peeling" prozirnosti) isproban je sa VTK-om
# istog porijekla. Ako ParaView prijavi gresku u nekoj liniji, javi tacan tekst poruke.

import glob
import os

from paraview.simple import *

# ----------------------------- podesavanja -----------------------------------
FOLDER = r"C:\Users\imroo\OneDrive\Desktop\prs\Incompressible-Fluid-3D-Simulation\implementacija\output"   # <-- PROMIJENI
PATTERN = "fluid_S2_N32_*.vti"                    # npr. fluid_S2_N64_*.vti
MODE = "iso"                                      # "iso" ili "volume"
SAVE_FRAMES = False                               # True: snimi PNG sliku za svaki korak
OUT_DIR = os.path.join(FOLDER, "frames")
RESOLUTION = [1280, 1280]                         # parni brojevi (zbog videa)

# nivoi dima i njihova prozirnost (od spoljnjeg, rijetkog ka gustom jezgru)
ISO_LEVELS = [(0.05, 0.18), (0.15, 0.28), (0.35, 0.45), (0.60, 0.70)]
# -----------------------------------------------------------------------------

files = sorted(glob.glob(os.path.join(FOLDER, PATTERN)))
if not files:
    raise RuntimeError("Nema fajlova: %s" % os.path.join(FOLDER, PATTERN))
print("Ucitavam %d fajl(ova), prvi: %s" % (len(files), files[0]))

view = GetActiveViewOrCreate("RenderView")

reader = OpenDataFile(files)                      # serija -> vremenski koraci po redoslijedu fajlova
RenameSource("fluid", reader)

# polja su po celijama; za izopovrsine i volumni prikaz trebaju vrijednosti u tackama
pts = CellDatatoPointData(registrationName="pts", Input=reader)


def set_preset(lut, name_list):
    """Primijeni prvu paletu koju ova verzija ParaView-a poznaje."""
    for name in name_list:
        try:
            if lut.ApplyPreset(name, True):
                return
        except Exception:
            pass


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

    # prepreka (S2): maska solid = 1; u S1 je izopovrs prazna
    obstacle = Contour(registrationName="prepreka", Input=pts)
    obstacle.ContourBy = ["POINTS", "solid"]
    obstacle.Isosurfaces = [0.5]
    obs_disp = Show(obstacle, view)
    ColorBy(obs_disp, None)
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

# okvir kutije
box = Outline(registrationName="kutija", Input=reader)
box_disp = Show(box, view)
box_disp.DiffuseColor = [0.6, 0.65, 0.8]
box_disp.AmbientColor = [0.6, 0.65, 0.8]

# ----------------------------- pogled ----------------------------------------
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

# ispravne poluprozirne povrsi (vise slojeva dima)
for prop, value in (("UseDepthPeeling", 1), ("MaximumNumberOfPeels", 50)):
    try:
        setattr(view, prop, value)
    except Exception:
        pass

# ----------------------------- animacija -------------------------------------
scene = GetAnimationScene()
scene.UpdateAnimationUsingDataTimeSteps()
scene.GoToLast()                                   # prikazi zadnji korak; Play pusta od pocetka
Render()

if SAVE_FRAMES:
    os.makedirs(OUT_DIR, exist_ok=True)
    SaveAnimation(os.path.join(OUT_DIR, "plume.png"), view, ImageResolution=RESOLUTION, FrameRate=15)
    print("Slike su u: %s  (video: ffmpeg -framerate 15 -i plume.%%04d.png -pix_fmt yuv420p plume.mp4)" % OUT_DIR)
