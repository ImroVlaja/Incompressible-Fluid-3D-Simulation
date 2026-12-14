# Pregled mjerenja

Generisano 2026-12-14 00:38 skriptom `analysis/analyze.py`. Vrijednosti su medijane ponavljanja; raspon je min–max. Vrijeme koraka obuhvata faze 0–6 (dijagnostika i izvoz nisu uključeni).

## Mašina IMRANLAPTOP

- CPU: AMD Ryzen 5 5600H with Radeon Graphics (6 jezgara / 12 niti), RAM 31.4 GB
- GPU: AMD Radeon(TM) Graphics | NVIDIA GeForce RTX 3060 Laptop GPU
- OS: Windows 10.0.26300
- Kompajler: MSVC 194435226, flagovi `/DWIN32 /D_WINDOWS /EHsc /O2 /Ob2 /DNDEBUG`, build Release
- Commit(i): 3b125cd23810 (izmijenjeno radno stablo)
- Fajlovi: IMRANLAPTOP/2026-12-13.csv
- Implementacije u podacima: OpenMP, serijska

### Vrijeme po koraku

| scenarij | N | koraci | implementacija | ponavljanja | ms/korak (medijana) | min | max | Mćelija/s |
|---|---|---|---|---|---|---|---|---|
| S1 | 32 | 1000 | OpenMP (12 niti, dynamic) | 10 | 4.299 | 4.135 | 4.752 | 7.622 |
| S1 | 32 | 1000 | OpenMP (12 niti, static) | 10 | 4.387 | 4.261 | 4.520 | 7.469 |
| S1 | 32 | 1000 | OpenMP (6 niti, dynamic) | 10 | 4.804 | 4.735 | 4.920 | 6.822 |
| S1 | 32 | 1000 | OpenMP (6 niti, static) | 10 | 5.103 | 4.975 | 5.182 | 6.421 |
| S1 | 32 | 1000 | serijska | 10 | 24.309 | 24.283 | 24.351 | 1.348 |
| S1 | 64 | 200 | OpenMP (1 niti, static) | 10 | 147.010 | 146.393 | 148.505 | 1.783 |
| S1 | 64 | 200 | OpenMP (12 niti, dynamic) | 10 | 29.078 | 27.828 | 29.480 | 9.015 |
| S1 | 64 | 200 | OpenMP (12 niti, static) | 10 | 31.132 | 29.571 | 31.954 | 8.421 |
| S1 | 64 | 200 | OpenMP (2 niti, static) | 10 | 78.983 | 78.611 | 79.596 | 3.319 |
| S1 | 64 | 200 | OpenMP (4 niti, static) | 10 | 41.139 | 40.867 | 41.669 | 6.372 |
| S1 | 64 | 200 | OpenMP (6 niti, dynamic) | 10 | 27.331 | 26.641 | 27.581 | 9.592 |
| S1 | 64 | 200 | OpenMP (6 niti, static) | 10 | 31.128 | 30.341 | 32.334 | 8.421 |
| S1 | 64 | 200 | OpenMP (8 niti, static) | 10 | 33.719 | 32.301 | 33.951 | 7.774 |
| S1 | 64 | 200 | serijska | 10 | 146.834 | 146.411 | 147.902 | 1.785 |
| S1 | 96 | 200 | OpenMP (12 niti, dynamic) | 10 | 77.707 | 75.684 | 95.623 | 11.385 |
| S1 | 96 | 200 | OpenMP (12 niti, static) | 10 | 82.643 | 79.693 | 83.561 | 10.705 |
| S1 | 96 | 200 | OpenMP (6 niti, dynamic) | 10 | 84.254 | 83.316 | 86.191 | 10.501 |
| S1 | 96 | 200 | OpenMP (6 niti, static) | 10 | 92.654 | 90.691 | 98.491 | 9.549 |
| S1 | 96 | 200 | serijska | 10 | 468.260 | 466.316 | 472.474 | 1.889 |
| S1 | 128 | 200 | OpenMP (1 niti, static) | 10 | 1106.315 | 1104.120 | 1115.100 | 1.896 |
| S1 | 128 | 200 | OpenMP (12 niti, dynamic) | 10 | 209.458 | 204.473 | 215.243 | 10.012 |
| S1 | 128 | 200 | OpenMP (12 niti, static) | 10 | 217.031 | 215.599 | 223.502 | 9.663 |
| S1 | 128 | 200 | OpenMP (2 niti, static) | 10 | 572.644 | 570.990 | 575.310 | 3.662 |
| S1 | 128 | 200 | OpenMP (4 niti, static) | 10 | 301.240 | 298.882 | 310.921 | 6.962 |
| S1 | 128 | 200 | OpenMP (6 niti, dynamic) | 10 | 224.674 | 222.491 | 232.286 | 9.334 |
| S1 | 128 | 200 | OpenMP (6 niti, static) | 10 | 239.848 | 239.008 | 245.199 | 8.744 |
| S1 | 128 | 200 | OpenMP (8 niti, static) | 10 | 259.433 | 257.473 | 263.580 | 8.084 |
| S1 | 128 | 200 | serijska | 10 | 1108.635 | 1102.040 | 1120.750 | 1.892 |
| S2 | 64 | 200 | OpenMP (12 niti, dynamic) | 10 | 28.570 | 26.937 | 29.749 | 9.176 |
| S2 | 64 | 200 | OpenMP (12 niti, static) | 10 | 31.157 | 30.246 | 32.791 | 8.414 |
| S2 | 64 | 200 | OpenMP (6 niti, dynamic) | 10 | 27.518 | 26.895 | 29.244 | 9.526 |
| S2 | 64 | 200 | OpenMP (6 niti, static) | 10 | 31.370 | 30.571 | 32.424 | 8.356 |
| S2 | 128 | 200 | OpenMP (12 niti, dynamic) | 10 | 209.876 | 206.022 | 213.713 | 9.992 |
| S2 | 128 | 200 | OpenMP (12 niti, static) | 10 | 218.196 | 215.275 | 222.563 | 9.611 |
| S2 | 128 | 200 | OpenMP (6 niti, dynamic) | 10 | 223.471 | 221.152 | 226.664 | 9.385 |
| S2 | 128 | 200 | OpenMP (6 niti, static) | 10 | 239.975 | 238.004 | 245.855 | 8.739 |
| S3 | 64 | 200 | OpenMP (12 niti, static) | 10 | 35.892 | 35.526 | 37.050 | 7.304 |
| S3 | 64 | 200 | OpenMP (6 niti, static) | 10 | 37.791 | 37.302 | 39.296 | 6.937 |
| S3 | 64 | 200 | serijska | 10 | 169.421 | 168.875 | 170.507 | 1.547 |
| S3 | 128 | 200 | OpenMP (12 niti, static) | 10 | 246.334 | 241.432 | 255.778 | 8.513 |
| S3 | 128 | 200 | OpenMP (6 niti, static) | 10 | 272.517 | 270.631 | 275.331 | 7.696 |
| S3 | 128 | 200 | serijska | 10 | 1215.945 | 1211.550 | 1220.640 | 1.725 |


