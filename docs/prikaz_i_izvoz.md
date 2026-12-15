# Prikaz (fluid_app) i izvoz za ParaView

Komande u ovom dokumentu se pokreću iz foldera `implementacija`.

## fluid_app: simulacija i prikaz u jednom programu

`fluid_app` je novi program pored `fluid_serial`: računa simulaciju i odmah je prikazuje u prozoru (play/pauza,
slider, rotacija mišem), bez ParaView-a. Crta se bibliotekom **VTK**, na kojoj je napravljen i ParaView, pa su
volumen dima, boje i osvjetljenje isti kao u našim ParaView skriptama.

**Ništa postojeće se ne mijenja:** `fluid_serial`, benchmark skripte, `--export on`, `.vti/.pvd` i skripte u
`implementacija/src/paraview_*.py` i `viz/*.py` rade kao i prije. VTK za C++ je u svom folderu
(`implementacija/extern/`) i ne dira instalirani ParaView niti Python paket `vtk`.


### Šta svako treba imati

- Visual Studio 2022 sa „Desktop development with C++" i CMake (isto kao za `fluid_serial`).
- VTK 9.6.2 u folderu `implementacija/extern/vtk-9.6.2-msvc-x64` (144 MB). Ništa se ne instalira u Windows;
  folder je u `.gitignore` i ne ide u git. Dobija se na jedan od dva načina ispod.

#### Način A: zip od člana tima (preporučeno, ~2 min)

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

#### Način B: sam prevedeš VTK (~65 min, jednom)

```powershell
powershell -ExecutionPolicy Bypass -File tools\build_vtk.ps1            # -Jobs 3 ako ima malo RAM-a
```

Skripta skine izvorni kod VTK 9.6.2 (54 MB sa Kitware-ovog GitHub mirrora, provjeri SHA256), prevede samo module
koje `fluid_app` koristi, instalira ih u `implementacija/extern/` i obriše privremeni folder
(`%TEMP%\fluid-vtk-build`, 3,2 GB tokom prevođenja). Treba bar 4 GB slobodno na disku.

#### Kako se pravi zip i stavlja na GitHub (radi samo onaj ko je preveo VTK)

1. Zip: `powershell -ExecutionPolicy Bypass -File tools\build_vtk.ps1 -Zip`
   → `implementacija\extern\vtk-9.6.2-msvc-x64.zip` (33 MB; ako je VTK već preveden, samo napravi zip).
2. GitHub → repo → **Releases** → **Draft a new release** → **Choose a tag** → upiši `vtk-9.6.2-msvc-x64`
   → **Create new tag on publish** → naslov `VTK 9.6.2 za fluid_app (VS 2022 x64)` → prevuci zip u
   „Attach binaries" → **Publish release**.
   Zip ide samo u Release, ne u git (`extern/` je u `.gitignore`).

### Prevođenje i pokretanje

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

### Izmjereno (i5-9500, Intel UHD 630, 2026-12-08)

| Šta | Rezultat |
|---|---|
| prevođenje VTK-a | 65 min, najviše 3,2 GB na disku, poslije 144 MB |
| `fluid_app S10 64 200 --impl omp --png` | simulacija 11,5 s (17 koraka/s), 41 frame = 41 MB RAM-a |
| isto sa prozorom (uživo) | 12,8 koraka/s (prikaz uzme dio vremena), ~300 MB RAM-a ukupno |
| PNG jednog frame-a (1100×900, bez prozora) | ~150 ms (prvi ~1 s: prevođenje shadera) |
| `--play` 61 frame (S11) iz `.pvd` | učitavanje ~1 s |

### Odbrana: `.bat` fajlovi

U `implementacija/odbrana/` je `meni.bat` (izbor scenarija 1–14 i veličine mreže N, pa `fluid_app`) i po jedan
fajl za svaki scenarij (`S1_dim.bat`, `S2_prepreka.bat`, … `S14_crtanje.bat`, dvoklik, N = 64, `--impl omp`).
Svi pozivaju `_pokreni.bat`, koji provjeri da postoji `build\Release\fluid_app.exe` i pokrene ga iz foldera
`implementacija` (tu su `models/`). Dodatne opcije se mogu dodati iz konzole, npr. `S7_logorska_vatra.bat --size 1600 1000`.

