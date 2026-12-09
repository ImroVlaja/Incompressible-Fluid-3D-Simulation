# Plan do finalne predaje (serijska + CPU paralelizacija), pa GPU

Napisano 2026-12-09. Stanje: serijska verzija (v1.1 Jacobi, v2 crveno-crni SOR) i OpenMP (osobe A i B) su
gotove i bit-identične serijskoj; `fluid_app` (simulacija + prikaz) radi za S10/S11; mjerenja postoje samo sa
IMRANLAPTOP-a i to sa commita `84e094e` sa necommitovanim izmjenama (prije završene advekcije), pa se za predaju
**moraju ponoviti** na zadnjem commitu.

## 1. Render (`fluid_app`): šta još treba

| Prioritet | Šta | Zašto | Vrijeme |
|---|---|---|---|
| **obavezno** | S1–S4: bijeli dim na crnoj pozadini, S2 siva kugla, okvir kutije (iz `viz/render_scenario.py`) | to su scenariji iz specifikacije; na odbrani se prvo njih pokazuje | 2–3 h |
| **obavezno** | S5 kap tinte: bijela pozadina, indigo tinta (stil `ink` iz `render_scenario.py`) | već postoji u simulaciji, lijepo izgleda na odbrani | 1–2 h |
| **obavezno** | `.bat` fajlovi za odbranu (`pokreni_zmaj.bat`, `pokreni_S1.bat` …) | profesor pokreće bez kucanja opcija | 30 min |
| korisno | S6–S8 (pregrade, kamp): siva mreža + dim; kamera po scenariju | scenariji već postoje | 2–3 h |
| korisno | S9 soba: ~40 obojenih/teksturisanih `.vtp` dijelova iz `models/soba/visual` (iz `render_room.py`) | najljepša scena, ali najviše posla | 0,5–1 dan |
| korisno | tasteri: `B` okvir, `M` model, `F` vatra, `G` prelaz boja pozadine kao ParaView | mali posao, lijepo za demo | 1–2 h |
| opciono | `--video zmaj.mp4` (ffmpeg iz PNG-ova, kao skripte) | video za prezentaciju | 1 h |
| ne treba | meniji/GUI (ImGui), izbor scenarija mišem, uređivanje transfer funkcija | prevelik posao za ono što profesor traži ("prikaz + play") | — |

Ukupno za obavezno + korisno: **~1,5–2 dana**.

## 2. Vektorizacija (SIMD)

Cilj: pokazati koliko donosi SIMD (AVX2, 8 float-ova po instrukciji) uz OpenMP, i potkrijepiti H3 (memorijska
propusnost). Obje mašine imaju AVX2 (i5-9500, Ryzen 5 5600H).

| Korak | Šta | Vrijeme |
|---|---|---|
| V0 | build sa `/Qvec-report:2`: lista petlji koje MSVC već vektorizuje i razlozi za ostale (kodovi 1200, 1300…) | 2 h |
| V1 | CMake opcija `FLUID_SIMD=ON` → `/arch:AVX2` (+ `-march=native` za gcc); poseban build folder `build-simd`, da `fluid_serial` bez SIMD-a ostane referenca | 1 h |
| V2 | jednostavne petlje: divergencija, projekcija, granice, sile (uzgon, hlađenje), Jacobi (`#pragma omp simd` na unutrašnjoj `i` petlji, lokalni pokazivači sa `__restrict`) | 1 dan |
| V3 | crveno-crni: sada `i += 2` (preskače svaku drugu ćeliju, loše za SIMD). Varijanta: računaj cijeli red i upiši samo ćelije jedne boje (blend/maska), ili razdvoj p na crni i crveni niz. Izmjeriti obje | 1–1,5 dan |
| V4 | advekcija: trilinearna interpolacija čita "nasumične" adrese (gather); probati `omp simd` na `i` petlji i izmjeriti; ne forsirati ako nije brže | 1 dan |
| V5 | provjera: `ctest` i E1 (polja vs serijska). SIMD smije promijeniti zadnje bitove (drugi redoslijed računanja) — dokumentovati rel. L2, ne mora biti 0 | 0,5 dan |

Očekivanje (napisati u izvještaju kao hipotezu prije mjerenja): pritisak i jednostavne petlje su ograničene
memorijom, pa SIMD donosi malo (1,1–1,5×); veći dobitak samo gdje ima više računa po bajtu (vorticity, dijelovi
advekcije). Ukupno: **~4–5 dana**.

