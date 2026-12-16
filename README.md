# P10: 3D simulacija nekompresibilnog fluida

Projekat iz predmeta **Paralelni računarski sistemi**. Simulacija dima i boje u vodi metodom *Stable Fluids*
(Stam 1999) na MAC mreži N³, sa tri implementacije istog algoritma: **serijska**, **OpenMP** (CPU, gotovo) i
**GPU** (sljedeći korak). Uz simulaciju ide program `fluid_app` koji računa i odmah prikazuje rezultat (VTK).

**Izvještaj sa ciljevima, metodom i rezultatima: [docs/P10_Izvjestaj.pdf](docs/P10_Izvjestaj.pdf)**

| S5 – kap tinte u vodi | S10 – zmaj (dim i vatra) | S13 – aerotunel |
|---|---|---|
| ![S5](docs/img/primjeri/S5_tinta.gif) | ![S10](docs/img/primjeri/S10_zmaj.png) | ![S13](docs/img/primjeri/S13_aerotunel.png) |
| **S7 – logorska vatra** | **S12 – animirani zmaj** | **S14 – crtanje dimom mišem** |
| ![S7](docs/img/kamp_S7.png) | ![S12](docs/img/primjeri/S12_zmaj_animacija.gif) | ![S14](docs/img/primjeri/S14_crtanje.png) |

## Gdje je šta

```
README.md                  ovaj fajl: pregled, prevođenje, pokretanje
P10_Projektna_specifikacija.pdf
docs/
  P10_Izvjestaj.pdf        izvještaj: ciljevi, metoda, implementacija, rezultati mjerenja, zaključci
  izvjestaj/izvjestaj.html izvor izvještaja; izvjestaj/napravi_pdf.bat od njega pravi P10_Izvjestaj.pdf
  P10_Izvjestaj_napretka.pdf  raniji izvještaj o napretku (novembar)
  scenariji.md             svi scenariji S0–S14: šta prikazuju, parametri, kako se pokreću
  prikaz_i_izvoz.md        fluid_app (VTK), ParaView izvoz (.vti/.pvd), skripte za video
  renderer.md              scenariji u OpenGL forward rendereru (FluidApp): prevođenje, pokretanje, snimanje
  literatura.md            10 radova i javni repozitoriji na koje se oslanjamo
  1 ... 2 ... 3 .../       PDF-ovi radova
  img/                     slike za dokumentaciju
renderer/                  OpenGL forward renderer (fork, git submodule) + naš FluidApp u renderer/fluid-app/
implementacija/
  src/, include/           solver (FluidSolver, Advection, Pressure, Forces, Source, ...)
  src/render/, src/app/    fluid_app: prozor, kamera, volumen, GIF/AVI
  tests/                   GoogleTest (ctest)
  models/                  modeli prepreka (zmaj, čajnik, soba, logorska vatra, Fatalis)
  odbrana/                 .bat fajlovi: dvoklik pokreće scenarij u fluid_app
  tools/                   priprema modela, prevođenje VTK-a, mjerenje izvoza
bench/                     run_benchmarks.py (E1–E5), rezultati i grafike (bench/results/summary.md)
analysis/analyze.py        tabele, grafike i provjera hipoteza iz CSV-a
viz/                       Python/VTK skripte za video bez ParaView-a
```

## Prevođenje (Windows, Visual Studio 2022)

```powershell
cd implementacija
cmake --preset vs2022            # samo simulacija + testovi (bez VTK-a)
cmake --build --preset release
ctest --preset release           # testovi
```

Za `fluid_app` treba VTK 9.6.2 u `implementacija/extern/` (zip iz GitHub Releases ili
`tools/build_vtk.ps1`, vidi [docs/prikaz_i_izvoz.md](docs/prikaz_i_izvoz.md)):

```powershell
cmake --preset vs2022-render
cmake --build --preset render
```

## Pokretanje

### Najlakše: `.bat` fajlovi (odbrana)

Prvo jednom prevedi `fluid_app` (gore, `vs2022-render`). Zatim u Exploreru otvori `implementacija\odbrana` i
**dvoklikni** na scenarij, npr. `S5_kap_tinte.bat` (N = 64, sve jezgre), ili na **`meni.bat`**, koji pita:

```
Scenarij (1-14): 5
Velicina mreze N (Enter = 64; 32 brzo, 96 ljepse ali sporije): 96
```

Iz konzole (PowerShell ili cmd, iz root foldera repoa) isto, uz dodatne opcije koje se prosljeđuju programu:

