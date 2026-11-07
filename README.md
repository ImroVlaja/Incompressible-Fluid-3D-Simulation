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
