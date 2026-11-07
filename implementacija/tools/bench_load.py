# -*- coding: utf-8 -*-
"""Mjeri ucitavanje i reprodukciju animacije za izlaz fluid_serial (.pvd / folder .vti / .vtkhdf).

Koristi iste VTK citace koje koristi ParaView (vtkXMLImageDataReader, vtkHDFReader) i isti
pipeline kao paraview_plume.py (CellDataToPointData -> 4 izopovrsine (+ prepreka) -> render).

Pokretanje (bilo koje od):
    python   tools/bench_load.py IZVOR [IZVOR ...] [--render] [--repeat 3]
    pvpython tools/bench_load.py IZVOR ...        (ParaView-ov Python; mjeri sa njegovom verzijom VTK-a)
    IZVOR = output/fluid_S2_N64.pvd | folder sa .vti | fajl.vtkhdf

Mjeri se, po frameu (medijana preko --repeat prolaza):
    load_all   citanje svih polja (sto radi stari paraview_plume.py)
    load_c     citanje samo polja c (novi paraview_plume.py)
    play_old   stari pipeline: sva polja, prepreka se racuna u svakom frameu (+ render ako --render)
    play_new   novi pipeline: samo c, prepreka jednom (staticna)          (+ render ako --render)
Napomena: fajlovi su obicno u OS cache-u (topli disk); hladno citanje sa diska moze biti sporije.
"""
import argparse
import glob
import os
import statistics
import sys
import time
import xml.etree.ElementTree as ET

from vtkmodules.vtkCommonExecutionModel import vtkStreamingDemandDrivenPipeline
from vtkmodules.vtkIOXML import vtkXMLImageDataReader
from vtkmodules.vtkFiltersCore import vtkCellDataToPointData, vtkContourFilter

try:
    from vtkmodules.vtkIOHDF import vtkHDFReader
except ImportError:  # stariji VTK
    vtkHDFReader = None

ISO = [0.05, 0.15, 0.35, 0.60]


# ----------------------------------------------------------------------------- izvori
class VtiSeries:
    """Kao ParaView-ov PVD/file-series citac: jedan XML citac, mijenja se ime fajla po frameu."""

    def __init__(self, src):
        if src.lower().endswith(".pvd"):
            base = os.path.dirname(os.path.abspath(src))
            ds = [(float(d.get("timestep")), d.get("file")) for d in ET.parse(src).getroot().iter("DataSet")]
            self.files = [os.path.join(base, f) for _, f in sorted(ds)]
        else:
            self.files = sorted(glob.glob(os.path.join(src, "*.vti")))
        self.reader = vtkXMLImageDataReader()
        self.nbytes = sum(os.path.getsize(f) for f in self.files)

    def __len__(self):
        return len(self.files)

    def select(self, arrays):
        self.reader.SetFileName(self.files[0])
        self.reader.UpdateInformation()
        sel = self.reader.GetCellDataArraySelection()
        if arrays is None:
            sel.EnableAllArrays()
        else:
            sel.DisableAllArrays()
            for a in arrays:
                sel.EnableArray(a)

    def goto(self, i):
        self.reader.SetFileName(self.files[i])
        self.reader.Update()
        return self.reader.GetOutput()


class HdfSeries:
    def __init__(self, src):
        if vtkHDFReader is None:
            raise RuntimeError("ovaj VTK nema vtkHDFReader")
        self.reader = vtkHDFReader()
        self.reader.SetFileName(src)
        self.reader.UpdateInformation()
        self.times = self.reader.GetOutputInformation(0).Get(vtkStreamingDemandDrivenPipeline.TIME_STEPS()) or [0.0]
        self.nbytes = os.path.getsize(src)

    def __len__(self):
        return len(self.times)

    def select(self, arrays):
        sel = self.reader.GetCellDataArraySelection()
        if arrays is None:
            sel.EnableAllArrays()
        else:
            sel.DisableAllArrays()
            for a in arrays:
                sel.EnableArray(a)

    def goto(self, i):
        self.reader.UpdateTimeStep(self.times[i])
        return self.reader.GetOutput()


def open_source(src):
    return HdfSeries(src) if src.lower().endswith(".vtkhdf") or src.lower().endswith(".hdf") else VtiSeries(src)


# ----------------------------------------------------------------------------- pipeline
def contour(inp, array, value):
    f = vtkContourFilter()
    f.SetInputData(inp)
    f.SetInputArrayToProcess(0, 0, 0, 0, array)  # 0 = point data
    f.SetValue(0, value)
    f.ComputeNormalsOn()
    f.ComputeScalarsOff()
    return f


