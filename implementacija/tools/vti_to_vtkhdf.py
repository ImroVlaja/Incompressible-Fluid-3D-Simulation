# -*- coding: utf-8 -*-
"""Pretvara seriju .vti frameova iz fluid_serial u JEDAN temporalni VTKHDF fajl (.vtkhdf).

Upotreba:
    python tools/vti_to_vtkhdf.py output/fluid_S2_N64.pvd [izlaz.vtkhdf] [--compress gzip|none]
                                  [--level 1..9] [--fields c,solid]

Zavisnosti: numpy, h5py  (pip install numpy h5py). VTK/ParaView nisu potrebni za konverziju.
Cita sva tri formata koja pise fluid_serial: binarni (raw), binarni+zlib i stari ASCII.

Format (VTKHDF 2.0, Type=ImageData, temporalni):
    /VTKHDF                     attrs Version=[2,0], Type, WholeExtent, Origin, Spacing, Direction
    /VTKHDF/CellData/<ime>      [vrijeme, z, y, x(, komponente)], jedan HDF5 chunk po koraku
    /VTKHDF/Steps               attr NSteps; Values = fizicko vrijeme iz .pvd
    /VTKHDF/Steps/CellDataOffsets/<ime>  = indeks koraka (0, 1, 2, ...)
Napomena o offsetima: specifikacija ne navodi jedinicu za ImageData; provjereno sa VTK 9.7.2
(vtkHDFReader) da je jedinica INDEKS KORAKA u prvoj dimenziji (ne broj vrijednosti).
Polje "solid" se ne mijenja u vremenu pa se upisuje samo jednom (offset 0 za sve korake).
Citanje temporalnog ImageData VTKHDF-a: VTK >= 9.3 / ParaView >= 5.12 (ovdje provjereno samo sa VTK 9.7.2).
"""
import argparse
import os
import re
import struct
import sys
import time
import xml.etree.ElementTree as ET
import zlib

import numpy as np

try:
    import h5py
except ImportError:
    sys.exit("Potreban je h5py:  pip install h5py numpy")

DTYPES = {"Float32": np.float32, "Float64": np.float64, "UInt8": np.uint8, "Int32": np.int32}
STATIC = {"solid"}  # polja koja se ne mijenjaju tokom simulacije


def read_pvd(path):
    """Lista (vrijeme, putanja) iz .pvd kolekcije."""
    root = ET.parse(path).getroot()
    base = os.path.dirname(os.path.abspath(path))
    out = [(float(d.get("timestep")), os.path.join(base, d.get("file"))) for d in root.iter("DataSet")]
    return sorted(out)


