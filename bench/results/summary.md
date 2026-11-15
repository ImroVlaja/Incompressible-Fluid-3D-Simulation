# Pregled mjerenja

Generisano 2026-11-15 20:32 skriptom `analysis/analyze.py`. Vrijednosti su medijane ponavljanja; raspon je min–max. Vrijeme koraka obuhvata faze 0–6 (dijagnostika i izvoz nisu uključeni).

## Mašina IMRANLAPTOP

- CPU: AMD Ryzen 5 5600H with Radeon Graphics (6 jezgara / 12 niti), RAM 31.4 GB
- GPU: AMD Radeon(TM) Graphics | NVIDIA GeForce RTX 3060 Laptop GPU
- OS: Windows 10.0.26200
- Kompajler: MSVC 194435226, flagovi `/DWIN32 /D_WINDOWS /EHsc /O2 /Ob2 /DNDEBUG`, build Release
- Commit(i): f852c7b28253 (izmijenjeno radno stablo)
- Fajlovi: IMRANLAPTOP/2026-11-15_2.csv
- Implementacije u podacima: serijska

### Vrijeme po koraku

| scenarij | N | koraci | implementacija | ponavljanja | ms/korak (medijana) | min | max | Mćelija/s |
|---|---|---|---|---|---|---|---|---|
| S1 | 32 | 800 | serijska | 5 | 40.044 | 40.025 | 40.124 | 0.818 |
| S1 | 64 | 800 | serijska | 5 | 309.529 | 298.163 | 319.688 | 0.847 |
| S2 | 32 | 800 | serijska | 5 | 28.457 | 28.304 | 28.506 | 1.151 |
| S2 | 64 | 800 | serijska | 5 | 214.282 | 213.081 | 215.228 | 1.223 |
| S3 | 32 | 800 | serijska | 5 | 49.510 | 49.486 | 49.578 | 0.662 |
| S3 | 64 | 800 | serijska | 5 | 346.483 | 346.247 | 348.017 | 0.757 |


### E2: udio faza u vremenu koraka [%]

| scenarij | N | implementacija | Izvor % | Advekcija % | Sile % | Granice % | Divergencija % | Pritisak % | Projekcija % |
|---|---|---|---|---|---|---|---|---|---|
| S1 | 32 | serijska | 0.0 | 48.1 | 5.1 | 0.4 | 0.2 | 45.0 | 1.1 |
| S1 | 64 | serijska | 0.0 | 43.8 | 5.7 | 0.5 | 0.3 | 48.7 | 1.2 |
| S2 | 32 | serijska | 0.0 | 64.0 | 6.8 | 0.4 | 0.4 | 27.4 | 1.0 |
| S2 | 64 | serijska | 0.0 | 59.2 | 7.4 | 0.4 | 0.4 | 31.4 | 1.1 |
| S3 | 32 | serijska | 0.0 | 58.0 | 4.2 | 0.3 | 0.2 | 36.4 | 0.9 |
| S3 | 64 | serijska | 0.0 | 52.3 | 4.8 | 0.4 | 0.2 | 41.2 | 1.0 |


### E1: razlika prema serijskoj verziji

_čeka OpenMP/GPU verziju: dumpovi postoje samo za serijsku verziju._


### E3: ubrzanje OpenMP verzije

_čeka OpenMP verziju._


### Hipoteze

| Hipoteza | Status | Na čemu se vidi |
|---|---|---|
| H1 | čeka OpenMP/GPU verziju | E1 poredi OpenMP i GPU polja sa serijskim; za sada postoji samo serijska verzija. |
| H2 | nije podržana | serijska N=64³: pritisak 48.7 % (grafik E2_udio_faza_S1.png). |
| H3 | čeka OpenMP verziju | E3 traži OpenMP mjerenja za 1, 2, 4, … niti. |
| H4 | čeka OpenMP/GPU verziju | E4 poredi GPU sa najboljom OpenMP konfiguracijom za N = 32…128. |


### Grafike

![E2_udio_faza_S1](plots/IMRANLAPTOP/E2_udio_faza_S1.png)

![E2_udio_faza_S3](plots/IMRANLAPTOP/E2_udio_faza_S3.png)

![E4_vrijeme_i_propusnost_od_N](plots/IMRANLAPTOP/E4_vrijeme_i_propusnost_od_N.png)

