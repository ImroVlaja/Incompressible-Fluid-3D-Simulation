# Pregled mjerenja

Generisano 2026-12-06 16:11 skriptom `analysis/analyze.py`. Vrijednosti su medijane ponavljanja; raspon je min–max. Vrijeme koraka obuhvata faze 0–6 (dijagnostika i izvoz nisu uključeni).

## Mašina IMRANLAPTOP

- CPU: AMD Ryzen 5 5600H with Radeon Graphics (6 jezgara / 12 niti), RAM 31.4 GB
- GPU: AMD Radeon(TM) Graphics | NVIDIA GeForce RTX 3060 Laptop GPU
- OS: Windows 10.0.26300
- Kompajler: MSVC 194435226, flagovi `/DWIN32 /D_WINDOWS /EHsc /O2 /Ob2 /DNDEBUG`, build Release
- Commit(i): 84e094e4d960 (izmijenjeno radno stablo)
- Fajlovi: IMRANLAPTOP/2026-12-06.csv
- Implementacije u podacima: OpenMP, serijska

### Vrijeme po koraku

| scenarij | N | koraci | implementacija | ponavljanja | ms/korak (medijana) | min | max | Mćelija/s |
|---|---|---|---|---|---|---|---|---|
| S1 | 32 | 200 | OpenMP (6 niti, static) | 5 | 4.411 | 4.369 | 5.311 | 7.428 |
| S1 | 32 | 200 | serijska | 5 | 20.480 | 20.425 | 20.572 | 1.600 |
| S1 | 64 | 200 | OpenMP (1 niti, static) | 6 | 142.012 | 141.241 | 143.559 | 1.846 |
| S1 | 64 | 200 | OpenMP (2 niti, static) | 5 | 76.521 | 75.832 | 78.269 | 3.426 |
| S1 | 64 | 200 | OpenMP (4 niti, static) | 5 | 40.150 | 39.328 | 41.421 | 6.529 |
| S1 | 64 | 200 | OpenMP (6 niti, dynamic) | 5 | 27.704 | 26.559 | 33.884 | 9.462 |
| S1 | 64 | 200 | OpenMP (6 niti, static) | 6 | 36.511 | 28.528 | 39.277 | 7.180 |
| S1 | 64 | 200 | serijska | 6 | 141.675 | 141.178 | 141.980 | 1.850 |
| S1 | 96 | 200 | OpenMP (6 niti, static) | 3 | 87.324 | 86.450 | 87.733 | 10.132 |
| S1 | 96 | 200 | serijska | 3 | 448.971 | 448.757 | 450.894 | 1.971 |
| S1 | 128 | 200 | OpenMP (1 niti, static) | 3 | 1069.440 | 1067.530 | 1070.840 | 1.961 |
| S1 | 128 | 200 | OpenMP (2 niti, static) | 3 | 553.388 | 552.619 | 554.514 | 3.790 |
| S1 | 128 | 200 | OpenMP (4 niti, static) | 3 | 294.544 | 294.476 | 295.708 | 7.120 |
| S1 | 128 | 200 | OpenMP (6 niti, dynamic) | 3 | 222.883 | 222.380 | 224.347 | 9.409 |
| S1 | 128 | 200 | OpenMP (6 niti, static) | 3 | 238.007 | 236.859 | 238.219 | 8.811 |
| S1 | 128 | 200 | serijska | 3 | 1066.570 | 1065.570 | 1067.190 | 1.966 |
| S2 | 64 | 200 | OpenMP (1 niti, static) | 1 | 140.892 | 140.892 | 140.892 | 1.861 |
| S2 | 64 | 200 | OpenMP (6 niti, dynamic) | 5 | 26.596 | 26.257 | 28.447 | 9.856 |
| S2 | 64 | 200 | OpenMP (6 niti, static) | 6 | 29.576 | 28.839 | 30.394 | 8.863 |
| S2 | 64 | 200 | serijska | 1 | 140.761 | 140.761 | 140.761 | 1.862 |
| S2 | 128 | 200 | OpenMP (6 niti, dynamic) | 3 | 222.193 | 221.077 | 251.800 | 9.438 |
| S2 | 128 | 200 | OpenMP (6 niti, static) | 3 | 260.362 | 246.003 | 263.885 | 8.055 |
| S3 | 64 | 200 | OpenMP (6 niti, static) | 5 | 35.682 | 35.415 | 36.386 | 7.347 |
| S3 | 64 | 200 | serijska | 5 | 164.196 | 163.788 | 164.393 | 1.597 |
| S3 | 128 | 200 | OpenMP (6 niti, static) | 3 | 269.245 | 266.562 | 270.148 | 7.789 |
| S3 | 128 | 200 | serijska | 3 | 1183.170 | 1182.370 | 1183.930 | 1.772 |


### E2: udio faza u vremenu koraka [%]