### Najbolja OpenMP konfiguracija po N (S1; koristi je E2, E4 i H4)

| N | niti | raspored | ms/korak (medijana) | min | max |
|---|---|---|---|---|---|
| 32 | 12 | dynamic | 4.299 | 4.135 | 4.752 |
| 64 | 6 | dynamic | 27.331 | 26.641 | 27.581 |
| 96 | 12 | dynamic | 77.707 | 75.684 | 95.623 |
| 128 | 12 | dynamic | 209.458 | 204.473 | 215.243 |


### E2: udio faza u vremenu koraka [%]

| scenarij | N | implementacija | Izvor % | Advekcija % | Sile % | Granice % | Divergencija % | Pritisak % | Projekcija % |
|---|---|---|---|---|---|---|---|---|---|
| S1 | 32 | OpenMP (12 niti, dynamic) | 0.3 | 62.5 | 9.1 | 0.9 | 0.4 | 25.8 | 1.1 |
| S1 | 32 | OpenMP (12 niti, static) | 0.1 | 64.8 | 9.5 | 0.9 | 0.4 | 23.4 | 0.8 |
| S1 | 32 | OpenMP (6 niti, dynamic) | 0.1 | 73.2 | 8.1 | 0.5 | 0.2 | 17.3 | 0.7 |
| S1 | 32 | OpenMP (6 niti, static) | 0.0 | 73.4 | 8.3 | 0.5 | 0.2 | 16.9 | 0.7 |
| S1 | 32 | serijska | 0.0 | 75.0 | 7.9 | 0.5 | 0.1 | 15.9 | 0.6 |
| S1 | 64 | OpenMP (1 niti, static) | 0.0 | 65.8 | 11.0 | 0.7 | 0.2 | 21.5 | 0.8 |
| S1 | 64 | OpenMP (12 niti, dynamic) | 0.5 | 51.7 | 11.7 | 1.0 | 0.5 | 33.3 | 1.3 |
| S1 | 64 | OpenMP (12 niti, static) | 0.1 | 55.6 | 11.7 | 0.9 | 0.5 | 30.1 | 0.9 |
| S1 | 64 | OpenMP (2 niti, static) | 0.0 | 68.6 | 10.4 | 0.6 | 0.2 | 19.4 | 0.7 |
| S1 | 64 | OpenMP (4 niti, static) | 0.0 | 68.6 | 10.4 | 0.6 | 0.2 | 19.4 | 0.7 |
| S1 | 64 | OpenMP (6 niti, dynamic) | 0.0 | 65.1 | 11.3 | 0.7 | 0.3 | 21.8 | 0.8 |
| S1 | 64 | OpenMP (6 niti, static) | 0.0 | 67.4 | 10.5 | 0.6 | 0.2 | 20.4 | 0.8 |
| S1 | 64 | OpenMP (8 niti, static) | 0.0 | 61.1 | 11.5 | 0.8 | 0.3 | 25.2 | 1.0 |
| S1 | 64 | serijska | 0.0 | 65.9 | 11.0 | 0.7 | 0.2 | 21.5 | 0.8 |
| S1 | 96 | OpenMP (12 niti, dynamic) | 0.1 | 53.2 | 13.0 | 0.9 | 1.1 | 30.2 | 1.5 |
| S1 | 96 | OpenMP (12 niti, static) | 0.1 | 56.3 | 12.5 | 0.9 | 1.0 | 27.8 | 1.4 |
| S1 | 96 | OpenMP (6 niti, dynamic) | 0.0 | 61.5 | 12.5 | 0.7 | 0.8 | 23.3 | 1.2 |
| S1 | 96 | OpenMP (6 niti, static) | 0.0 | 64.4 | 11.4 | 0.6 | 0.8 | 21.7 | 1.1 |
| S1 | 96 | serijska | 0.0 | 63.4 | 11.6 | 0.7 | 0.2 | 23.2 | 0.9 |
| S1 | 128 | OpenMP (1 niti, static) | 0.0 | 62.8 | 11.6 | 0.7 | 0.2 | 23.8 | 0.8 |
| S1 | 128 | OpenMP (12 niti, dynamic) | 0.1 | 45.4 | 11.8 | 0.8 | 1.1 | 39.5 | 1.4 |
| S1 | 128 | OpenMP (12 niti, static) | 0.1 | 47.9 | 11.5 | 0.8 | 1.0 | 37.4 | 1.3 |
| S1 | 128 | OpenMP (2 niti, static) | 0.0 | 64.5 | 11.4 | 0.6 | 0.3 | 22.2 | 0.9 |
| S1 | 128 | OpenMP (4 niti, static) | 0.0 | 63.0 | 11.3 | 0.6 | 0.6 | 23.4 | 1.0 |
| S1 | 128 | OpenMP (6 niti, dynamic) | 0.0 | 54.9 | 11.7 | 0.6 | 0.9 | 30.8 | 1.2 |
| S1 | 128 | OpenMP (6 niti, static) | 0.0 | 56.9 | 11.1 | 0.6 | 0.8 | 29.4 | 1.1 |
| S1 | 128 | OpenMP (8 niti, static) | 0.0 | 53.0 | 12.4 | 0.8 | 0.8 | 31.7 | 1.3 |
| S1 | 128 | serijska | 0.0 | 62.6 | 11.7 | 0.7 | 0.2 | 23.9 | 0.8 |
| S2 | 64 | OpenMP (12 niti, dynamic) | 0.3 | 52.1 | 11.6 | 0.9 | 0.5 | 33.5 | 1.1 |
| S2 | 64 | OpenMP (12 niti, static) | 0.3 | 56.5 | 11.5 | 1.0 | 0.5 | 29.3 | 1.0 |
| S2 | 64 | OpenMP (6 niti, dynamic) | 0.0 | 64.6 | 11.3 | 0.7 | 0.3 | 22.3 | 0.8 |
| S2 | 64 | OpenMP (6 niti, static) | 0.0 | 67.3 | 10.5 | 0.7 | 0.3 | 20.5 | 0.8 |
| S2 | 128 | OpenMP (12 niti, dynamic) | 0.2 | 45.1 | 11.7 | 0.8 | 1.0 | 39.9 | 1.4 |
| S2 | 128 | OpenMP (12 niti, static) | 0.1 | 47.7 | 11.5 | 0.8 | 1.0 | 37.6 | 1.3 |
| S2 | 128 | OpenMP (6 niti, dynamic) | 0.0 | 55.1 | 11.6 | 0.6 | 0.9 | 30.6 | 1.2 |
| S2 | 128 | OpenMP (6 niti, static) | 0.0 | 56.9 | 11.0 | 0.6 | 0.8 | 29.5 | 1.1 |
| S3 | 64 | OpenMP (12 niti, static) | 0.1 | 65.2 | 9.4 | 0.8 | 0.3 | 23.5 | 0.7 |
| S3 | 64 | OpenMP (6 niti, static) | 0.0 | 73.4 | 8.8 | 0.5 | 0.2 | 16.4 | 0.6 |
| S3 | 64 | serijska | 0.0 | 70.4 | 9.6 | 0.6 | 0.2 | 18.5 | 0.7 |
| S3 | 128 | OpenMP (12 niti, static) | 0.1 | 52.4 | 10.5 | 0.7 | 0.9 | 34.2 | 1.2 |
| S3 | 128 | OpenMP (6 niti, static) | 0.0 | 62.0 | 10.0 | 0.5 | 0.7 | 25.8 | 1.0 |
| S3 | 128 | serijska | 0.0 | 66.1 | 10.7 | 0.6 | 0.2 | 21.7 | 0.8 |


