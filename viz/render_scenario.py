# -*- coding: utf-8 -*-
"""Volumni 3D prikaz dima/tinte u ParaView-u: PNG sekvenca, video i .pvsm stanje.

Pokretanje (ParaView-ov Python, ne obicni python):
    pvpython viz/render_scenario.py implementacija/output/fluid_S3_N64.pvd
    pvpython viz/render_scenario.py implementacija/output/fluid_S5_N128.pvd --video S5.avi
    pvpython viz/render_scenario.py <pvd> --scenario S5 --resolution 1920 1080 --no-frames

Podaci: fluid_serial ... --viz --export on (uz --viz izvozi samo c, theta u S3 i solid u S2,
svakih 5 koraka; S5 svakih 4). Primjer:
    fluid_serial --scenario S3 --N 64 --viz --export on
    fluid_serial --scenario S5 --N 128 --export on

Izlaz: viz/renders/<scenarij>/frame.NNNN.png, opciono video u istom folderu i viz/<scenarij>.pvsm
(stanje koje se otvara u ParaView-u: File -> Load State).

Izgled:
  - S1-S4: bijeli dim na crnoj pozadini; S5: tamnoplava/indigo tinta na bijeloj pozadini;
  - boja ne zavisi od koncentracije (nema "rainbow" mape): gustoca se vidi kroz providnost;
  - providnost 0 za c < 0.02, pa linearna rampa do ~0.7 za gusto jezgro;
  - Shade (osvjetljenje volumena) ukljucen, manja Scalar Opacity Unit Distance da tanki
    slojevi dima ostanu vidljivi;
  - fiksna kamera, ista za sve frameove i scenarije (poredjenje snimaka);
  - S2: prepreka kao siva neprozirna povrs; tanak okvir kutije.
"""
import argparse
import os
import re
import sys

from paraview.simple import (CellDatatoPointData, ColorBy, Contour, GetAnimationScene, GetColorTransferFunction,
                             GetOpacityTransferFunction, Hide, Outline, PVDReader, Render, SaveAnimation,
                             SaveState, Show, CreateView, SetActiveView)

HERE = os.path.dirname(os.path.abspath(__file__))
OPACITY_START = 0.02
OPACITY_MAX = 0.7

# (pozadina, boja rijetkog dima, boja gustog jezgra, boja okvira)
STYLES = {
    "smoke": ([0.0, 0.0, 0.0], [0.80, 0.80, 0.82], [1.0, 1.0, 1.0], [0.35, 0.35, 0.35]),
    "ink": ([1.0, 1.0, 1.0], [0.30, 0.34, 0.72], [0.10, 0.12, 0.42], [0.70, 0.70, 0.70]),
}


def parse_args():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pvd", help="fluid_<S>_N<n>.pvd iz fluid_serial --export on")
    ap.add_argument("--scenario", help="S1..S5 (podrazumijevano iz imena fajla)")
    ap.add_argument("--out", help="folder za PNG (podrazumijevano viz/renders/<scenarij>)")
    ap.add_argument("--resolution", type=int, nargs=2, default=[1280, 1280], metavar=("SIRINA", "VISINA"),
                    help="parni brojevi, zbog video kodeka")
    ap.add_argument("--video", help="ime videa u izlaznom folderu, npr. S5.avi (.avi radi u svakom ParaView-u)")
    ap.add_argument("--frame-rate", type=int, default=25)
    ap.add_argument("--no-frames", action="store_true", help="bez PNG sekvence (samo video i/ili stanje)")
    ap.add_argument("--field", default="c", help="polje za prikaz: c (podrazumijevano) ili theta (S3)")
    return ap.parse_args()


def scenario_from_name(path):
    m = re.search(r"fluid_(S\d+)_N(\d+)", os.path.basename(path))
    return (m.group(1), int(m.group(2))) if m else (None, None)


def set_background(view, rgb):
    # ParaView >= 5.10 inace uzima boju iz palete i ignorise view.Background.
    for prop, value in (("UseColorPaletteForBackground", 0), ("BackgroundColorMode", "Single Color")):
        try:
            setattr(view, prop, value)
        except AttributeError:
            pass
    view.Background = rgb