def read_vti(path, wanted=None):
    """Cita .vti koji pise fluid_serial. Vraca (extent, origin, spacing, {ime: (niz, komponente)})."""
    with open(path, "rb") as f:
        data = f.read()
    cut = data.find(b"<AppendedData")
    head = (data if cut < 0 else data[:cut]).decode("ascii", "replace")
    attr = lambda name, text=head: re.search(r'\b%s="([^"]*)"' % name, text).group(1)
    extent = [int(x) for x in attr("WholeExtent").split()]
    origin = [float(x) for x in attr("Origin").split()]
    spacing = [float(x) for x in attr("Spacing").split()]
    zlib_comp = "vtkZLibDataCompressor" in head
    if cut >= 0:
        if 'header_type="UInt64"' not in head:
            raise ValueError("%s: ocekivan header_type=UInt64" % path)
        base = data.index(b"_", cut) + 1
    arrays = {}
    for m in re.finditer(r"<DataArray([^>]*?)(/>|>(.*?)</DataArray>)", head if cut >= 0 else data.decode("ascii"),
                         re.S):
        tag = m.group(1)
        name = attr("Name", tag)
        if wanted is not None and name not in wanted:
            continue
        dtype = DTYPES[attr("type", tag)]
        nc = int(attr("NumberOfComponents", tag))
        fmt = attr("format", tag)
        if fmt == "ascii":
            arr = np.array(m.group(3).split(), dtype=dtype)
        elif fmt == "appended":
            pos = base + int(attr("offset", tag))
            if zlib_comp:
                nb, bs, last = struct.unpack_from("<3Q", data, pos)
                sizes = struct.unpack_from("<%dQ" % nb, data, pos + 24)
                p = pos + 24 + 8 * nb
                chunks = []
                for s in sizes:
                    chunks.append(zlib.decompress(data[p:p + s]))
                    p += s
                raw = b"".join(chunks)
            else:
                (n,) = struct.unpack_from("<Q", data, pos)
                raw = data[pos + 8:pos + 8 + n]
            arr = np.frombuffer(raw, dtype=dtype)
        else:
            raise ValueError("%s: nepodrzan format niza %s" % (path, fmt))
        arrays[name] = (arr, nc)
    return extent, origin, spacing, arrays


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("pvd", help="fluid_<S>_N<n>.pvd koji pise fluid_serial")
    ap.add_argument("out", nargs="?", help="izlazni .vtkhdf (podrazumijevano pored .pvd)")
    ap.add_argument("--compress", choices=["gzip", "none"], default="gzip")
    ap.add_argument("--level", type=int, default=1, help="gzip nivo 1..9 (podrazumijevano 1)")
    ap.add_argument("--fields", help="npr. c,solid (podrazumijevano sva polja iz .vti)")
    a = ap.parse_args()

    frames = read_pvd(a.pvd)
    if not frames:
        sys.exit("Prazna kolekcija: %s" % a.pvd)
    out = a.out or os.path.splitext(a.pvd)[0] + ".vtkhdf"
    wanted = set(a.fields.split(",")) if a.fields else None

    t0 = time.perf_counter()
    extent, origin, spacing, first = read_vti(frames[0][1], wanted)
    nx, ny, nz = extent[1] - extent[0], extent[3] - extent[2], extent[5] - extent[4]  # broj celija
    nsteps = len(frames)
    comp = dict(compression="gzip", compression_opts=a.level, shuffle=True) if a.compress == "gzip" else {}

    with h5py.File(out, "w") as h:
        g = h.create_group("VTKHDF")
        g.attrs["Version"] = np.array([2, 0], dtype="i8")
        g.attrs.create("Type", np.bytes_("ImageData"), dtype=h5py.string_dtype("ascii", len("ImageData")))
        g.attrs["WholeExtent"] = np.array(extent, dtype="i8")
        g.attrs["Origin"] = np.array(origin, dtype="f8")
        g.attrs["Spacing"] = np.array(spacing, dtype="f8")
        g.attrs["Direction"] = np.eye(3).ravel()
        cd = g.create_group("CellData")
        st = g.create_group("Steps")
        st.attrs["NSteps"] = np.int64(nsteps)
        st.create_dataset("Values", data=np.array([t for t, _ in frames], dtype="f8"))
        offs = st.create_group("CellDataOffsets")

        dsets = {}
        for name, (arr, nc) in first.items():
            shape = (nz, ny, nx) + ((nc,) if nc > 1 else ())
            nt = 1 if name in STATIC else nsteps
            dsets[name] = cd.create_dataset(name, shape=(nt,) + shape, dtype=arr.dtype, chunks=(1,) + shape, **comp)
            dsets[name][0] = arr.reshape(shape)
            offs.create_dataset(name, data=np.zeros(nsteps, "i8") if name in STATIC else np.arange(nsteps, dtype="i8"))

        for i, (_, path) in enumerate(frames[1:], start=1):  # jedan frame u memoriji
            _, _, _, arrays = read_vti(path, set(dsets) - STATIC)
            for name, (arr, _) in arrays.items():
                dsets[name][i] = arr.reshape(dsets[name].shape[1:])

    dt = time.perf_counter() - t0
    in_bytes = sum(os.path.getsize(p) for _, p in frames)
    print("Upisano: %s\n  %d koraka, polja %s, %.1f MB (ulaz %.1f MB), %.2f s"
          % (out, nsteps, ",".join(dsets), os.path.getsize(out) / 2**20, in_bytes / 2**20, dt))


if __name__ == "__main__":
    main()
