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

## S7 i S8: logorska vatra

```powershell
cd implementacija
build\Release\fluid_app.exe S7 64 --impl omp      # noć, vatra gori: plamen, dim se diže i vjetar ga nosi
build\Release\fluid_app.exe S8 64 --impl omp      # vatra tinja: gust, težak dim se vuče nisko po tlu
build\Release\fluid_serial.exe S7 64 --impl omp --export on --export-dir output/kamp
```

Video bez ParaView-a: `python viz/render_zmaj_cajnik.py implementacija/output/kamp/fluid_S7_N64.pvd --video kamp.mp4`.
Model "Camp fire" autora Joe (Sketchfab, CC-BY-4.0), teksturisan i prikazan kao animirani zmaj. Detalji (priprema modela,
svjetlo vatre, vjetar sa prizemnim slojem, parametri) su u [docs/logorska_vatra.md](docs/logorska_vatra.md).

## Odbrana

`implementacija/odbrana/meni.bat` nudi izbor scenarija (1–14) i veličine mreže, pa pokreće `fluid_app`. Za svaki
scenarij postoji i poseban `.bat` (npr. `S2_prepreka.bat`, `S7_logorska_vatra.bat`) koji se pokreće dvoklikom.
Prije prvog pokretanja: `cmake --preset vs2022-render` i `cmake --build --preset render` (iz `implementacija`).
Detalji su u [docs/render.md](docs/render.md#odbrana-bat-fajlovi).

