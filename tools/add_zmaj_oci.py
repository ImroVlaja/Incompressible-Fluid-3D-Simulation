# -*- coding: utf-8 -*-
"""Dodaje oci zmaju u implementacija/models/zmaj_boja.vtp (samo za prikaz; rjesavac koristi zmaj.stl).

Na mrezi od ~40 000 trouglova svako oko (izbocina ispod velikog roga) ima svega ~15 vrhova, pa bi bojenje
vrhova dalo mrlju. Zato se na mjesto svake izbocine doda mala glatka kugla (~4 500 trouglova) sa bojom po vrhu:
zuto-narandzasta sarenica (svjetlija u sredini), uska uspravna zjenica i taman rub. Kugla je malo veca od
izbocine, pa viri iz glave tacno koliko i originalno oko.

Pokretanje (iz korijena repozitorija; pip install vtk numpy):
    python tools/add_zmaj_oci.py                 # dopise oci u implementacija/models/zmaj_boja.vtp
    python tools/add_zmaj_oci.py --check         # samo ispise centre i poluprecnike

Skripta je idempotentna: ako vtp vec ima oci (niz "oko" u CellData), stare oci se prvo uklone.
Poslije tools/prepare_zmaj_cajnik.py (koji ponovo pise zmaj_boja.vtp bez ociju) treba je ponovo pokrenuti.
Ogradjujuci kvadar modela se ne mijenja (oci su unutar njega), pa paraview_zmaj_cajnik.py i
viz/render_zmaj_cajnik.py postavljaju model isto kao ranije.
"""
import argparse
import os

import numpy as np
from vtkmodules.util.numpy_support import numpy_to_vtk, vtk_to_numpy
from vtkmodules.vtkCommonCore import vtkPoints
from vtkmodules.vtkCommonDataModel import vtkCellArray, vtkPolyData
from vtkmodules.vtkFiltersCore import vtkAppendPolyData, vtkThreshold
from vtkmodules.vtkFiltersGeometry import vtkGeometryFilter
from vtkmodules.vtkIOXML import vtkXMLPolyDataReader, vtkXMLPolyDataWriter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VTP = os.path.join(ROOT, "implementacija", "models", "zmaj_boja.vtp")

# Tacke na vrhu izbocina (koordinate fajla zmaj_boja.vtp / zmaj.stl), nadjene pogledom iz profila.
EYE_TIPS = [(0.3461, 0.1590, 0.1412),     # oko na strani kamere (+x, -y)
            (0.2733, 0.2139, 0.1485)]     # drugo oko
BULB_RADIUS = 0.0140    # poluprecnik izbocine (sfera provucena kroz vrhove izbocine daje 0.012 - 0.018)
EYE_SCALE = 1.12        # kugla oka je malo veca od izbocine
N_THETA, N_PHI = 36, 64

IRIS_CENTRE = np.array([255, 236, 90], float)    # svijetlo zuta
IRIS_EDGE = np.array([240, 120, 10], float)      # narandzasta
RIM = np.array([45, 22, 6], float)               # taman rub oka
PUPIL = np.array([12, 8, 6], float)


def bulb(points, normals, tip):
    """Centar oka i smjer pogleda iz vrhova oko vrha izbocine."""
    tip = np.asarray(tip, float)
    near = np.linalg.norm(points - tip, axis=1) < 0.012
    n = normals[near].mean(axis=0)
    n /= np.linalg.norm(n)
    return tip - BULB_RADIUS * n, n