### Izgled scena iz specifikacije (S1–S5) i sobe (S9)

Vrijednosti su u `src/render/SceneStyle.cpp`. Sve scene osim S4/S5 (svijetla pozadina) i S7/S8 (noć) imaju istu pozadinu kao animirani zmaj (S12): tamnoplavi
gradijent i mreža poda.

- **S1–S3:** bijeli dim (boje i providnost kao u `viz/render_scenario.py`), tanak okvir kutije, kamera sprijeda i malo
  odozgo.
- **S2:** kugla kao siva površ. `FluidSolver` za kuglu pravi mrežu samo za prikaz, a maska ćelija se i dalje računa iz
  kugle (spec. 2.9, test `S2Obstacle.DisplayMeshMatchesSphereAndMaskIsUnchanged`). Uz izvoz se i za S2 piše
  `obstacle.stl`, pa se kugla vidi i u `--play` i u skriptama.
- **S4 (boja u vodi, crvena) i S5 (kap tinte, plava):** staklena posuda (akvarij) napunjena do 4/5 (z = 0,8 m), na
  svijetloj pozadini kao fotografija eksperimenta: providni zidovi stakla sa odsjajem, zelenkaste ivice, deblje dno i
  sjena ispod posude; bistra, blago tirkizna voda sa površinom i meniskusom; iznad je zrak. Boja **upija** svjetlo
  (tamne boje, bez sjenčenja, strma rampa providnosti), pa gust dio izgleda skoro crn, a tanke niti svjetlije.
- **S9:** obojena soba sa teksturama (`models/soba/visual`, isto kao `viz/render_room.py`) umjesto sive kolizione mreže,
  kamera iz `scene.json`, bijel dim kao u skripti. Dijelove sobe čita `src/render/RoomScene.cpp` (test
  `S9Room.SceneJsonListsTexturedPartsThatExist`). Uz `--gray` se crta siva mreža.

#### Voda u S4 i S5 (samo prikaz)

Simulacija ne računa slobodnu površinu. Uz `SimConfig::waterLevel = 0.8` ćelije iznad nivoa vode su za rješavač čvrste
(poklopac), a mirna površina vode se za ovo strujanje ponaša približno kao zid bez trenja. S5 je i inače samo za
vizualizaciju. S4 dobija vodu do 4/5 i izvor tik ispod površine samo uz `--viz` (i u `fluid_app`). Bez `--viz` S4 je kao
u specifikaciji (puna posuda, izvor na z = 0,85 m), pa se mjerenja i test zrcalne simetrije T5 ne mijenjaju (test
`WaterLevel.LidAboveSurfaceAndSourceInWater`). Nivo se može mijenjati sa `--set waterLevel=0.67`. Ako se mijenja, isti
broj treba upisati i u `SceneStyle::waterLevel`, da se voda u prikazu poklopi.

## Izvoz za ParaView: formati, opcije i mjerenje

### Ukratko

- Izvoz je **podrazumijevano isključen**. Uključuje se sa `--export on`.
- Kad je uključen, podrazumijevani format je **binarni `.vti` sa zlib kompresijom** (appended raw + `vtkZLibDataCompressor`),
  plus jedan **`.pvd`** fajl koji navodi sve frameove s fizičkim vremenom. U ParaViewu se otvara samo `.pvd`.
- Čitanje frame-a u VTK/ParaView čitaču je palo sa **~710 ms (ASCII) na 2–19 ms**, a jedan frame sa 9,7 MB na 2,2 MB
  (ili 0,08 MB kad se izvoze samo polja `c,solid`). Brojevi su ispod.
- Simulacija se nije mijenjala: stari ASCII izlaz nove verzije je **bajt-identičan** izlazu prethodne verzije
  (provjereno na svih 11 frameova za S2/N=64/100 koraka). Binarni format čuva **tačne float32 vrijednosti**
  (ASCII je zaokruživao na 6 značajnih cifara).

### Pokretanje

```powershell
cmake --preset vs2022
cmake --build --preset release

# bez izvoza (podrazumijevano) - samo simulacija, dijagnostika i sažetak vremena
build\Release\fluid_serial.exe S2 64 200

# preporučeno za vizualizaciju dima: samo potrebna polja, svaki 5. korak
build\Release\fluid_serial.exe S2 64 400 --export on --export-every 5 --export-fields c,solid

# sva polja, bez kompresije (najbrže pisanje, veći fajlovi)
build\Release\fluid_serial.exe S1 32 200 --export on --export-compress none

# stari ASCII format (čitljiv u editoru; sporo)
build\Release\fluid_serial.exe S1 32 200 --export on --export-format vti-ascii
```