| scenarij | N | implementacija | Izvor % | Advekcija % | Sile % | Granice % | Divergencija % | Pritisak % | Projekcija % |
|---|---|---|---|---|---|---|---|---|---|
| S1 | 32 | OpenMP (6 niti, static) | 0.0 | 73.1 | 9.4 | 0.6 | 0.6 | 14.7 | 1.6 |
| S1 | 32 | serijska | 0.0 | 69.0 | 10.3 | 0.6 | 0.6 | 17.7 | 1.7 |
| S1 | 64 | OpenMP (1 niti, static) | 0.0 | 64.0 | 12.2 | 0.8 | 0.8 | 20.1 | 2.1 |
| S1 | 64 | OpenMP (2 niti, static) | 0.0 | 66.7 | 11.4 | 0.7 | 0.7 | 18.5 | 2.0 |
| S1 | 64 | OpenMP (4 niti, static) | 0.0 | 66.6 | 11.5 | 0.7 | 0.7 | 18.6 | 1.9 |
| S1 | 64 | OpenMP (6 niti, dynamic) | 0.0 | 63.6 | 12.2 | 0.8 | 0.8 | 20.5 | 2.1 |
| S1 | 64 | OpenMP (6 niti, static) | 0.0 | 61.6 | 12.4 | 1.0 | 0.7 | 21.8 | 2.3 |
| S1 | 64 | serijska | 0.0 | 64.1 | 12.2 | 0.8 | 0.8 | 20.1 | 2.1 |
| S1 | 96 | OpenMP (6 niti, static) | 0.0 | 64.0 | 12.0 | 0.8 | 0.8 | 20.1 | 2.2 |
| S1 | 96 | serijska | 0.0 | 62.3 | 12.9 | 0.8 | 0.8 | 21.0 | 2.2 |
| S1 | 128 | OpenMP (1 niti, static) | 0.0 | 61.3 | 13.0 | 0.8 | 0.8 | 21.8 | 2.2 |
| S1 | 128 | OpenMP (2 niti, static) | 0.0 | 63.1 | 12.4 | 0.8 | 0.8 | 20.8 | 2.1 |
| S1 | 128 | OpenMP (4 niti, static) | 0.0 | 60.6 | 11.9 | 0.7 | 0.8 | 23.8 | 2.1 |
| S1 | 128 | OpenMP (6 niti, dynamic) | 0.0 | 53.5 | 11.8 | 0.7 | 0.9 | 31.3 | 1.9 |
| S1 | 128 | OpenMP (6 niti, static) | 0.0 | 56.0 | 11.2 | 0.7 | 0.9 | 29.4 | 1.8 |
| S1 | 128 | serijska | 0.0 | 61.6 | 12.9 | 0.8 | 0.8 | 21.7 | 2.2 |
| S2 | 64 | OpenMP (1 niti, static) | 0.0 | 63.8 | 12.4 | 0.8 | 0.8 | 20.1 | 2.1 |
| S2 | 64 | OpenMP (6 niti, dynamic) | 0.0 | 63.9 | 12.3 | 0.8 | 0.8 | 20.2 | 2.1 |
| S2 | 64 | OpenMP (6 niti, static) | 0.0 | 67.4 | 10.8 | 0.7 | 0.7 | 18.3 | 2.0 |
| S2 | 64 | serijska | 0.0 | 63.8 | 12.3 | 0.8 | 0.8 | 20.1 | 2.1 |
| S2 | 128 | OpenMP (6 niti, dynamic) | 0.0 | 53.1 | 12.3 | 0.7 | 0.9 | 31.0 | 1.9 |
| S2 | 128 | OpenMP (6 niti, static) | 0.0 | 53.9 | 11.5 | 0.8 | 0.9 | 30.9 | 2.0 |
| S3 | 64 | OpenMP (6 niti, static) | 0.0 | 73.8 | 9.0 | 0.6 | 0.6 | 14.6 | 1.5 |
| S3 | 64 | serijska | 0.0 | 68.9 | 10.6 | 0.7 | 0.7 | 17.3 | 1.8 |
| S3 | 128 | OpenMP (6 niti, static) | 0.0 | 61.1 | 10.1 | 0.6 | 0.8 | 25.8 | 1.6 |
| S3 | 128 | serijska | 0.0 | 64.9 | 11.7 | 0.7 | 0.8 | 19.9 | 2.0 |


### E1: razlika prema serijskoj verziji