## 3. Mjerenja za predaju

### Pravila (svako mjerenje)

- zadnji commit, **čisto radno stablo** (u CSV-u kolona commit ne smije imati "izmijenjeno radno stablo");
- `cmake --preset vs2022` + Release, `ctest` prolazi prije mjerenja;
- laptop na struji, plan napajanja "High performance"/"Best performance", zatvoreni browser/Teams/OneDrive,
  bez rada na računaru za vrijeme mjerenja (preko noći);
- skripta već radi: 10 koraka zagrijavanja, 200 mjerenih, **5 ponavljanja (N ≤ 64) / 3 (N ≥ 96)**, medijana +
  min–max, `OMP_PROC_BIND=close`, `OMP_PLACES=cores`;
- **novo:** za OpenMP sa svim nitima 7 ponavljanja (na Ryzenu je S1 N=64, 6 niti imao raspon 28,5–39,3 ms);
- uvijek novi CSV (bez `--resume` na stari).

### Šta se mjeri

| Eksp. | Šta pokazuje | Konfiguracije | Mašine |
|---|---|---|---|
| E1 | tačnost: omp (1 i sve niti), SIMD = serijska | S1, S2, N=64, koraci 1/10/200 | obje |
| E2 | udio faza (hipoteza H2) | S1, S3 × N=64, 128 × serial/omp | obje |
| E3 | ubrzanje i efikasnost po nitima (H3) | S1 × N=64, 128 × 1, 2, 4, 6 niti; **Ryzen još 8, 12 (SMT)** | obje |
| E4 | vrijeme i propusnost od N | S1 × N=32, 64, 96, 128 × serial/omp | obje |
| E5 | `static` vs `dynamic` | S1, S2 × N=64, 128 | obje |
| E6 (H5) | Jacobi (v1.1) vs crveno-crni (v2): ms/korak **i** iteracije do iste tolerancije | S1 N=64, 128, `--tol` | obje |
| E7 (novo) | SIMD: serial vs serial+SIMD, omp vs omp+SIMD, po fazama | S1 × N=64, 128 | obje |
| E8 (novo) | gornja granica memorije: STREAM-like kopija (GB/s) za 1…sve niti; poređenje sa GB/s koje postiže pritisak | — | obje |
| VTune | hotspots (serial), memory-access i threading (omp 6 niti) | S1 N=64 i 128 | i5-9500 (Intel) |

Dvije konfiguracije solvera (svaka u svom CSV-u):
1. **specifikacija** (Jacobi K=80, semi-Lagrange): `python bench/run_benchmarks.py`
2. **v2** (glavna verzija): `python bench/run_benchmarks.py --rb`

Procjena trajanja pune matrice: Ryzen ~3–5 h po konfiguraciji, i5-9500 ~5–7 h (serijska N=128 je ~1,1 s po
koraku). Dakle: **2 noći po mašini** (spec + v2), plus jedna noć za E7 kad SIMD bude gotov.

Poslije: `python analysis/analyze.py` → `bench/results/summary.md` + grafike; u izvještaj ide tabela hipoteza
H1–H5 sa podrškom iz grafika.

### Raspored

| Dan | Šta |
|---|---|
| 1–2 | render (obavezno dio), V0–V1; dopuna `run_benchmarks.py` (E3 SMT tačke, 7 ponavljanja, E6, E8) |
| 3–5 | vektorizacija V2–V5 |
| noći 1–2 | mjerenja spec + v2 na obje mašine (može odmah, na trenutnom kodu bez SIMD-a; SIMD je poseban build) |
| 6 | E7 (SIMD) + VTune |
| 7–8 | analiza, grafike, izvještaj, `.bat` za odbranu |

## 4. GPU paralelizacija (poslije predaje CPU dijela)

### Šta je to

Na GPU-u se simulacija ne radi petljama po k-slojevima, nego **jedan "kernel" po fazi**: mali program koji se
istovremeno pokrene za svaku ćeliju (64³ = 262 144 niti). Niti su grupisane u blokove/work-grupe (npr. 8×8×4 =
256 niti; zato skripta već ima `--wg 4x4x4 | 8x8x4 | 8x8x8` i eksperiment E5 za GPU). Sva polja (u, v, w, p, c,
theta, au/av/aw) **stalno žive u memoriji grafičke**; na CPU se kopira samo kad treba izvoz, dijagnostika ili
prikaz. Prenos preko PCIe mjeri se posebno (članak 3.3).