### E1: razlika prema serijskoj verziji

| scenarij | N | korak | impl | niti | polje | max_aps | rel_L2 |
|---|---|---|---|---|---|---|---|
| S1 | 64 | 1 | omp | 12 | u | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 1 | omp | 12 | v | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 1 | omp | 12 | w | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 1 | omp | 12 | p | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 1 | omp | 12 | c | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 1 | omp | 12 | theta | 0.00e+00 | 0.00e+00 |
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
| S1 | 64 | 10 | omp | 12 | u | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 10 | omp | 12 | v | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 10 | omp | 12 | w | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 10 | omp | 12 | p | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 10 | omp | 12 | c | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 10 | omp | 12 | theta | 0.00e+00 | 0.00e+00 |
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
| S1 | 64 | 200 | omp | 12 | u | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 200 | omp | 12 | v | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 200 | omp | 12 | w | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 200 | omp | 12 | p | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 200 | omp | 12 | c | 0.00e+00 | 0.00e+00 |
| S1 | 64 | 200 | omp | 12 | theta | 0.00e+00 | 0.00e+00 |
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
| S2 | 64 | 1 | omp | 12 | u | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 1 | omp | 12 | v | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 1 | omp | 12 | w | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 1 | omp | 12 | p | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 1 | omp | 12 | c | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 1 | omp | 12 | theta | 0.00e+00 | 0.00e+00 |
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
| S2 | 64 | 10 | omp | 12 | u | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 10 | omp | 12 | v | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 10 | omp | 12 | w | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 10 | omp | 12 | p | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 10 | omp | 12 | c | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 10 | omp | 12 | theta | 0.00e+00 | 0.00e+00 |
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
| S2 | 64 | 200 | omp | 12 | u | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 200 | omp | 12 | v | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 200 | omp | 12 | w | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 200 | omp | 12 | p | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 200 | omp | 12 | c | 0.00e+00 | 0.00e+00 |
| S2 | 64 | 200 | omp | 12 | theta | 0.00e+00 | 0.00e+00 |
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