| Opcija | Vrijednosti | Podrazumijevano |
|---|---|---|
| `--export` | `on` / `off` | `off` |
| `--export-format` | `vti` (binarni) / `vti-ascii` | `vti` |
| `--export-compress` | `zlib` / `none` | `zlib` (ako je preveden sa `FLUID_WITH_ZLIB=ON`) |
| `--export-level` | `1`..`9` (zlib) | `1` |
| `--export-every` | `N ≥ 1` (uvijek se piše i korak 0 i zadnji korak) | `10` |
| `--export-fields` | podskup od `c,velocity,solid` ili `all` | sva |
| `--export-dir` | putanja | `output` |

Bilo koja `--export-*` opcija sama uključuje izvoz (osim uz `--export off`). Opcije se mogu pisati i kao `--opcija=vrijednost`.
Stare opcije rade kao i prije: `vtk` (= `--export on`), `every=K`, `dir=PUTANJA`, `tol`.
Jedina razlika: `vtk` sada piše binarni format umjesto ASCII-ja (za stari format dodaj `--export-format vti-ascii`).

`--export-format vtkhdf` nije ugrađen u C++ (vidi dolje zašto); program tada ispiše kako napraviti `.vtkhdf` konverterom.

#### Izlaz programa

Na kraju se ispisuje kratak sažetak (nekoliko redova teksta; ništa se ne čuva u memoriji ni u fajlu):

```
Vrijeme po fazama (ukupno 35.2750 s, 352.751 ms po koraku):
  1 Advekcija       10.0410 s   28.5 %  [######..............]
  5 Pritisak        24.0123 s   68.1 %  [##############......]
  ...
== Sazetak izvrsavanja ===============================================
  Ukupno (wall)      36.304 s
  Simulacija         35.275 s   97.2 %  [#######################.]
  Izvoz               1.011 s    2.8 %  [#.......................]
  Ostalo              0.018 s    0.0 %  [........................]
  Brzina            352.751 ms/korak | 2.83 koraka/s | 0.74 Mcelija*korak/s
  Izvoz           11 frame(ova) + .pvd | 24.5 MB ukupno, 2.2 MB/frame | 91.9 ms/frame | 24 MB/s
  ParaView        C:\...\output\fluid_S2_N64.pvd
======================================================================
```

### ParaView

`src/paraview_plume.py` — podesi `SOURCE` (`.pvd`, `.vtkhdf` ili stari obrazac `fluid_S2_N32_*.vti`) i pokreni
(View → Python Shell → Run Script, ili `pvpython src/paraview_plume.py`). Prikaz je isti kao ranije; promjene u pipelineu:

| Prije | Sada | Zašto |
|---|---|---|
| čitač učitava `c`, `velocity`, `solid` | čita samo `c` | brzina se ne crta; 3/5 podataka manje po frameu |
| kontura prepreke + okvir se računaju u svakom frameu | jednom, iz prvog koraka (`ForceTime`) | prepreka je statična |
| `CellDatatoPointData` prosljeđuje i celijske nizove | `PassCellData = 0` | manje memorije i kopiranja |
| — | `CacheGeometryForAnimation` (limit 2 GB) | drugo i svako sljedeće puštanje ne čita fajlove ponovo |
| fiksna putanja na tuđem računaru | putanja relativna u odnosu na skriptu | |

Depth peeling (do 50 slojeva) je zadržan jer je potreban za ispravan prikaz ugniježđenih poluprozirnih izopovršina;
peeling ionako staje kad ponestane slojeva.

### Benchmark

Mašina: Windows 11, MSVC 2022 Release. Scenarij **S2, N = 64** (262 144 ćelije), 100 koraka, frame svakih 10 koraka → 11 frameova.

**Pisanje** (`tools/bench_export.ps1`; za stari exe vrijeme izvoza = razlika wall vremena sa i bez izvoza, korigovana za vrijeme solvera):

