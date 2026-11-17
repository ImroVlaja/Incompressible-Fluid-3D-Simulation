# -*- coding: utf-8 -*-
"""S9 (soba + hodnik): soba kao teksturisana mreza, dim kao volumen. PNG sekvenca i video.

Radi i sa ParaView-ovim Pythonom i sa obicnim Pythonom koji ima paket vtk:
    pvpython viz/render_room.py implementacija/output/fluid_S9_N96.pvd
    python   viz/render_room.py implementacija/output/fluid_S9_N96.pvd --video S9.mp4
    python   viz/render_room.py <pvd> --frame 120                 # samo jedan frame (provjera kamere)
    python   viz/render_room.py --room-only                       # samo soba, bez dima

Podaci: fluid_serial --scenario S9 --N 96 --export on (uz S9 se izvoze c i theta svakih 5 koraka).
Soba: implementacija/models/soba/visual (pravi je tools/prepare_room.py iz .glb modela).

Izgled kao presjek: crna pozadina, bez okvira kutije i bez plafona; dim bijel, providnost raste sa c.
Video: ffmpeg (ako je u PATH-u) pravi .mp4 iz PNG-ova; bez ffmpeg-a ostaju PNG-ovi.
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET

from vtkmodules.vtkCommonCore import vtkObject
from vtkmodules.vtkCommonDataModel import vtkPiecewiseFunction
from vtkmodules.vtkFiltersCore import vtkCellDataToPointData
from vtkmodules.vtkIOImage import vtkJPEGReader, vtkPNGReader, vtkPNGWriter
from vtkmodules.vtkIOXML import vtkXMLImageDataReader, vtkXMLPolyDataReader
from vtkmodules.vtkRenderingCore import (vtkActor, vtkColorTransferFunction, vtkLight, vtkPolyDataMapper,
                                         vtkRenderer, vtkRenderWindow, vtkTexture, vtkVolume,
                                         vtkVolumeProperty, vtkWindowToImageFilter)
from vtkmodules.vtkRenderingVolume import vtkGPUVolumeRayCastMapper
import vtkmodules.vtkRenderingOpenGL2  # noqa: F401  (registruje OpenGL implementacije)
import vtkmodules.vtkRenderingVolumeOpenGL2  # noqa: F401

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
ROOM_DIR = os.path.join(ROOT, "implementacija", "models", "soba", "visual")


def parse_args():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pvd", nargs="?", help="fluid_S9_N<n>.pvd iz fluid_serial --export on")
    ap.add_argument("--room", default=ROOM_DIR, help="folder sa scene.json (tools/prepare_room.py)")
    ap.add_argument("--out", help="folder za PNG (podrazumijevano viz/renders/S9)")
    ap.add_argument("--resolution", type=int, nargs=2, default=[1600, 900], metavar=("SIRINA", "VISINA"))
    ap.add_argument("--video", help="ime videa u izlaznom folderu, npr. S9.mp4 (treba ffmpeg)")
    ap.add_argument("--frame-rate", type=int, default=30)
    ap.add_argument("--frame", type=int, help="samo frame sa ovim indeksom")
    ap.add_argument("--every", type=int, default=1, help="svaki k-ti frame iz .pvd")
    ap.add_argument("--room-only", action="store_true", help="samo soba (provjera izgleda i kamere)")
    ap.add_argument("--density", type=float, default=1.0, help="mnozi gustinu dima (providnost)")
    ap.add_argument("--field", default="c", help="polje za volumen (c ili theta)")
    ap.add_argument("--no-box", action="store_true", help="bez okvira (pravougaonik oko sobe do visine plafona)")
    ap.add_argument("--no-textures", action="store_true", help="boje po vrhu umjesto tekstura (kao u ParaView-u)")
    ap.add_argument("--camera", help="px,py,pz,fx,fy,fz: polozaj kamere i tacka u koju gleda [m]")
    ap.add_argument("--view-angle", type=float, help="ugao kamere u stepenima (podrazumijevano iz scene.json)")
    return ap.parse_args()


def read_pvd(path):
    root = ET.parse(path).getroot()
    base = os.path.dirname(os.path.abspath(path))
    frames = [(float(d.get("timestep")), os.path.join(base, d.get("file"))) for d in root.iter("DataSet")]
    return sorted(frames)


def load_room(renderer, room_dir, use_textures=True):
    with open(os.path.join(room_dir, "scene.json"), encoding="utf-8") as f:
        meta = json.load(f)
    textures = {}
    for part in meta["parts"]:
        r = vtkXMLPolyDataReader()
        r.SetFileName(os.path.join(room_dir, part["file"]))
        r.Update()
        mapper = vtkPolyDataMapper()
        mapper.SetInputConnection(r.GetOutputPort())
        mapper.ScalarVisibilityOff()
        actor = vtkActor()
        actor.SetMapper(mapper)
        prop = actor.GetProperty()
        prop.SetColor(*part["color"])
        prop.SetAmbient(0.06)
        prop.SetDiffuse(0.75)
        prop.SetSpecular(part.get("specular", 0.1))
        prop.SetSpecularPower(20)
        prop.SetOpacity(part.get("opacity", 1.0))
        tex_name = part.get("texture")
        if tex_name and not use_textures:
            # boje po vrhu (tekstura uzorkovana u tools/prepare_room.py), kao u paraview_room.py
            mapper.ScalarVisibilityOn()
            mapper.SetScalarModeToUsePointFieldData()
            mapper.SelectColorArray("rgb")
            mapper.SetColorModeToDirectScalars()
            prop.SetColor(1.0, 1.0, 1.0)
            tex_name = None
        if tex_name:
            if tex_name not in textures:
                img = vtkJPEGReader() if tex_name.lower().endswith((".jpg", ".jpeg")) else vtkPNGReader()
                img.SetFileName(os.path.join(room_dir, tex_name))
                tex = vtkTexture()
                tex.SetInputConnection(img.GetOutputPort())
                tex.InterpolateOn()
                tex.RepeatOn()
                tex.MipmapOn()
                textures[tex_name] = tex
            actor.SetTexture(textures[tex_name])
        renderer.AddActor(actor)
    return meta


def add_box(renderer, cz):
    """Okvir dijela kutije sa zrakom: 1 x 1 x cz (iznad plafona je sve cvrsto)."""
    from vtkmodules.vtkFiltersSources import vtkOutlineSource
    src = vtkOutlineSource()
    src.SetBounds(0.0, 1.0, 0.0, 1.0, 0.0, cz)
    mapper = vtkPolyDataMapper()
    mapper.SetInputConnection(src.GetOutputPort())
    actor = vtkActor()
    actor.SetMapper(mapper)
    actor.GetProperty().SetColor(0.85, 0.85, 0.9)
    actor.GetProperty().SetLineWidth(1.5)
    actor.GetProperty().LightingOff()
    renderer.AddActor(actor)


def smoke_volume(field, density):
    # bijel dim; providnost raste sa c (malo dima je skoro providno)
    color = vtkColorTransferFunction()
    color.AddRGBPoint(0.0, 0.86, 0.87, 0.89)
    color.AddRGBPoint(0.3, 0.96, 0.96, 0.97)
    color.AddRGBPoint(1.0, 1.0, 1.0, 1.0)
    opacity = vtkPiecewiseFunction()
    d = density
    for c, a in ((0.0, 0.0), (0.012, 0.0), (0.05, 0.10), (0.15, 0.30), (0.35, 0.60), (0.7, 0.85), (1.0, 0.95)):
        opacity.AddPoint(c, min(1.0, a * d))
    vp = vtkVolumeProperty()
    vp.SetColor(color)
    vp.SetScalarOpacity(opacity)
    vp.SetInterpolationTypeToLinear()
    # sjencenje daje dimu dubinu (vrtlozi se vide); jak ambijentalni dio drzi ga bijelim
    vp.ShadeOn()
    vp.SetAmbient(0.35)   # x3 svjetla
    vp.SetDiffuse(0.7)
    vp.SetSpecular(0.0)
    return vp


class Smoke:
    def __init__(self, renderer, field, density):
        self.reader = vtkXMLImageDataReader()
        self.field = field
        self.c2p = vtkCellDataToPointData()
        self.c2p.SetInputConnection(self.reader.GetOutputPort())
        self.c2p.PassCellDataOff()
        self.mapper = vtkGPUVolumeRayCastMapper()
        self.mapper.SetInputConnection(self.c2p.GetOutputPort())
        self.mapper.SetBlendModeToComposite()
        self.mapper.AutoAdjustSampleDistancesOff()
        self.volume = vtkVolume()
        self.volume.SetMapper(self.mapper)
        self.volume.SetProperty(smoke_volume(field, density))
        self.renderer = renderer
        self.added = False

    def load(self, path):
        self.reader.SetFileName(path)
        self.reader.UpdateInformation()
        sel = self.reader.GetCellDataArraySelection()
        sel.DisableAllArrays()
        sel.EnableArray(self.field)
        self.c2p.Update()
        img = self.c2p.GetOutput()
        img.GetPointData().SetActiveScalars(self.field)
        spacing = img.GetSpacing()[0]
        self.mapper.SetSampleDistance(0.35 * spacing)
        self.volume.GetProperty().SetScalarOpacityUnitDistance(1.5 * spacing)
        if not self.added:
            self.renderer.AddVolume(self.volume)
            self.added = True


def main():
    args = parse_args()
    vtkObject.GlobalWarningDisplayOff()
    if not args.pvd and not args.room_only:
        sys.exit("Zadaj .pvd ili --room-only")

    ren = vtkRenderer()
    ren.SetBackground(0.0, 0.0, 0.0)
    ren.UseDepthPeelingOn()
    meta = load_room(ren, args.room, not args.no_textures)
    if not args.no_box:
        add_box(ren, meta.get("ceiling_z", 0.376))

    # dvije lampe: glavna odozgo-sprijeda i slabija sa strane, da zidovi ne budu ravno osvijetljeni
    ren.AutomaticLightCreationOff()
    for pos, intensity in (((0.9, -1.2, 2.2), 0.85), ((-1.5, -0.6, 0.8), 0.35), ((1.8, 1.5, 1.0), 0.2)):
        light = vtkLight()
        light.SetLightTypeToSceneLight()
        light.SetPosition(*pos)
        light.SetFocalPoint(0.5, 0.5, 0.1)
        light.SetIntensity(intensity)
        light.SetAmbientColor(1.0, 1.0, 1.0)   # bez ovoga ambijentalni dio volumena je 0 i dim je siv
        ren.AddLight(light)

    rw = vtkRenderWindow()
    rw.SetOffScreenRendering(1)
    rw.SetSize(*args.resolution)
    rw.SetMultiSamples(8)
    rw.AddRenderer(ren)
    rw.SetAlphaBitPlanes(1)

    cam = ren.GetActiveCamera()
    pos, focal = meta["camera"]["position"], meta["camera"]["focal_point"]
    if args.camera:
        vals = [float(x) for x in args.camera.split(",")]
        pos, focal = vals[:3], vals[3:6]
    cam.SetPosition(*pos)
    cam.SetFocalPoint(*focal)
    cam.SetViewUp(0.0, 0.0, 1.0)
    cam.SetViewAngle(args.view_angle or meta["camera"].get("view_angle", 30.0))
    ren.ResetCameraClippingRange()

    out = args.out or os.path.join(HERE, "renders", "S9")
    os.makedirs(out, exist_ok=True)

    def save(path):
        rw.Render()
        w = vtkWindowToImageFilter()
        w.SetInput(rw)
        w.ReadFrontBufferOff()
        w.Update()
        p = vtkPNGWriter()
        p.SetFileName(path)
        p.SetInputConnection(w.GetOutputPort())
        p.Write()

    if args.room_only:
        path = os.path.join(out, "soba.png")
        save(path)
        print(path)
        return 0

    frames = read_pvd(args.pvd)
    if not frames:
        sys.exit("Nema frameova u %s" % args.pvd)
    smoke = Smoke(ren, args.field, args.density)
    picks = list(range(0, len(frames), max(1, args.every)))
    if args.frame is not None:
        picks = [min(max(args.frame, 0), len(frames) - 1)]
    for n, i in enumerate(picks):
        t, path = frames[i]
        smoke.load(path)
        ren.ResetCameraClippingRange()
        png = os.path.join(out, "frame.%04d.png" % (i if args.frame is not None else n))
        save(png)
        print("[%d/%d] t = %.3f s -> %s" % (n + 1, len(picks), t, png), flush=True)

    if args.video and args.frame is None:
        ffmpeg = shutil.which("ffmpeg")
        if not ffmpeg:
            print("ffmpeg nije u PATH-u; PNG-ovi su u %s" % out)
            return 0
        video = os.path.join(out, args.video)
        subprocess.run([ffmpeg, "-y", "-loglevel", "error", "-framerate", str(args.frame_rate),
                        "-i", os.path.join(out, "frame.%04d.png"), "-c:v", "libx264", "-preset", "veryfast",
                        "-crf", "20", "-pix_fmt", "yuv420p", video], check=True)
        print("Video: %s" % video)
    return 0


if __name__ == "__main__":
    sys.exit(main())