| N | raspored | niti | ubrzanje | ubrzanje_min | ubrzanje_max | efikasnost |
|---|---|---|---|---|---|---|
| 64 | dynamic | 6 | 5.37 | 5.32 | 5.51 | 0.90 |
| 64 | dynamic | 12 | 5.05 | 4.98 | 5.28 | 0.42 |
| 64 | static | 1 | 1.00 | 0.99 | 1.00 | 1.00 |
| 64 | static | 2 | 1.86 | 1.84 | 1.87 | 0.93 |
| 64 | static | 4 | 3.57 | 3.52 | 3.59 | 0.89 |
| 64 | static | 6 | 4.72 | 4.54 | 4.84 | 0.79 |
| 64 | static | 8 | 4.35 | 4.32 | 4.55 | 0.54 |
| 64 | static | 12 | 4.72 | 4.60 | 4.97 | 0.39 |
| 128 | dynamic | 6 | 4.93 | 4.77 | 4.98 | 0.82 |
| 128 | dynamic | 12 | 5.29 | 5.15 | 5.42 | 0.44 |
| 128 | static | 1 | 1.00 | 0.99 | 1.00 | 1.00 |
| 128 | static | 2 | 1.94 | 1.93 | 1.94 | 0.97 |
| 128 | static | 4 | 3.68 | 3.57 | 3.71 | 0.92 |
| 128 | static | 6 | 4.62 | 4.52 | 4.64 | 0.77 |
| 128 | static | 8 | 4.27 | 4.21 | 4.31 | 0.53 |
| 128 | static | 12 | 5.11 | 4.96 | 5.14 | 0.43 |