| scenarij | N | korak | impl | niti | polje | max_aps | rel_L2 |
|---|---|---|---|---|---|---|---|
| S1 | 64 | 1 | omp | 1 | u | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 1 | omp | 1 | v | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 1 | omp | 1 | w | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 1 | omp | 1 | p | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 1 | omp | 1 | c | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 1 | omp | 1 | theta | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 1 | omp | 6 | u | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 1 | omp | 6 | v | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 1 | omp | 6 | w | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 1 | omp | 6 | p | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 1 | omp | 6 | c | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 1 | omp | 6 | theta | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 10 | omp | 1 | u | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 10 | omp | 1 | v | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 10 | omp | 1 | w | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 10 | omp | 1 | p | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 10 | omp | 1 | c | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 10 | omp | 1 | theta | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 10 | omp | 6 | u | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 10 | omp | 6 | v | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 10 | omp | 6 | w | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 10 | omp | 6 | p | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 10 | omp | 6 | c | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 10 | omp | 6 | theta | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 200 | omp | 1 | u | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 200 | omp | 1 | v | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 200 | omp | 1 | w | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 200 | omp | 1 | p | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 200 | omp | 1 | c | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 200 | omp | 1 | theta | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 200 | omp | 6 | u | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 200 | omp | 6 | v | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 200 | omp | 6 | w | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 200 | omp | 6 | p | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 200 | omp | 6 | c | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 200 | omp | 6 | theta | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 1 | omp | 1 | u | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 1 | omp | 1 | v | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 1 | omp | 1 | w | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 1 | omp | 1 | p | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 1 | omp | 1 | c | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 1 | omp | 1 | theta | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 1 | omp | 6 | u | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 1 | omp | 6 | v | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 1 | omp | 6 | w | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 1 | omp | 6 | p | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 1 | omp | 6 | c | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 1 | omp | 6 | theta | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 10 | omp | 1 | u | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 10 | omp | 1 | v | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 10 | omp | 1 | w | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 10 | omp | 1 | p | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 10 | omp | 1 | c | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 10 | omp | 1 | theta | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 10 | omp | 6 | u | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 10 | omp | 6 | v | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 10 | omp | 6 | w | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 10 | omp | 6 | p | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 10 | omp | 6 | c | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 10 | omp | 6 | theta | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 200 | omp | 1 | u | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 200 | omp | 1 | v | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 200 | omp | 1 | w | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 200 | omp | 1 | p | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 200 | omp | 1 | c | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 200 | omp | 1 | theta | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 200 | omp | 6 | u | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 200 | omp | 6 | v | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 200 | omp | 6 | w | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 200 | omp | 6 | p | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 200 | omp | 6 | c | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 200 | omp | 6 | theta | 0.00e+00 | 0.00e+00 |


### E3: ubrzanje OpenMP verzije

| N | niti | ubrzanje | ubrzanje_min | ubrzanje_max | efikasnost |
|---|---|---|---|---|---|
| 64 | 1 | 1.00 | 0.99 | 1.00 | 1.00 |
| 64 | 2 | 1.85 | 1.81 | 1.87 | 0.93 |
| 64 | 4 | 3.53 | 3.42 | 3.60 | 0.88 |
| 64 | 6 | 3.88 | 3.61 | 4.97 | 0.65 |
| 128 | 1 | 1.00 | 1.00 | 1.00 | 1.00 |
| 128 | 2 | 1.93 | 1.92 | 1.93 | 0.96 |
| 128 | 4 | 3.62 | 3.61 | 3.62 | 0.91 |
| 128 | 6 | 4.48 | 4.48 | 4.50 | 0.75 |


### Hipoteze

| Hipoteza | Status | Na čemu se vidi |
|---|---|---|
| H1 | djelimično (čeka GPU verziju) | OpenMP: najveća relativna L2 razlika 0.00e+00 (prag 1e-06); čeka GPU verziju, korak 200. |
| H2 | nije podržana | serijska N=64³: pritisak 20.1 %, serijska N=128³: pritisak 21.7 %, OpenMP N=64³: pritisak 20.5 %, OpenMP N=128³: pritisak 31.3 % (grafik E2_udio_faza_S1.png). |
| H3 | podržana | N=64³: 6 niti → ubrzanje 3.88, efikasnost 0.65; N=128³: 6 niti → ubrzanje 4.48, efikasnost 0.75 (kriterij: ubrzanje > 1 i efikasnost < 0,9; grafik E3_ubrzanje_efikasnost.png). |
| H4 | čeka GPU verziju | E4 poredi GPU sa najboljom OpenMP konfiguracijom za N = 32…128. |


### Grafike

![E2_udio_faza_S1](plots/IMRANLAPTOP/E2_udio_faza_S1.png)

![E2_udio_faza_S3](plots/IMRANLAPTOP/E2_udio_faza_S3.png)

![E4_vrijeme_i_propusnost_od_N](plots/IMRANLAPTOP/E4_vrijeme_i_propusnost_od_N.png)

![E3_ubrzanje_efikasnost](plots/IMRANLAPTOP/E3_ubrzanje_efikasnost.png)

![E5_openmp_raspored](plots/IMRANLAPTOP/E5_openmp_raspored.png)