def main():
    args = parse_args()
    pvd = os.path.abspath(args.pvd)
    if not os.path.isfile(pvd):
        sys.exit("Nema fajla %s" % pvd)
    scenario, n = scenario_from_name(pvd)
    scenario = args.scenario or scenario or "S1"
    n = n or 64
    style = "ink" if scenario == "S5" else "smoke"
    background, thin_color, dense_color, outline_color = STYLES[style]
    out_dir = os.path.abspath(args.out or os.path.join(HERE, "renders", scenario))
    os.makedirs(out_dir, exist_ok=True)

    reader = PVDReader(FileName=pvd)
    available = list(reader.CellData.keys())
    if args.field not in available:
        sys.exit("Polje %s nije izvezeno (ima: %s). Izvezi ga sa --export-fields." % (args.field, ", ".join(available)))
    reader.CellArrays = [a for a in available if a in (args.field, "solid")]

    # Volumni prikaz na tackama je gladji od celijskog (trilinearna interpolacija izmedju centara).
    points = CellDatatoPointData(Input=reader)
    points.ProcessAllArrays = 0
    points.CellDataArraytoprocess = [args.field]
    points.PassCellData = 0

    view = CreateView("RenderView")
    SetActiveView(view)
    view.ViewSize = list(args.resolution)
    view.OrientationAxesVisibility = 0
    set_background(view, background)
    try:
        view.EnableRenderOnInteraction = 0
    except AttributeError:
        pass

    vol = Show(points, view)
    vol.Representation = "Volume"
    ColorBy(vol, ("POINTS", args.field))
    lut = GetColorTransferFunction(args.field)
    lut.RGBPoints = [0.0] + thin_color + [1.0] + dense_color
    lut.ColorSpace = "RGB"
    lut.AutomaticRescaleRangeMode = "Never"
    lut.RescaleTransferFunction(0.0, 1.0)
    pwf = GetOpacityTransferFunction(args.field)
    pwf.Points = [0.0, 0.0, 0.5, 0.0,
                  OPACITY_START, 0.0, 0.5, 0.0,
                  1.0, OPACITY_MAX, 0.5, 0.0]
    pwf.AutomaticRescaleRangeMode = "Never"
    pwf.RescaleTransferFunction(0.0, 1.0)
    vol.Shade = 1
    # Jedinicna duzina providnosti = jedna celija: tanki slojevi dima ostaju vidljivi.
    vol.ScalarOpacityUnitDistance = 1.0 / n
    try:
        vol.VolumeRenderingMode = "GPU Based"
    except AttributeError:
        pass
    vol.SetScalarBarVisibility(view, False)

    box = Outline(Input=reader)
    box_disp = Show(box, view)
    box_disp.DiffuseColor = outline_color
    box_disp.AmbientColor = outline_color
    box_disp.LineWidth = 1.0
    ColorBy(box_disp, None)

    if "solid" in available:
        solid_points = CellDatatoPointData(Input=reader)
        solid_points.ProcessAllArrays = 0
        solid_points.CellDataArraytoprocess = ["solid"]
        obstacle = Contour(Input=solid_points)
        obstacle.ContourBy = ["POINTS", "solid"]
        obstacle.Isosurfaces = [0.5]
        obs = Show(obstacle, view)
        ColorBy(obs, None)
        obs.DiffuseColor = [0.55, 0.55, 0.58]
        obs.AmbientColor = [0.55, 0.55, 0.58]
        obs.Specular = 0.4

    # Fiksna kamera: kutija [0,1]^3 sprijeda (-y), malo odozgo, osa z prema gore.
    camera = view.GetActiveCamera()
    camera.SetFocalPoint(0.5, 0.5, 0.48)
    camera.SetPosition(0.5, -2.1, 0.95)
    camera.SetViewUp(0.0, 0.0, 1.0)
    camera.SetViewAngle(30.0)
    view.CameraParallelProjection = 0

    scene = GetAnimationScene()
    scene.UpdateAnimationUsingDataTimeSteps()
    Render(view)

    state_path = os.path.join(HERE, "%s.pvsm" % scenario)
    SaveState(state_path)
    print("Stanje: %s" % state_path)

    if not args.no_frames:
        SaveAnimation(os.path.join(out_dir, "frame.png"), view, ImageResolution=list(args.resolution))
        print("PNG sekvenca: %s" % out_dir)
    if args.video:
        video = os.path.join(out_dir, args.video)
        try:
            SaveAnimation(video, view, ImageResolution=list(args.resolution), FrameRate=args.frame_rate)
            print("Video: %s" % video)
        except Exception as exc:  # format zavisi od build-a ParaView-a (npr. .mp4 traze FFMPEG)
            print("Video %s nije snimljen (%s); probaj .avi ili .ogv, ili spoji PNG-ove (ffmpeg)." % (video, exc))


if __name__ == "__main__":
    main()
