# Linkovi za implementaciju

Postojeće implementacije iste ili srodne metode („Stable Fluids“ / MAC mreža). Služe za poređenje strukture koda i rezultata. Kod se **ne preuzima** u naš projekat – mi pišemo vlastitu implementaciju.

## 1. Ključne reference (3D, serijski / paralelni / GPU)

| # | Repozitorij | Jezik / platforma | Zašto je koristan |
|---|---|---|---|
| 1 | [PeterZs/stable-fluids-](https://github.com/PeterZs/stable-fluids-) (fork; original: [Xayah-Hina/stable-fluids](https://github.com/Xayah-Hina/stable-fluids)) | C++, CUDA, CMake | Najbliže našoj specifikaciji: 3D „Stable Fluids“ na MAC mreži, s odvojenim CPU, paralelnim i CUDA backendom. README prati Stamov rad korak po korak (sila → advekcija → difuzija → projekcija), s teorijom uz svaki kernel. Koristi red-black Gauss-Seidel za difuziju i pritisak, što je dobra polazna tačka za paralelizaciju. |
| 2 | [NiallHornFX/StableFluids3D-GL](https://github.com/NiallHornFX/StableFluids3D-GL) | C++, OpenMP, OpenGL | 3D „Stable Fluids“ na CPU-u, zasnovan na radovima Stama i Fedkiwa, sa semi-Lagrangeovom advekcijom, OpenMP-om i prikazom dima ray-marchingom. Repozitorij je arhiviran (samo za čitanje). |
| 3 | [chrismile/cfd3d](https://github.com/chrismile/cfd3d) | C++, OpenMP, MPI, CUDA, OpenCL | 3D rješavač nekompresibilnih Navier-Stokesovih jednačina s četiri paralelna backenda i podesivom veličinom CUDA bloka. **Napomena:** teorijska podloga je Griebel et al., a ne Stam, pa metoda nije identična našoj. Koristi se za poređenje organizacije paralelnog koda i skaliranja, ne za algoritam. |
| 4 | [OlesenJonas/Fluid-Sim](https://github.com/OlesenJonas/Fluid-Sim) | C++, OpenGL compute shaderi | 3D Eulerova simulacija na GPU-u: semi-Lagrangeova advekcija (Euler ili RK4, uz opcionu korekciju greške) i projekcija pomoću Jacobija ili red-black Gauss-Seidela. Koristan za poređenje dva rješavača pritiska. |

## 2. Za učenje i provjeru ispravnosti

| # | Repozitorij | Jezik / platforma | Zašto je koristan |
|---|---|---|---|
| 5 | [tunabrain/incremental-fluids](https://github.com/tunabrain/incremental-fluids) | C++ | Jednodatotečni Eulerovi rješavači na MAC mreži koji prate Bridsonovu knjigu, poredani od najjednostavnijeg do složenijih (bez matrica, bolja advekcija, konjugirani gradijenti, čvrste granice…). Dobar za provjeru serijske implementacije korak po korak. |
| 6 | [cgurps/2DFluidSimulation](https://github.com/cgurps/2DFluidSimulation) | C++, OpenGL 4.3 compute shaderi | 2D, ali dobro dokumentirana GPU implementacija: MacCormack + RK4 advekcija, red-black Jacobi s pakiranjem vrijednosti u teksele i računanje CFL vremenskog koraka redukcijom na GPU-u. |
| 7 | [bassicali/inkbox](https://github.com/bassicali/inkbox) | C++, OpenGL + GLSL, WebGL | Prepis Harrisovog GPU Gems poglavlja (izvor 3.1) u moderni OpenGL i GLSL, uz 2D i 3D verziju. Dobar primjer kako faze algoritma postaju shaderi. |

## 3. Po potrebi

- [CubbyFlow/CubbyFlow](https://github.com/CubbyFlow/CubbyFlow) – veliki simulacijski engine (C++17, OpenMP / TBB, CMake) sa smoke solverom zasnovanim na „Stable Fluids“. Koristan kao referenca za organizaciju koda; prevelik da bi se direktno pratio.
- [EMEEEEMMMM/FluidSimulationRP](https://github.com/EMEEEEMMMM/FluidSimulationRP) – 3D „Stable Fluids“ na MAC mreži s FFT-om za periodične i Jacobijem za fiksne granice. Mali repozitorij (4 commita), a README navodi da je razvijen uz pomoć AI alata, pa ga koristiti samo za poređenje ideja (npr. FFT projekcija), ne kao pouzdanu referencu.

## Ostalo

- **Tutorijal korak po korak (MAC mreža, advekcija, projekcija):** https://alinen.github.io/posts/TutorialFluid.html – prati Bridsonove bilješke (izvor 2.1) i daje izračunate vrijednosti na maloj mreži, pa se vlastiti kod može provjeriti broj po broj. Korisno za prve testove serijske implementacije.
- **Stamov originalni C kod** nalazi se u samom radu 1.2 (*Real-Time Fluid Dynamics for Games*).
- **Bridsonov PCG rješavač** (javno vlasništvo), ako zatreba poređenje s bržim rješavačem: https://www.cs.ubc.ca/~rbridson/fluidsimulation/ (datoteka `pcgsolver.tar.gz`).