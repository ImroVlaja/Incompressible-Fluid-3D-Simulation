# Izvoz za ParaView: formati, opcije i benchmark

## Ukratko

- Izvoz je **podrazumijevano isključen**. Uključuje se sa `--export on`.
- Kad je uključen, podrazumijevani format je **binarni `.vti` sa zlib kompresijom** (appended raw + `vtkZLibDataCompressor`),
  plus jedan **`.pvd`** fajl koji navodi sve frameove s fizičkim vremenom. U ParaViewu se otvara samo `.pvd`.
- Čitanje frame-a u VTK/ParaView čitaču je palo sa **~710 ms (ASCII) na 2–19 ms**, a jedan frame sa 9,7 MB na 2,2 MB
  (ili 0,08 MB kad se izvoze samo polja `c,solid`). Brojevi su ispod.
- Simulacija se nije mijenjala: stari ASCII izlaz nove verzije je **bajt-identičan** izlazu prethodne verzije
  (provjereno na svih 11 frameova za S2/N=64/100 koraka). Binarni format čuva **tačne float32 vrijednosti**
  (ASCII je zaokruživao na 6 značajnih cifara).

## Pokretanje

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
Stare opcije rade kao i prije: `vtk` (= `--export on`), `every=K`, `dir=PUTANJA`, `noise`, `tol`.
Jedina razlika: `vtk` sada piše binarni format umjesto ASCII-ja (za stari format dodaj `--export-format vti-ascii`).

`--export-format vtkhdf` nije ugrađen u C++ (vidi dolje zašto); program tada ispiše kako napraviti `.vtkhdf` konverterom.

### Izlaz programa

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

## ParaView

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

## Benchmark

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

### Zašto nije VTKHDF u C++

- VTKHDF temporalni ImageData je podržan (format 2.0+). Provjereno sa VTK 9.7.2 `vtkHDFReader`: svi koraci se čitaju
  bit-tačno, uključujući statično polje `solid` upisano samo jednom. **ParaView na ovoj mašini nije instaliran**, pa
  podrška u konkretnoj ParaView verziji nije provjerena (prema dokumentaciji treba ParaView ≥ 5.12).
- Specifikacija ne kaže u kojoj su jedinici `Steps/CellDataOffsets` za ImageData; mjerenjem je utvrđeno da je to **indeks koraka**.
- Jedan fajl ne znači brže čitanje: VTKHDF gzip je čitao 17 ms/frame, a binarni `.vti` sa zlib 19 ms — praktično isto.
  Usko grlo je bilo parsiranje ASCII teksta, a ne broj fajlova.
- Pisanje VTKHDF-a iz C++ zahtijeva cijelu biblioteku HDF5 (nije instalirana; velika zavisnost). Zato je VTKHDF ponuđen kao
  opcioni konverter: `python tools/vti_to_vtkhdf.py output/fluid_S2_N64.pvd` (treba `numpy` i `h5py`).

### Ponavljanje mjerenja

```powershell
# pisanje (opcionalno -OldExe <exe stare verzije> za poređenje)
powershell -ExecutionPolicy Bypass -File tools\bench_export.ps1 -Scenario S2 -N 64 -Steps 100 -Every 10
# + čitanje i reprodukcija (python sa paketom vtk, ili ParaView-ov pvpython)
powershell -ExecutionPolicy Bypass -File tools\bench_export.ps1 -Python "C:\Program Files\ParaView 5.13\bin\pvpython.exe" -Render
# samo čitanje postojećeg izlaza
pvpython tools\bench_load.py output\fluid_S2_N64.pvd --render
```

## Ograničenja

- Vremena čitanja su izmjerena VTK čitačima koje koristi ParaView, ali **ne u samom ParaView GUI-ju** (nije instaliran ovdje).
  `paraview_plume.py` je sintaksno provjeren, ali nije pokrenut u ParaViewu. Za mjerenje u ParaViewu pokreni `bench_load.py` kroz `pvpython`.
- Sva čitanja su sa toplim OS cache-om; čitanje sa hladnog diska je sporije, i tu manji (zlib) fajlovi dodatno dobijaju.
- Binarni format pretpostavlja little-endian (x86/x64/ARM64); na big-endian mašini `write` vraća grešku.
- zlib se preuzima pri konfiguraciji (FetchContent, SHA256 provjeren). Bez mreže: `-DFLUID_WITH_ZLIB=OFF` (binarni format bez kompresije i dalje radi).