| Varijanta | MB ukupno | MB/frame | ms/frame pisanja |
|---|---:|---:|---:|
| postojeći (ASCII, stari exe) | 106,92 | 9,72 | 339 |
| vti-ascii (novi exe, isti format) | 106,92 | 9,72 | 358 |
| **vti binarni (raw)** | 46,76 | 4,25 | **8** |
| **vti binarni + zlib-1** (podrazumijevano) | 24,54 | 2,23 | 97 |
| **vti zlib-1, samo `c,solid`** | **0,88** | **0,08** | 11 |
| vtkhdf, gzip-1, 1 fajl (konverter) | 16,09 | 1,46 | (Python, 0,86 s za sve) |

Simulacija sama traje ~350 ms po koraku, pa je uz `--export-every 10` izvoz u binarnom formatu zanemariv (< 0,3 % ukupnog vremena).

**Učitavanje i reprodukcija** (`tools/bench_load.py`, VTK 9.7.2 — isti `vtkXMLImageDataReader`/`vtkHDFReader` kao u ParaViewu;
ms po frameu, medijana 3 prolaza, fajlovi u OS cache-u):

| Izvor | čitanje svih polja | čitanje samo `c` | stari pipeline + render | novi pipeline + render |
|---|---:|---:|---:|---:|
| postojeći ASCII | 711 | 142 | **831** | 188 |
| vti binarni (raw) | 6,0 | 2,7 | 141 | 83 |
| vti binarni + zlib-1 | 18,9 | 2,1 | 108 | 86 |
| vti zlib-1, `c,solid` | 3,8 | 4,6 | 92 | **64** |
| vtkhdf gzip-1 (1 fajl) | 17,1 | 13,0 | 116 | 83 |

"Stari pipeline" = sva polja + kontura prepreke u svakom frameu; "novi" = samo `c`, prepreka jednom. Oba uključuju
`CellDataToPointData`, 4 izopovršine i offscreen render 800×800 sa depth peelingom.
Od ~831 ms po frameu (stanje prije) dolazi se na ~64–86 ms; ostatak je kontura i renderovanje, ne čitanje.

#### Zašto nije VTKHDF u C++

- VTKHDF temporalni ImageData je podržan (format 2.0+). Provjereno sa VTK 9.7.2 `vtkHDFReader`: svi koraci se čitaju
  bit-tačno, uključujući statično polje `solid` upisano samo jednom.
- Specifikacija ne kaže u kojoj su jedinici `Steps/CellDataOffsets` za ImageData; mjerenjem je utvrđeno da je to **indeks koraka**.
- Jedan fajl ne znači brže čitanje: VTKHDF gzip je čitao 17 ms/frame, a binarni `.vti` sa zlib 19 ms praktično isto.
  Usko grlo je bilo parsiranje ASCII teksta, a ne broj fajlova.
- Pisanje VTKHDF-a iz C++ zahtijeva cijelu biblioteku HDF5 (nije instalirana; velika zavisnost). Zato je VTKHDF ponuđen kao
  opcioni konverter: `python tools/vti_to_vtkhdf.py output/fluid_S2_N64.pvd` (treba `numpy` i `h5py`).

#### Ponavljanje mjerenja

```powershell
# pisanje (opcionalno -OldExe <exe stare verzije> za poređenje)
powershell -ExecutionPolicy Bypass -File tools\bench_export.ps1 -Scenario S2 -N 64 -Steps 100 -Every 10
# + čitanje i reprodukcija (python sa paketom vtk, ili ParaView-ov pvpython)
powershell -ExecutionPolicy Bypass -File tools\bench_export.ps1 -Python "C:\Program Files\ParaView 5.13\bin\pvpython.exe" -Render
# samo čitanje postojećeg izlaza
pvpython tools\bench_load.py output\fluid_S2_N64.pvd --render
```

### Ograničenja

- Sva čitanja su sa toplim OS cache-om; čitanje sa hladnog diska je sporije, i tu manji (zlib) fajlovi dodatno dobijaju.
- Binarni format pretpostavlja little-endian (x86/x64/ARM64); na big-endian mašini `write` vraća grešku.
- zlib se preuzima pri konfiguraciji (FetchContent, SHA256 provjeren). Bez mreže: `-DFLUID_WITH_ZLIB=OFF` (binarni format bez kompresije i dalje radi).
