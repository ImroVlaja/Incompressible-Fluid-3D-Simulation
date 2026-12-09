# fluid_app: simulacija i prikaz u jednom programu

`fluid_app` je novi program pored `fluid_serial`: računa simulaciju i odmah je prikazuje u prozoru (play/pauza,
slider, rotacija mišem), bez ParaView-a. Crta se bibliotekom **VTK**, na kojoj je napravljen i ParaView, pa su
volumen dima, boje i osvjetljenje isti kao u našim ParaView skriptama.

**Ništa postojeće se ne mijenja:** `fluid_serial`, benchmark skripte, `--export on`, `.vti/.pvd` i skripte u
`implementacija/src/paraview_*.py` i `viz/*.py` rade kao i prije. VTK za C++ je u svom folderu
(`implementacija/extern/`) i ne dira instalirani ParaView niti Python paket `vtk`.

## Status

| Faza | Šta | Status |
|---|---|---|
| 0 | prevođenje VTK-a (`tools/build_vtk.ps1`), CMake opcija `FLUID_WITH_RENDER` | ✅ 2026-12-08 (65 min, 144 MB; ctest 162/162) |
| 1 | S10 zmaj i S11 čajnik: model + dim + vatra iz simulacije, kamera iz skripte | ✅ 2026-12-08 (PNG provjeren) |
| 2 | play/pauza, slider, tasteri, tekst sa vremenom, napredak simulacije | 🧪 prozor radi; tasteri/slider čekaju ručnu provjeru |
| 3 | ostale scene (soba, S1–S3) | — (sada: sivi dim i siva prepreka) |
| 4 | `--play <pvd>`, PNG snimci, zip za tim | ✅ 2026-12-08 (zip provjeren; treba ga staviti u GitHub Release) |

## Šta svako treba imati

- Visual Studio 2022 sa „Desktop development with C++" i CMake (isto kao za `fluid_serial`).
- VTK 9.6.2 u folderu `implementacija/extern/vtk-9.6.2-msvc-x64` (144 MB). Ništa se ne instalira u Windows;
  folder je u `.gitignore` i ne ide u git. Dobija se na jedan od dva načina ispod.

### Način A: zip od člana tima (preporučeno, ~2 min)

Jedan član je već preveo VTK i napravio zip `vtk-9.6.2-msvc-x64.zip` (33 MB). Repo je privatan, pa CMake ne
može sam skinuti zip sa GitHub-a; skida se ručno (prijavljen u browseru):

