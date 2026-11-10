# Pregled mjerenja

Generisano 2026-11-10 11:27 skriptom `analysis/analyze.py`. Vrijednosti su medijane ponavljanja; raspon je min–max. Vrijeme koraka obuhvata faze 0–6 (dijagnostika i izvoz nisu uključeni).

## Mašina IMRANLAPTOP

- CPU: AMD Ryzen 5 5600H with Radeon Graphics (6 jezgara / 12 niti), RAM 31.4 GB
- GPU: AMD Radeon(TM) Graphics | NVIDIA GeForce RTX 3060 Laptop GPU
- OS: Windows 10.0.26200
- Kompajler: MSVC 194435226, flagovi `/DWIN32 /D_WINDOWS /EHsc /O2 /Ob2 /DNDEBUG`, build Release
- Commit(i): 4f964e32073d (izmijenjeno radno stablo)
- Fajlovi: IMRANLAPTOP/2026-11-10.csv
- Implementacije u podacima: serijska

### Vrijeme po koraku

| scenarij | N | koraci | implementacija | ponavljanja | ms/korak (medijana) | min | max | Mćelija/s |
|---|---|---|---|---|---|---|---|---|
| S1 | 32 | 200 | serijska | 5 | 30.257 | 30.105 | 30.527 | 1.083 |
| S1 | 64 | 200 | serijska | 6 | 241.204 | 240.531 | 248.664 | 1.087 |
| S1 | 96 | 200 | serijska | 5 | 813.328 | 812.220 | 813.721 | 1.088 |
| S2 | 32 | 200 | serijska | 5 | 30.094 | 30.073 | 30.285 | 1.089 |
| S2 | 64 | 200 | serijska | 6 | 239.712 | 239.533 | 243.521 | 1.094 |
| S2 | 96 | 200 | serijska | 5 | 809.416 | 807.318 | 812.833 | 1.093 |
| S3 | 32 | 200 | serijska | 5 | 33.242 | 33.182 | 33.380 | 0.986 |
| S3 | 64 | 200 | serijska | 5 | 264.584 | 264.340 | 265.296 | 0.991 |
| S3 | 96 | 200 | serijska | 5 | 891.993 | 890.838 | 894.362 | 0.992 |


### E2: udio faza u vremenu koraka [%]

| scenarij | N | implementacija | Izvor % | Advekcija % | Sile % | Granice % | Divergencija % | Pritisak % | Projekcija % |
|---|---|---|---|---|---|---|---|---|---|
| S1 | 32 | serijska | 0.0 | 37.9 | 0.3 | 0.5 | 0.2 | 59.9 | 1.1 |
| S1 | 64 | serijska | 0.0 | 38.3 | 0.2 | 0.5 | 0.2 | 59.5 | 1.1 |
| S1 | 96 | serijska | 0.0 | 38.5 | 0.2 | 0.5 | 0.2 | 59.4 | 1.1 |
| S2 | 32 | serijska | 0.0 | 37.8 | 0.3 | 0.5 | 0.2 | 60.0 | 1.2 |
| S2 | 64 | serijska | 0.0 | 38.3 | 0.2 | 0.5 | 0.2 | 59.6 | 1.2 |
| S2 | 96 | serijska | 0.0 | 38.3 | 0.2 | 0.5 | 0.2 | 59.5 | 1.1 |
| S3 | 32 | serijska | 0.0 | 43.6 | 0.3 | 0.5 | 0.2 | 54.4 | 1.0 |
| S3 | 64 | serijska | 0.0 | 43.9 | 0.3 | 0.5 | 0.2 | 54.2 | 1.0 |
| S3 | 96 | serijska | 0.0 | 44.0 | 0.3 | 0.5 | 0.2 | 54.1 | 1.0 |


### E1: razlika prema serijskoj verziji

_čeka OpenMP/GPU verziju: dumpovi postoje samo za serijsku verziju._


### E3: ubrzanje OpenMP verzije

_čeka OpenMP verziju._


### Hipoteze

| Hipoteza | Status | Na čemu se vidi |
|---|---|---|
| H1 | čeka OpenMP/GPU verziju | E1 poredi OpenMP i GPU polja sa serijskim; za sada postoji samo serijska verzija. |
| H2 | podržana za serijsku verziju; OpenMP i GPU čeka | serijska N=64³: pritisak 59.5 % (grafik E2_udio_faza_S1.png). |
| H3 | čeka OpenMP verziju | E3 traži OpenMP mjerenja za 1, 2, 4, … niti. |
| H4 | čeka OpenMP/GPU verziju | E4 poredi GPU sa najboljom OpenMP konfiguracijom za N = 32…128. |


### Grafike

![E2_udio_faza_S1](plots/IMRANLAPTOP/E2_udio_faza_S1.png)

![E2_udio_faza_S3](plots/IMRANLAPTOP/E2_udio_faza_S3.png)

![E4_vrijeme_i_propusnost_od_N](plots/IMRANLAPTOP/E4_vrijeme_i_propusnost_od_N.png)