def eye_mesh(centre, look, radius):
    up = np.array([0.0, 0.0, 1.0])
    e1 = np.cross(look, up)                    # vodoravno, okomito na pogled
    e1 /= np.linalg.norm(e1)
    e2 = np.cross(e1, look)                    # "gore" u ravni oka
    pts, nrm, rgb = [], [], []
    for it in range(N_THETA + 1):              # it = 0: pol u smjeru pogleda
        th = np.pi * it / N_THETA
        for ip in range(N_PHI):
            ph = 2.0 * np.pi * ip / N_PHI
            a, h, v = np.cos(th), np.sin(th) * np.cos(ph), np.sin(th) * np.sin(ph)
            d = a * look + h * e1 + v * e2
            pts.append(centre + radius * d)
            nrm.append(d)
            rho = np.sin(th)                   # udaljenost od ose pogleda (0 u sredini, 1 na rubu)
            if a < 0.30:
                col = RIM
            else:
                slit = 0.16 * np.sqrt(max(0.0, 1.0 - (v / 0.78) ** 2))
                if abs(h) < slit:
                    col = PUPIL
                else:
                    t = min(1.0, rho / 0.95)
                    col = IRIS_CENTRE * (1 - t) + IRIS_EDGE * t
                    if a < 0.42:               # tanak prelaz prema rubu
                        s = (a - 0.30) / 0.12
                        col = RIM * (1 - s) + col * s
            rgb.append(col)
    polys = vtkCellArray()
    for it in range(N_THETA):
        for ip in range(N_PHI):
            p00 = it * N_PHI + ip
            p01 = it * N_PHI + (ip + 1) % N_PHI
            p10 = (it + 1) * N_PHI + ip
            p11 = (it + 1) * N_PHI + (ip + 1) % N_PHI
            # redoslijed vrhova: normala trougla gleda van (inace ga OpenGL crta kao zadnju stranu, crno)
            if it > 0:                         # na polovima bi drugi trougao bio degenerisan
                polys.InsertNextCell(3, (p00, p01, p11))
            if it < N_THETA - 1:
                polys.InsertNextCell(3, (p00, p11, p10))
    pd = vtkPolyData()
    vp = vtkPoints()
    vp.SetData(numpy_to_vtk(np.asarray(pts, np.float32), deep=True))
    pd.SetPoints(vp)
    pd.SetPolys(polys)
    c = numpy_to_vtk(np.clip(np.rint(rgb), 0, 255).astype(np.uint8), deep=True)
    c.SetName("rgb")
    n = numpy_to_vtk(np.asarray(nrm, np.float32), deep=True)
    n.SetName("Normals")
    pd.GetPointData().AddArray(c)
    pd.GetPointData().SetNormals(n)
    pd.GetPointData().SetActiveScalars("rgb")
    return pd


def mark_cells(pd, value):
    arr = numpy_to_vtk(np.full(pd.GetNumberOfCells(), value, np.uint8), deep=True)
    arr.SetName("oko")
    pd.GetCellData().AddArray(arr)
    return pd


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--vtp", default=VTP)
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()

    r = vtkXMLPolyDataReader()
    r.SetFileName(args.vtp)
    r.Update()
    body = r.GetOutput()
    if body.GetCellData().GetArray("oko") is not None:      # vec ima oci: zadrzi samo tijelo
        th = vtkThreshold()
        th.SetInputData(body)
        th.SetInputArrayToProcess(0, 0, 0, 1, "oko")
        th.SetLowerThreshold(0)
        th.SetUpperThreshold(0)
        gf = vtkGeometryFilter()
        gf.SetInputConnection(th.GetOutputPort())
        gf.Update()
        body = vtkPolyData()
        body.DeepCopy(gf.GetOutput())
    else:
        body = mark_cells(body, 0)
    bounds0 = body.GetBounds()

    P = vtk_to_numpy(body.GetPoints().GetData()).astype(float)
    N = vtk_to_numpy(body.GetPointData().GetArray("Normals")).astype(float)
    app = vtkAppendPolyData()
    app.AddInputData(body)
    for tip in EYE_TIPS:
        centre, look = bulb(P, N, tip)
        print("oko: centar %s, pogled %s, r = %.4f" % (np.round(centre, 4), np.round(look, 3), BULB_RADIUS * EYE_SCALE))
        if not args.check:
            app.AddInputData(mark_cells(eye_mesh(centre, look, BULB_RADIUS * EYE_SCALE), 1))
    if args.check:
        return
    app.Update()
    out = app.GetOutput()
    out.GetPointData().SetActiveScalars("rgb")
    b1 = out.GetBounds()
    if max(abs(b1[i] - bounds0[i]) for i in range(6)) > 1e-6:
        raise RuntimeError("oci mijenjaju ogradjujuci kvadar modela (%s -> %s)" % (bounds0, b1))
    w = vtkXMLPolyDataWriter()
    w.SetFileName(args.vtp)
    w.SetInputData(out)
    w.SetDataModeToBinary()
    w.Write()
    print("upisano: %s (%d trouglova)" % (args.vtp, out.GetNumberOfCells()))


if __name__ == "__main__":
    main()
