# -*- coding: utf-8 -*-
"""S10 (zmaj) i S11 (cajnik): obojen model i dim/para kao volumen. PNG sekvenca i video.

Radi i sa ParaView-ovim Pythonom i sa obicnim Pythonom koji ima paket vtk (pip install vtk):
    python viz/render_zmaj_cajnik.py implementacija/output/zmaj/fluid_S10_N64.pvd --video zmaj.mp4
    python viz/render_zmaj_cajnik.py implementacija/output/cajnik/fluid_S11_N64.pvd --video cajnik.mp4
    python viz/render_zmaj_cajnik.py <pvd> --frame 120                 # samo jedan frame (provjera kamere)

Podaci: fluid_serial S10 64 --export on --export-dir output/zmaj (isto za S11). Pored .pvd mora biti
obstacle.stl (fluid_serial ga pise); iz njega se uzima polozaj modela. Boje su iz
implementacija/models/<zmaj|cajnik>_boja.vtp (tools/prepare_zmaj_cajnik.py). Isti izgled daje
implementacija/src/paraview_zmaj_cajnik.py u ParaView-u.
Video: ffmpeg (ako je u PATH-u) pravi .mp4 iz PNG-ova; bez ffmpeg-a ostaju PNG-ovi.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET

import numpy as np
from vtkmodules.util.numpy_support import numpy_to_vtk, vtk_to_numpy
from vtkmodules.vtkCommonCore import vtkObject
from vtkmodules.vtkCommonDataModel import vtkImageData, vtkPiecewiseFunction
from vtkmodules.vtkCommonTransforms import vtkTransform
from vtkmodules.vtkFiltersCore import vtkCellDataToPointData, vtkPolyDataNormals
from vtkmodules.vtkFiltersGeneral import vtkTransformFilter
from vtkmodules.vtkFiltersSources import vtkOutlineSource
from vtkmodules.vtkIOGeometry import vtkSTLReader
from vtkmodules.vtkIOImage import vtkPNGWriter
from vtkmodules.vtkIOXML import vtkXMLImageDataReader, vtkXMLPolyDataReader
from vtkmodules.vtkRenderingCore import (vtkActor, vtkColorTransferFunction, vtkLight, vtkPolyDataMapper,
                                         vtkRenderer, vtkRenderWindow, vtkVolume, vtkVolumeProperty,
                                         vtkWindowToImageFilter)
from vtkmodules.vtkRenderingVolume import vtkGPUVolumeRayCastMapper
import vtkmodules.vtkRenderingOpenGL2  # noqa: F401  (registruje OpenGL implementacije)
import vtkmodules.vtkRenderingVolumeOpenGL2  # noqa: F401

HERE = os.path.dirname(os.path.abspath(__file__))
MODELS = os.path.join(os.path.dirname(HERE), "implementacija", "models")

# isto kao COLORS/OPACITY u src/paraview_zmaj_cajnik.py (prozirna para sa sjencenjem, bez slojeva)
ROOM_COLORS = ((0.0, 0.78, 0.80, 0.85), (0.3, 0.93, 0.94, 0.96), (1.0, 1.0, 1.0, 1.0))
SMOKE_OPACITY = ((0.0, 0.0), (0.03, 0.0), (0.10, 0.03), (0.30, 0.12), (0.60, 0.30), (1.0, 0.60))
STYLE = {
    "zmaj": dict(opacity=SMOKE_OPACITY, position=(2.05, -1.55, 0.95), focal=(0.55, 0.48, 0.40), angle=28.0),
    "cajnik": dict(opacity=SMOKE_OPACITY, position=(1.15, -1.60, 0.78), focal=(0.42, 0.50, 0.42), angle=30.0),
}
# vatra kod zmaja: isto kao FIRE_* u src/paraview_zmaj_cajnik.py
FIRE_START, FIRE_FULL, FIRE_RATIO = 0.55, 0.92, 24.0 / 28.0
FIRE_COLORS = ((0.0, 0.62, 0.10, 0.03), (0.2, 0.90, 0.28, 0.05), (0.5, 1.0, 0.55, 0.12), (1.0, 1.0, 0.86, 0.48))
FIRE_OPACITY = ((0.0, 0.0), (0.03, 0.0), (0.10, 0.04), (0.30, 0.15), (0.60, 0.35), (1.0, 0.65))
FIRE_SMOKE_COLORS = ((0.0, 0.58, 0.59, 0.63), (0.3, 0.80, 0.81, 0.84), (1.0, 0.95, 0.95, 0.96))


def parse_args():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pvd", help="fluid_S10_N<n>.pvd ili fluid_S11_N<n>.pvd iz fluid_serial --export on")
    ap.add_argument("--scene", choices=("zmaj", "cajnik"), help="podrazumijevano iz imena fajla (S10/S11)")
    ap.add_argument("--out", help="folder za PNG (podrazumijevano viz/renders/<scena>)")
    ap.add_argument("--resolution", type=int, nargs=2, default=[1280, 1280], metavar=("SIRINA", "VISINA"))
    ap.add_argument("--video", help="ime videa u izlaznom folderu, npr. zmaj.mp4 (treba ffmpeg)")
    ap.add_argument("--frame-rate", type=int, default=30)
    ap.add_argument("--frame", type=int, help="samo frame sa ovim indeksom")
    ap.add_argument("--every", type=int, default=1, help="svaki k-ti frame iz .pvd")
    ap.add_argument("--density", type=float, default=1.0, help="mnozi gustinu dima (1.0 = kao u ParaView skripti)")
    ap.add_argument("--no-shade", action="store_true", help="bez sjencenja volumena (SHADE = False u ParaView skripti)")
    ap.add_argument("--no-fire", action="store_true", help="zmaj: obican sivi dim bez vatre (FIRE = False)")
    ap.add_argument("--gray", action="store_true", help="siva mreza iz obstacle.stl umjesto obojenog modela")
    ap.add_argument("--box", action="store_true", help="tanak okvir kutije simulacije")
    ap.add_argument("--camera", help="px,py,pz,fx,fy,fz: polozaj kamere i tacka u koju gleda [m]")
    ap.add_argument("--view-angle", type=float)
    return ap.parse_args()


def read_pvd(path):
    root = ET.parse(path).getroot()
    base = os.path.dirname(os.path.abspath(path))
    return sorted((float(d.get("timestep")), os.path.join(base, d.get("file"))) for d in root.iter("DataSet"))


def max_extent_and_centre(bounds):
    ext = max(bounds[1] - bounds[0], bounds[3] - bounds[2], bounds[5] - bounds[4])
    return ext, [0.5 * (bounds[2 * i] + bounds[2 * i + 1]) for i in range(3)]


def add_model(renderer, scene, stl_path, gray):
    stl = vtkSTLReader()
    stl.SetFileName(stl_path)
    stl.Update()
    vtp_path = os.path.join(MODELS, scene + "_boja.vtp")
    mapper = vtkPolyDataMapper()
    actor = vtkActor()
    prop = actor.GetProperty()
    if gray or not os.path.exists(vtp_path):
        normals = vtkPolyDataNormals()
        normals.SetInputConnection(stl.GetOutputPort())
        normals.SetFeatureAngle(60.0)
        mapper.SetInputConnection(normals.GetOutputPort())
        mapper.ScalarVisibilityOff()
        prop.SetColor(0.78, 0.78, 0.82)
    else:
        vtp = vtkXMLPolyDataReader()
        vtp.SetFileName(vtp_path)
        vtp.Update()
        e0, c0 = max_extent_and_centre(vtp.GetOutput().GetBounds())
        e1, c1 = max_extent_and_centre(stl.GetOutput().GetBounds())
        s = e1 / e0
        tr = vtkTransform()
        tr.Translate(*[c1[i] - s * c0[i] for i in range(3)])
        tr.Scale(s, s, s)
        moved = vtkTransformFilter()
        moved.SetInputConnection(vtp.GetOutputPort())
        moved.SetTransform(tr)
        mapper.SetInputConnection(moved.GetOutputPort())
        mapper.ScalarVisibilityOn()
        mapper.SetScalarModeToUsePointFieldData()
        mapper.SelectColorArray("rgb")
        mapper.SetColorModeToDirectScalars()
        mapper.InterpolateScalarsBeforeMappingOff()
        prop.SetColor(1.0, 1.0, 1.0)
    actor.SetMapper(mapper)
    prop.SetAmbient(0.10)
    prop.SetDiffuse(0.85)
    prop.SetSpecular(0.35)
    prop.SetSpecularPower(30)
    prop.SetInterpolationToGouraud()
    renderer.AddActor(actor)


def add_box(renderer):
    src = vtkOutlineSource()
    src.SetBounds(0.0, 1.0, 0.0, 1.0, 0.0, 1.0)
    mapper = vtkPolyDataMapper()
    mapper.SetInputConnection(src.GetOutputPort())
    actor = vtkActor()
    actor.SetMapper(mapper)
    actor.GetProperty().SetColor(0.55, 0.60, 0.75)
    actor.GetProperty().SetOpacity(0.6)
    actor.GetProperty().LightingOff()
    renderer.AddActor(actor)


class Smoke:
    """Dim kao volumen. Kod zmaja (fire=True) dva volumena: vatra = c * f i dim = c * (1 - f), gdje je f udio
    svjezeg dima po starosti theta / c (kao u ParaView skripti)."""

    def __init__(self, renderer, style, density, shade=False, fire=False):
        self.fire = fire
        if fire:
            layers = (("dim", FIRE_SMOKE_COLORS, style["opacity"], shade), ("vatra", FIRE_COLORS, FIRE_OPACITY, False))
        else:
            layers = (("c", ROOM_COLORS, style["opacity"], shade),)
        self.layers = []
        for name, colors, opac, sh in layers:
            color = vtkColorTransferFunction()
            for c, r, g, b in colors:
                color.AddRGBPoint(c, r, g, b)
            opacity = vtkPiecewiseFunction()
            for c, a in opac:
                opacity.AddPoint(c, min(1.0, a * density))
            vp = vtkVolumeProperty()
            vp.SetColor(color)
            vp.SetScalarOpacity(opacity)
            vp.SetInterpolationTypeToLinear()
            vp.SetShade(1 if sh else 0)
            vp.SetAmbient(0.45)
            vp.SetDiffuse(0.7)
            vp.SetSpecular(0.0)
            mapper = vtkGPUVolumeRayCastMapper()
            mapper.SetBlendModeToComposite()
            mapper.AutoAdjustSampleDistancesOff()
            volume = vtkVolume()
            volume.SetMapper(mapper)
            volume.SetProperty(vp)
            self.layers.append((name, mapper, volume))
        self.reader = vtkXMLImageDataReader()
        self.c2p = vtkCellDataToPointData()
        self.c2p.SetInputConnection(self.reader.GetOutputPort())
        self.c2p.PassCellDataOff()
        self.renderer = renderer
        self.added = False

    def load(self, path):
        self.reader.SetFileName(path)
        self.reader.UpdateInformation()
        sel = self.reader.GetCellDataArraySelection()
        sel.DisableAllArrays()
        sel.EnableArray("c")
        if self.fire:
            sel.EnableArray("theta")
        self.c2p.Update()
        img = vtkImageData()
        img.DeepCopy(self.c2p.GetOutput())
        pd = img.GetPointData()
        if self.fire:
            c = vtk_to_numpy(pd.GetArray("c")).astype(np.float32)
            th_arr = pd.GetArray("theta")
            if th_arr is None:
                f = np.zeros_like(c)
            else:
                age = vtk_to_numpy(th_arr) / (c + 0.02) / FIRE_RATIO
                f = np.clip((age - FIRE_START) / (FIRE_FULL - FIRE_START), 0.0, 1.0)
                f = f * f * (3.0 - 2.0 * f)
            for name, arr in (("vatra", c * f), ("dim", c * (1.0 - f))):
                a = numpy_to_vtk(arr.astype(np.float32), deep=True)
                a.SetName(name)
                pd.AddArray(a)
        spacing = img.GetSpacing()[0]
        for name, mapper, volume in self.layers:
            one = vtkImageData()
            one.ShallowCopy(img)
            one.GetPointData().SetActiveScalars(name)
            mapper.SetInputData(one)
            mapper.SetSampleDistance(0.35 * spacing)
            volume.GetProperty().SetScalarOpacityUnitDistance(2.0 * spacing)
            if not self.added:
                self.renderer.AddVolume(volume)
        self.added = True


def main():
    args = parse_args()
    vtkObject.GlobalWarningDisplayOff()
    scene = args.scene
    if scene is None:
        m = re.search(r"fluid_(S\d+)_N", os.path.basename(args.pvd))
        scene = {"S10": "zmaj", "S11": "cajnik"}.get(m.group(1) if m else "", "zmaj")
    style = STYLE[scene]
    stl_path = os.path.join(os.path.dirname(os.path.abspath(args.pvd)), "obstacle.stl")
    if not os.path.exists(stl_path):
        sys.exit("Nema %s (fluid_serial ga pise uz --export on)" % stl_path)

    ren = vtkRenderer()
    ren.SetBackground(0.05, 0.06, 0.10)
    ren.UseDepthPeelingOn()
    add_model(ren, scene, stl_path, args.gray)
    if args.box:
        add_box(ren)
    ren.AutomaticLightCreationOff()
    for pos, intensity in (((1.6, -1.4, 2.2), 0.85), ((-1.2, -1.0, 0.9), 0.35), ((1.5, 1.8, 1.2), 0.25)):
        light = vtkLight()
        light.SetLightTypeToSceneLight()
        light.SetPosition(*pos)
        light.SetFocalPoint(0.5, 0.5, 0.3)
        light.SetIntensity(intensity)
        light.SetAmbientColor(1.0, 1.0, 1.0)
        ren.AddLight(light)

    rw = vtkRenderWindow()
    rw.SetOffScreenRendering(1)
    rw.SetSize(*args.resolution)
    rw.SetMultiSamples(8)
    rw.AddRenderer(ren)
    rw.SetAlphaBitPlanes(1)

    cam = ren.GetActiveCamera()
    pos, focal = style["position"], style["focal"]
    if args.camera:
        vals = [float(x) for x in args.camera.split(",")]
        pos, focal = vals[:3], vals[3:6]
    cam.SetPosition(*pos)
    cam.SetFocalPoint(*focal)
    cam.SetViewUp(0.0, 0.0, 1.0)
    cam.SetViewAngle(args.view_angle or style["angle"])
    ren.ResetCameraClippingRange()

    out = args.out or os.path.join(HERE, "renders", scene)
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

    frames = read_pvd(args.pvd)
    if not frames:
        sys.exit("Nema frameova u %s" % args.pvd)
    smoke = Smoke(ren, style, args.density, not args.no_shade, fire=(scene == "zmaj" and not args.no_fire))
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