### Hipoteze

| Hipoteza | Status | Na čemu se vidi |
|---|---|---|
| H1 | djelimično (čeka GPU verziju) | OpenMP: najveća relativna L2 razlika 0.00e+00 (prag 1e-06); čeka GPU verziju, korak 200. |
| H2 | nije podržana | serijska N=64³: pritisak 21.5 %, serijska N=128³: pritisak 23.9 %, OpenMP N=64³: pritisak 21.8 %, OpenMP N=128³: pritisak 39.5 % (grafik E2_udio_faza_S1.png). |
| H3 | podržana | N=64³: 12 niti → ubrzanje 4.72, efikasnost 0.39; N=128³: 12 niti → ubrzanje 5.11, efikasnost 0.43 (kriterij: ubrzanje > 1 i efikasnost < 0,9; grafik E3_ubrzanje_efikasnost.png). |
| H4 | čeka GPU verziju | E4 poredi GPU sa najboljom OpenMP konfiguracijom za N = 32…128. |


### Grafike

![E2_udio_faza_S1](plots/IMRANLAPTOP/E2_udio_faza_S1.png)

![E2_udio_faza_S3](plots/IMRANLAPTOP/E2_udio_faza_S3.png)

![E4_vrijeme_i_propusnost_od_N](plots/IMRANLAPTOP/E4_vrijeme_i_propusnost_od_N.png)

![E3_ubrzanje_efikasnost](plots/IMRANLAPTOP/E3_ubrzanje_efikasnost.png)

![E5_openmp_raspored](plots/IMRANLAPTOP/E5_openmp_raspored.png)