class Renderer:
    def __init__(self, size=800):
        from vtkmodules.vtkRenderingCore import vtkActor, vtkPolyDataMapper, vtkRenderWindow, vtkRenderer
        import vtkmodules.vtkRenderingOpenGL2  # noqa: F401  (registruje OpenGL implementaciju)
        self._actor, self._mapper = vtkActor, vtkPolyDataMapper
        self.ren = vtkRenderer()
        self.ren.SetUseDepthPeeling(1)
        self.ren.SetMaximumNumberOfPeels(50)
        self.win = vtkRenderWindow()
        self.win.SetOffScreenRendering(1)
        self.win.SetAlphaBitPlanes(1)
        self.win.SetMultiSamples(0)
        self.win.SetSize(size, size)
        self.win.AddRenderer(self.ren)
        self.mappers = []

    def add(self, port, opacity):
        m = self._mapper()
        m.SetInputConnection(port)
        m.ScalarVisibilityOff()
        a = self._actor()
        a.SetMapper(m)
        a.GetProperty().SetOpacity(opacity)
        self.ren.AddActor(a)
        self.mappers.append(m)
        return m

    def render(self):
        self.win.Render()


def play(series, arrays, static_obstacle, renderer_factory, do_render):
    """Jedan prolaz kroz sve frameove; vraca listu vremena po frameu [s]."""
    series.select(arrays)
    pts = vtkCellDataToPointData()
    pts.SetPassCellData(arrays is None)  # stari: prosljedjuje i celijske nizove
    if arrays is not None and hasattr(pts, "SetProcessAllArrays"):
        pts.SetProcessAllArrays(False)
        for a in arrays:
            pts.AddCellDataArray(a)
    isos = []
    first = series.goto(0)
    has_solid = first.GetCellData().GetArray("solid") is not None or static_obstacle is not None
    ren = renderer_factory() if do_render else None

    obstacle_static = None
    if static_obstacle is not None:  # novi: izracunaj jednom iz prvog frame-a
        p0 = vtkCellDataToPointData()
        p0.SetInputData(static_obstacle)
        p0.Update()
        obstacle_static = contour(p0.GetOutput(), "solid", 0.5)
        obstacle_static.Update()
        if ren:
            ren.add(obstacle_static.GetOutputPort(), 1.0)

    times = []
    for i in range(len(series)):
        t0 = time.perf_counter()
        img = series.goto(i)
        pts.SetInputData(img)
        pts.Update()
        out = pts.GetOutput()
        if not isos:
            isos = [contour(out, "c", v) for v in ISO]
            if ren:
                for f, op in zip(isos, (0.18, 0.28, 0.45, 0.70)):
                    ren.add(f.GetOutputPort(), op)
            obs = contour(out, "solid", 0.5) if (static_obstacle is None and has_solid and arrays is None) else None
            if ren and obs is not None:
                ren.add(obs.GetOutputPort(), 1.0)
        else:
            for f in isos:
                f.SetInputData(out)
            if obs is not None:
                obs.SetInputData(out)
        for f in isos:
            f.Update()
        if obs is not None:
            obs.Update()
        if ren:
            ren.render()
        times.append(time.perf_counter() - t0)
    return times


def first_frame_solid(series):
    series.select(["solid"])
    img = series.goto(0)
    if img.GetCellData().GetArray("solid") is None:
        return None
    from vtkmodules.vtkCommonDataModel import vtkImageData
    copy = vtkImageData()
    copy.DeepCopy(img)
    return copy


def med(fn, repeat):
    runs = [fn() for _ in range(repeat)]
    per_frame = [statistics.mean(r) for r in runs]
    return statistics.median(per_frame)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("sources", nargs="+")
    ap.add_argument("--render", action="store_true", help="ukljuci offscreen render (depth peeling, 800x800)")
    ap.add_argument("--repeat", type=int, default=3)
    a = ap.parse_args()

    try:
        from vtkmodules.vtkCommonCore import vtkVersion
        print("VTK %s | Python %s" % (vtkVersion.GetVTKVersion(), sys.version.split()[0]))
    except Exception:
        pass

    rows = []
    for src in a.sources:
        s = open_source(src)
        if len(s) == 0:
            print("Preskacem (nema frameova): %s" % src)
            continue

        def load(arrays):
            def run():
                s.select(arrays)
                ts = []
                for i in range(len(s)):
                    t0 = time.perf_counter()
                    s.goto(i)
                    ts.append(time.perf_counter() - t0)
                return ts
            return run

        load_all = med(load(None), a.repeat)
        load_c = med(load(["c"]), a.repeat)
        solid0 = first_frame_solid(s)
        play_old = med(lambda: play(s, None, None, Renderer, a.render), a.repeat)
        play_new = med(lambda: play(s, ["c"], solid0, Renderer, a.render), a.repeat)
        rows.append((src, len(s), s.nbytes, load_all, load_c, play_old, play_new))

    print("\n%-44s %4s %9s %10s %9s %10s %10s" % ("izvor", "fr", "MB", "load_all", "load_c", "play_old", "play_new"))
    for src, n, b, la, lc, po, pn in rows:
        name = src if len(src) <= 44 else "..." + src[-41:]
        print("%-44s %4d %9.2f %8.1fms %7.1fms %8.1fms %8.1fms" % (name, n, b / 2**20, la * 1e3, lc * 1e3, po * 1e3, pn * 1e3))
    print("(ms po frameu, medijana %d prolaza; play_* %s render)" % (a.repeat, "ukljucuje" if a.render else "BEZ"))


if __name__ == "__main__":
    main()
