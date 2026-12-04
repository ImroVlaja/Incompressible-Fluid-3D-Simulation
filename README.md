# Incompressible Fluid Simulation (3D)

Projekat iz predmeta Paralelni računarski sistemi.

## Opis projekta

Cilj projekta je implementacija trodimenzionalne simulacije nekompresibilnog fluida uz poređenje sekvencijalnog CPU izvršavanja, paralelizacije na CPU-u i GPU ubrzanja.

## Dokumentacija

Detaljna dokumentacija algoritama, numeričkih metoda i paralelizacije nalazi se u folderu [docs](docs/).
## Pokretanje i izvoz za ParaView

```powershell
cd implementacija
cmake --preset vs2022 ; cmake --build --preset release
build\Release\fluid_serial.exe S2 64 400 --export on --export-every 5 --export-fields c,solid
```

Izvoz je podrazumijevano isključen. Opcije, formati (binarni/zlib `.vti` + `.pvd`, VTKHDF konverter), ParaView skripta i benchmark su opisani u [implementacija/EXPORT.md](implementacija/EXPORT.md).

## S9: dim iz hodnika ulazi u sobu

```powershell
cd implementacija
build\Release\fluid_serial.exe --scenario S9 --N 96 --export on
```

Prikaz u ParaView-u: `implementacija/src/paraview_room.py`; video bez ParaView-a: `python viz/render_room.py implementacija/output/fluid_S9_N96.pvd --video S9.mp4`.
Detalji (model sobe, hodnik, parametri) su u [docs/pregled_uradjenog.md](docs/pregled_uradjenog.md#s9-dim-iz-hodnika-ulazi-u-sobu-faza-e).

## S10 i S11: zmaj i čajnik

```powershell
cd implementacija
build\Release\fluid_serial.exe S10 96 --export on --export-dir output/zmaj
build\Release\fluid_serial.exe S11 96 --export on --export-dir output/cajnik
```

Prikaz u ParaView-u (obojen model + dim): `implementacija/src/paraview_zmaj_cajnik.py`; video bez ParaView-a:
`python viz/render_zmaj_cajnik.py implementacija/output/zmaj/fluid_S10_N96.pvd --video zmaj.mp4`.
Detalji su u [docs/scene_zmaj_cajnik.md](docs/scene_zmaj_cajnik.md).