| Faza | Kernel na GPU-u | Težina |
|---|---|---|
| izvor | po uzorku Gaussovog izvora (težine već računa CPU jednom) | lako |
| advekcija SL / MacCormack | po ćeliji/stranici; čita iz starog bafera, piše u novi ("ping-pong") | srednje |
| preskakanje praznih ćelija, `restoreTotal` | maska + **redukcija** (suma na GPU-u) | teže |
| sile, vorticity | po ćeliji, 3 kernela za vorticity | lako |
| granice, divergencija, projekcija | po stranici/ćeliji | lako |
| pritisak Jacobi | 1 kernel po iteraciji, ping-pong, K = 80 pokretanja | lako |
| pritisak crveno-crni | 2 kernela po iteraciji (crvene, pa crne), u mjestu | srednje |
| srednja vrijednost p, dijagnostika | redukcije (suma, max) | srednje |

Isti CLI: `fluid_serial --impl gpu --wg 8x8x4`; benchmark skripta i `analyze.py` već znaju za `gpu`.
`fluid_app --impl gpu` radi bez izmjena prikaza (frame se kopira nazad, ~1 MB, < 1 ms).

### Tehnologija: odluka koju tim treba donijeti

| | CUDA | OpenCL |
|---|---|---|
| radi na | samo NVIDIA (RTX 3060 kod kolege) | NVIDIA, Intel UHD 630 (i5-9500), AMD — **svi članovi mogu testirati** |
| jezik kernela | C++ (`__global__`), najlakše | C (string ili `.cl` fajl), više koda na CPU strani (platforma, kontekst, red, baferi) |
| alati | Nsight Compute/Systems (odlični) | slabiji; tajminzi preko event-a |
| literatura | članci/primjeri u `docs` (Harris, cfd3d) | cfd3d ima OpenCL backend |

**Prvo provjeriti specifikaciju (poglavlje o GPU implementaciji): ako propisuje tehnologiju, nju koristimo.**
Ako ne propisuje: OpenCL ako svi treba da razvijaju i testiraju na svom računaru; CUDA ako GPU radi uglavnom
jedna osoba na RTX 3060 (jednostavniji kod i bolji alati).

Tačnost (H1): GPU neće biti bit-identičan (drugi redoslijed sabiranja u redukcijama, FMA). Za poređenje isključiti
FMA (`--fmad=false` u CUDA, bez `-cl-mad-enable` u OpenCL) i dokumentovati rel. L2 prema serijskoj (prag 1e-6 u
`analyze.py` možda treba za GPU opravdano povećati).

### Plan i vrijeme

| # | Šta | Vrijeme (1 osoba) |
|---|---|---|
| G0 | infrastruktura: CMake opcija, izbor uređaja, baferi, `--impl gpu`, `--wg`, mjerenje vremena po fazi i prenosa | 2–3 dana |
| G1 | lagani kerneli: granice, divergencija, projekcija, sile, izvor | 2 dana |
| G2 | pritisak: Jacobi, pa crveno-crni; srednja vrijednost (redukcija) | 2–3 dana |
| G3 | advekcija SL + MacCormack, vorticity | 3 dana |
| G4 | preskakanje praznih ćelija, `restoreTotal`, dijagnostika (redukcije) | 2 dana |
| G5 | E1 poređenje sa serijskom, debug, `ctest` testovi za GPU | 3–4 dana |
| G6 | mjerenja E1/E2/E4/E5 (work-grupe) + prenos; H4 (GPU vs najbolji OpenMP) | 2 dana |

Ukupno **~3–4 sedmice za jednu osobu**, ili **~2 sedmice** kad se G1–G4 podijele na 2–3 osobe poslije G0.
Kompleksnost: **visoka** (OpenMP je bio srednja): novi programski model, ručno upravljanje memorijom,
redukcije i otklanjanje grešaka bez debuggera kakav imamo na CPU-u.
Očekivani rezultat (članak 3.3): RTX 3060 Laptop (~340 GB/s) prema Ryzenu (~40–50 GB/s) → GPU **~5–8×** brži od najbolje
OpenMP verzije za N = 128, manje za N = 32 (premalo posla, pokretanje kernela košta).