1. GitHub → repo → **Releases** → `vtk-9.6.2-msvc-x64` → skini `vtk-9.6.2-msvc-x64.zip`.
2. Raspakuj u `implementacija\extern\` (iz root foldera repoa, u PowerShell-u):

   ```powershell
   Expand-Archive $HOME\Downloads\vtk-9.6.2-msvc-x64.zip -DestinationPath implementacija\extern
   ```

   Treba da postoji `implementacija\extern\vtk-9.6.2-msvc-x64\lib\cmake\vtk-9.6\vtk-config.cmake`.
   (Ako raspakuješ Explorerom sa „Extract All" i dobiješ dupli folder `vtk-9.6.2-msvc-x64\vtk-9.6.2-msvc-x64`,
   i to radi.)

Ako pri linkovanju javi grešku o verziji alata (npr. `LNK1257` ili „compiled with a newer toolset"), ažuriraj
Visual Studio 2022 (Visual Studio Installer → Update) ili koristi način B.

### Način B: sam prevedeš VTK (~65 min, jednom)

```powershell
powershell -ExecutionPolicy Bypass -File tools\build_vtk.ps1            # -Jobs 3 ako ima malo RAM-a
```

Skripta skine izvorni kod VTK 9.6.2 (54 MB sa Kitware-ovog GitHub mirrora, provjeri SHA256), prevede samo module
koje `fluid_app` koristi, instalira ih u `implementacija/extern/` i obriše privremeni folder
(`%TEMP%\fluid-vtk-build`, 3,2 GB tokom prevođenja). Treba bar 4 GB slobodno na disku.

### Kako se pravi zip i stavlja na GitHub (radi samo onaj ko je preveo VTK)

1. Zip: `powershell -ExecutionPolicy Bypass -File tools\build_vtk.ps1 -Zip`
   → `implementacija\extern\vtk-9.6.2-msvc-x64.zip` (33 MB; ako je VTK već preveden, samo napravi zip).
2. GitHub → repo → **Releases** → **Draft a new release** → **Choose a tag** → upiši `vtk-9.6.2-msvc-x64`
   → **Create new tag on publish** → naslov `VTK 9.6.2 za fluid_app (VS 2022 x64)` → prevuci zip u
   „Attach binaries" → **Publish release**.
   Zip ide samo u Release, ne u git (`extern/` je u `.gitignore`).

## Prevođenje i pokretanje

```powershell
cd implementacija
cmake --preset vs2022-render          # isto kao vs2022 + fluid_app
cmake --build --preset render         # samo fluid_app (sve: cmake --build --preset release)
```

Program se pokreće iz foldera `implementacija` (tu su `models/`):

```powershell
build\Release\fluid_app.exe S10 64 400 --impl omp       # zmaj: računa i odmah prikazuje
build\Release\fluid_app.exe S11 64 --impl omp           # čajnik, broj koraka iz scenarija (1400)
build\Release\fluid_app.exe S11 64 --impl omp --export on --export-dir output/cajnik   # + fajlovi za ParaView
build\Release\fluid_app.exe --play output/cajnik/fluid_S11_N64.pvd                      # pusti izvezene podatke
build\Release\fluid_app.exe S10 64 200 --png zmaj.png     # bez prozora: zadnji frame u PNG
build\Release\fluid_app.exe S10 64 --png-dir renders/zmaj # bez prozora: svi frameovi (za video)
build\Release\fluid_app.exe --help
```

Kako radi: simulacija ide u svojoj niti i svaki k-ti korak (kao `--export-every` scenarija, S10/S11: 5) sprema
frame u RAM (16-bitno, N = 64 sa `c` i `theta` ≈ 1 MB po frameu; limit `--max-ram 3072`). Prozor dok se računa
prikazuje najnoviji frame (**UŽIVO**), a kad simulacija završi, pušta sve frameove u petlji od početka.
Scenariji imaju podešavanja kao uz `--viz` u `fluid_serial`; `--solver`, `--K`, `--omega`, `--set`, `--threads`
rade isto.

| Verzija | Komanda |
|---|---|
| serijska (podrazumijevano) | `fluid_app S10 64` |
| OpenMP, sve jezgre, `static` | `fluid_app S10 64 --impl omp` |
| OpenMP, 4 niti, `dynamic` | `fluid_app S10 64 --impl omp --threads 4 --schedule dynamic` |

Isto kao `fluid_serial`: `--threads`/`--schedule` samo uz `--impl omp`. Izabrana verzija piše se u konzoli i u
gornjem redu prozora (npr. `omp, 6 niti, static`).

| Taster | Šta |
|---|---|
| Space | play / pauza (dok se računa: zaustavi praćenje najnovijeg frame-a) |
| ← → | frame nazad / naprijed |
| Home / End | prvi frame / uživo (ili zadnji frame) |
| + / − | brzina puštanja ×2 / ÷2 |
| R | kamera kao na početku (ista kao u skripti) |
| S | trenutna slika u PNG |
| Q, Esc | izlaz |
| miš | rotacija (lijevo), zum (točak / desno), pomjeranje (Shift + lijevo) |

Slider na dnu je vremenska linija. Opcije prikaza su iste kao u `viz/render_zmaj_cajnik.py`:
`--density`, `--no-fire`, `--no-shade`, `--box`, `--gray`, `--size W H`, `--fps`.

Isti izgled kao skripta: isti pipeline (CellData → `vtkCellDataToPointData` → `vtkGPUVolumeRayCastMapper`),
iste tačke boje i prozirnosti, ista tri svjetla, ista kamera, isti obojeni model (`models/*_boja.vtp`)
postavljen preko prepreke iz simulacije, ista formula za vatru (`theta / c`). Vrijednosti su u
`src/render/SceneStyle.cpp`; ako se mijenjaju u skripti, treba ih promijeniti i tamo.

`cmake --preset vs2022` (bez rendera) i dalje radi bez VTK-a; `fluid_serial` i benchmark se ne mijenjaju.

## Izmjereno (i5-9500, Intel UHD 630, 2026-12-08)

| Šta | Rezultat |
|---|---|
| prevođenje VTK-a | 65 min, najviše 3,2 GB na disku, poslije 144 MB |
| `fluid_app S10 64 200 --impl omp --png` | simulacija 11,5 s (17 koraka/s), 41 frame = 41 MB RAM-a |
| isto sa prozorom (uživo) | 12,8 koraka/s (prikaz uzme dio vremena), ~300 MB RAM-a ukupno |
| PNG jednog frame-a (1100×900, bez prozora) | ~150 ms (prvi ~1 s: prevođenje shadera) |
| `--play` 61 frame (S11) iz `.pvd` | učitavanje ~1 s |