```powershell
implementacija\odbrana\meni.bat
implementacija\odbrana\S5_kap_tinte.bat
implementacija\odbrana\S7_logorska_vatra.bat --size 1600 1000        # veći prozor
implementacija\odbrana\S12_zmaj_animacija.bat --gif zmaj.gif         # bez prozora, snimi GIF
```

Program prvo računa i odmah prikazuje (UŽIVO), a kad završi pušta animaciju u petlji. U prozoru: **H** pomoć,
**Space** play/pauza, **← →** frame, **R** kamera, **1–4** kamere, **B** okvir, **F** vatra, **S** slika, **V** video,
**G** GIF, **Q** izlaz; mišem rotacija (lijevo) i zum (točak). U S14: **D**, pa lijevi klik i vuci.

### Iz konzole

Sve komande se pokreću iz foldera `implementacija` (tu su `models/`).

```powershell
# simulacija + prikaz u prozoru (Space play/pauza, miš rotira, H pomoć)
build\Release\fluid_app.exe S5 64 --impl omp

# samo račun (mjerenje): serijski ili OpenMP, crveno-crni SOR za pritisak
build\Release\fluid_serial.exe S1 64 200 --impl serial
build\Release\fluid_serial.exe S1 64 200 --impl omp --threads 6 --schedule dynamic --solver rb --omega 1.8 --K 30

# izvoz za ParaView (.vti + .pvd)
build\Release\fluid_serial.exe S2 64 400 --export on --export-every 5 --export-fields c,solid

# slika / video / GIF bez prozora
build\Release\fluid_app.exe S10 64 --png zmaj.png
build\Release\fluid_app.exe S12 64 --video zmaj.avi
build\Release\fluid_app.exe --play output\fluid_S12_N64.pvd --gif zmaj.gif --orbit 10
```

### U OpenGL forward rendereru

Isti scenariji i u rendereru sa predmeta (dim, vatra, voda, modeli sa sjenama), npr. `renderer\fluid.bat S12`.
Prevođenje i upravljanje: [docs/renderer.md](docs/renderer.md).

Mjerenja: `python bench/run_benchmarks.py` (pa `python analysis/analyze.py`); rezultati su u
[bench/results/summary.md](bench/results/summary.md).

## Scenariji

| | Scenarij | Napomena |
|---|---|---|
| S0 | miran fluid | test |
| S1 | dim iz izvora | specifikacija |
| S2 | dim oko kugle | specifikacija |
| S3 | topao dim (temperatura, hlađenje) | specifikacija |
| S4 | boja tone u vodi | specifikacija (zrcalna slika S1) |
| S5 | kap tinte u vodi, vrtložni prsten | prikaz |
| S6 | dim kroz dvije pregrade | prikaz |
| S7, S8 | logorska vatra noću: gori / tinja | prikaz |
| S9 | dim iz hodnika ulazi u sobu | prikaz |
| S10, S11 | zmaj bljuje vatru, čajnik i para | prikaz |
| S12 | animirani zmaj, izvor prati usta | prikaz |
| S13 | aerotunel: Kármánova staza, Strouhalov broj | prikaz + mjerenje (St = 0,18) |
| S14 | crtanje dimom mišem | interaktivno |

Mjerenja (E1–E5) i hipoteze se rade samo na S1–S3; ostali scenariji ne mijenjaju njihove rezultate.
Detalji: [docs/scenariji.md](docs/scenariji.md).

## Rezultati ukratko (OpenMP 12 niti, Ryzen 5 5600H, 6 jezgara / 12 niti)

| N | serijska [ms/korak] | OpenMP 12 niti, dynamic [ms/korak] | ubrzanje |
|---|---|---|---|
| 64 | 146,8 | 29,1 | **5,05×** |
| 128 | 1108,6 | 209,5 | **5,29×** |

OpenMP rezultat je bit-identičan serijskom. Crveno-crni SOR za isto vrijeme ostavlja ~9× manju divergenciju od
Jacobija (E6). Najveći dio vremena je advekcija (~45–65 %), pa pritisak (~22–40 %).
Više u izvještaju i u [bench/results/summary.md](bench/results/summary.md).

## Modeli i licence

Stanford dragon i Utah teapot (javni modeli); „Fatalis“ (sharksly, CC-BY-4.0), „Camp fire“ (Joe, CC-BY-4.0),
„Simple Sia's Room“ (EnyongSia, CC-BY-4.0) sa Sketchfab-a. Modeli nisu naši; licence su u
`implementacija/models/*/license.txt` i [docs/scenariji.md](docs/scenariji.md).
