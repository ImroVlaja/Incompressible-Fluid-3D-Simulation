# Literatura i javne implementacije

Radovi su u podfolderima `docs/1 …`, `docs/2 …`, `docs/3 …`.

## Radovi

Ovdje su naučni radovi na kojima se zasniva projekat. Izabrano je **10 radova** u tri grupe – samo oni iz kojih zaista nešto koristimo. Za svaki rad piše **zašto je izabran**, **šta je u njemu bitno za nas** i **šta ne preuzimamo**.

| Folder | Šta pokriva |
|---|---|
| [1 Osnova algoritma - Stable Fluids/](1%20Osnova%20algoritma%20-%20Stable%20Fluids/) | Algoritam koji programiramo i model dima (scenariji S1–S4) |
| [2 Pritisak i numerika/](2%20Pritisak%20i%20numerika/) | MAC mreža, jednačina pritiska, Jacobi i crveno-crni Gauss–Seidel |
| [3 Paralelizacija CPU i GPU/](3%20Paralelizacija%20CPU%20i%20GPU/) | Kako se algoritam izvršava na GPU-u i višejezgrenom CPU-u i kako ih pošteno porediti |

---

### 1 Osnova algoritma - Stable Fluids

#### 1.1 *Stable Fluids* - J. Stam, SIGGRAPH 1999
PDF: https://pages.cs.wisc.edu/~chaol/data/cs777/stam-stable_fluids.pdf
(rezervni link: https://cgweb.informatik.uni-freiburg.de/intern/seminar/gridFluids_StableFluids.pdf)

- **Zašto:** osnovni rad cijelog projekta. Iz njega dolazi naziv metode i struktura jednog vremenskog koraka.
- **Bitno za nas:** semi-Lagrangeova advekcija (praćenje unazad + interpolacija) i projekcija brzine pomoću pritiska. Metoda je stabilna za bilo koji vremenski korak, pa sve tri implementacije mogu koristiti isti fiksni Δt.
- **Ne preuzimamo:** rješavanje pritiska preko FFT-a, koje radi za periodične granice. Mi imamo zatvorenu kutiju sa zidovima, pa koristimo iterativni rješavač.

#### 1.2 *Real-Time Fluid Dynamics for Games* – J. Stam, GDC 2003
PDF: https://cg.informatik.uni-freiburg.de/intern/seminar/gridFluids_StableFluidsImplementation.pdf

- **Zašto:** ista metoda kao 1.1, ali objašnjena jednostavno i s **kompletnim C kodom** (oko 100 linija). Ovo je praktična verzija „Stable Fluids“ – najbolje mjesto za početak čitanja.
- **Bitno za nas:**
  - polja kao jednodimenzionalni nizovi s makroom `IX(i,j)` za indeksiranje;
  - zamjena starih i novih nizova zamjenom pokazivača (`SWAP`), bez kopiranja;
  - zidovi kutije (`set_bnd`) i ograničavanje tačke unazad na unutrašnjost kutije (`advect`);
  - rad kaže da je prelazak u 3D direktan i da se prepreke mogu dodati Boolean mrežom (naš scenarij S2).
- **Važna razlika (dobra tema za prezentaciju):** Stam pritisak računa **Gauss–Seidelom koji piše u isti niz iz kojeg čita** (20 iteracija). Takva petlja ima zavisnost između ćelija i ne može se direktno paralelizovati. Zato mi koristimo **Jacobi s dva bafera** (ili crveno-crni Gauss–Seidel). Stam također čuva sve na centrima ćelija; mi koristimo MAC mrežu (rad 2.1).

#### 1.3 *Visual Simulation of Smoke* – R. Fedkiw, J. Stam, H. W. Jensen, SIGGRAPH 2001
PDF: https://cs237d.stanford.edu/smoke.pdf

- **Zašto:** model dima na kojem se zasnivaju scenariji S1–S3.
- **Bitno za nas:** dim se računa Eulerovim jednačinama bez viskoznosti (zato je kod nas ν = 0). Sila uzgona zavisi od gustine dima i od temperature – S1/S2 koriste pojednostavljeni oblik, a S3 puni oblik s temperaturom. Rad prikazuje i dim koji struji oko sfere, što odgovara scenariju S2.


---

### 2 Pritisak i numerika

#### 2.1 *Fluid Simulation - SIGGRAPH 2007 Course Notes* - R. Bridson, M. Müller-Fischer
PDF: https://www.cs.ubc.ca/~rbridson/fluidsimulation/fluids_notes.pdf

- **Zašto:** besplatna verzija gradiva iz Bridsonove knjige *Fluid Simulation for Computer Graphics*. Najjasnije objašnjenje svakog koraka i najbolji vodič za pisanje koda.
- **Bitno za nas (po poglavljima):**
  - **pogl. 1:** jednačine, zašto se viskoznost izostavlja, granični uslovi na zidu;
  - **pogl. 2:** razdvajanje na faze i redoslijed advekcija → sile → projekcija; MAC mreža u 3D;
  - **pogl. 3:** semi-Lagrangeova advekcija, šta raditi kad tačka unazad izađe iz kutije, numerička difuzija;
  - **pogl. 4:** diskretna divergencija i gradijent na MAC mreži. Jednačina pritiska u kojoj je koeficijent ćelije jednak **broju susjeda koji nisu zid** – tačno naše `n` u Jacobijevoj formuli. Pritisak u zatvorenoj kutiji određen je do konstante. Rezidual i kriterij zaustavljanja;
  - **pogl. 5:** dim.


#### 2.2 *A Parallel Multigrid Poisson Solver for Fluids Simulation on Large Grids* – A. McAdams, E. Sifakis, J. Teran, SCA 2010
PDF: https://www.math.ucdavis.edu/~jteran/papers/MST10.pdf

- **Zašto:** pokazuje da je **rješavanje pritiska najskuplji dio** simulacije na velikim mrežama i kako se paralelizuje na višejezgrenom procesoru. To je oslonac za hipotezu H2.
- **Bitno za nas:**
  - rad navodi da se klasični predkondicioner s nepotpunom Cholesky faktorizacijom zbog unatrag-supstitucije ne može paralelizovati bez dodatnih izmjena. To je argument za naš izbor Jacobija;
  - rad prijavljuje vrijeme po iteraciji na 16 jezgara, što je primjer kako se rezultati rješavača izvještavaju.

---

### 3 Paralelizacija CPU i GPU

#### 3.1 *Fast Fluid Dynamics Simulation on the GPU* - M. Harris, GPU Gems, pogl. 38 (2004)
PDF: https://cgweb.informatik.uni-freiburg.de/intern/seminar/gridFluids_GPU_Gems.pdf
(službena HTML verzija: https://developer.nvidia.com/gpugems/GPUGems/gpugems_ch38.html)

- **Zašto:** klasičan opis kako se „Stable Fluids“ izvršava u potpunosti na GPU-u.
- **Bitno za nas:**
  - svako polje je u memoriji grafičke kartice, a svaka faza je mali program koji se izvršava za svaku ćeliju;
  - pošto se ne može čitati i pisati u isti bafer, koriste se dva bafera koji mijenjaju uloge („ping-pong“);
  - Jacobijeve iteracije za pritisak na GPU-u;
  - granice se obrađuju posebnim prolazom.
  - Ovo je predložak za našu GPU implementaciju.
- **Ne preuzimamo:** 2D i stari fragment shaderi (Cg). Mi prelazimo na 3D.

#### 3.2 *Stencil Computation Optimization and Auto-tuning on State-of-the-Art Multicore Architectures* - K. Datta i dr., SC 2008
PDF: https://www.osti.gov/servlets/purl/1407060

- **Zašto:** rad mjeri upravo naš najskuplji kernel - **3D šablon od 7 tačaka** (isti kao Jacobi za pritisak) - na više procesora i na GPU-u.
- **Bitno za nas:**
  - naivna paralelna verzija na procesorima s kešom **ne skalira** dobro s brojem jezgara jer je ograničena memorijskom propusnošću (podrška za H3);
  - optimizacije koje pomažu: podjela mreže na blokove, „first-touch“ raspored memorije, SIMD;
  - kod GPU-a usko grlo može biti prenos preko PCIe sabirnice (zato mjerimo prenos posebno).


#### 3.3 *Debunking the 100X GPU vs. CPU Myth* - V. W. Lee i dr. (Intel), ISCA 2010
PDF: https://www.cs.umd.edu/class/fall2019/cmsc714/readings/Lee-GPU.pdf

- **Zašto:** daje pravila za **pošteno poređenje CPU-a i GPU-a**, što je srž našeg eksperimenta E4 i hipoteze H4.
- **Bitno za nas:**
  - kad se optimizuju i CPU i GPU kod, razlika je u prosjeku oko 2,5×, a ne 100×;
  - za simulaciju fluida na 3D mreži (LBM) ubrzanje GPU-a je približno jednako omjeru memorijskih propusnosti dva uređaja (oko 5×), iako su raniji radovi tvrdili 114×;
  - globalna sinhronizacija na GPU-u zahtijeva ponovno pokretanje kernela i skupa je – kod nas je to barijera poslije svake Jacobijeve iteracije;
  - vrijeme prenosa podataka može bitno smanjiti ubrzanje.
- **Šta iz toga slijedi za nas:** GPU poredimo s **najboljom OpenMP konfiguracijom**, a ne samo sa serijskom verzijom i vrijeme prenosa prijavljujemo odvojeno.

---

### Kako se izvori uklapaju u specifikaciju

| Dio specifikacije | Izvori |
|---|---|
| Struktura koraka, advekcija, projekcija (pogl. 2-3) | 1.1, 1.2, 2.1 |
| MAC mreža, divergencija, granice, jednačina pritiska | 2.1 |
| Uzgon, scenariji S1–S4 | 1.3, 2.1 |
| Jacobi i crveno-crni Gauss-Seidel, H5, E6 | 2.2, 1.2 (zašto ne Gauss–Seidel u istom nizu) |
| H2 – pritisak je usko grlo | 2.3 |
| GPU implementacija | 3.1, 3.2 |
| H3 – CPU skaliranje ograničeno memorijom | 3.2, 3.3 |
| H4 – kada se GPU isplati, poređenje | 3.3, 3.2 |

- Autorska prava na PDF-ove imaju autori i izdavači. Ako je repozitorij javan, sigurnije je u njemu čuvati samo ovaj README i skriptu za preuzimanje, a same PDF-ove držati lokalno (npr. dodati `*.pdf` u `.gitignore`).

## Javne implementacije (za poređenje, kod se ne preuzima)

Postojeće implementacije iste ili srodne metode („Stable Fluids“ / MAC mreža). Služe za poređenje strukture koda i rezultata. Kod se **ne preuzima** u naš projekat – mi pišemo vlastitu implementaciju.

### 1. Ključne reference (3D, serijski / paralelni / GPU)

| # | Repozitorij | Jezik / platforma | Zašto je koristan |
|---|---|---|---|
| 1 | [PeterZs/stable-fluids-](https://github.com/PeterZs/stable-fluids-) (fork; original: [Xayah-Hina/stable-fluids](https://github.com/Xayah-Hina/stable-fluids)) | C++, CUDA, CMake | Najbliže našoj specifikaciji: 3D „Stable Fluids“ na MAC mreži, s odvojenim CPU, paralelnim i CUDA backendom. README prati Stamov rad korak po korak (sila → advekcija → difuzija → projekcija), s teorijom uz svaki kernel. Koristi red-black Gauss-Seidel za difuziju i pritisak, što je dobra polazna tačka za paralelizaciju. |
| 2 | [NiallHornFX/StableFluids3D-GL](https://github.com/NiallHornFX/StableFluids3D-GL) | C++, OpenMP, OpenGL | 3D „Stable Fluids“ na CPU-u, zasnovan na radovima Stama i Fedkiwa, sa semi-Lagrangeovom advekcijom, OpenMP-om i prikazom dima ray-marchingom. Repozitorij je arhiviran (samo za čitanje). |
| 3 | [chrismile/cfd3d](https://github.com/chrismile/cfd3d) | C++, OpenMP, MPI, CUDA, OpenCL | 3D rješavač nekompresibilnih Navier-Stokesovih jednačina s četiri paralelna backenda i podesivom veličinom CUDA bloka. **Napomena:** teorijska podloga je Griebel et al., a ne Stam, pa metoda nije identična našoj. Koristi se za poređenje organizacije paralelnog koda i skaliranja, ne za algoritam. |
| 4 | [OlesenJonas/Fluid-Sim](https://github.com/OlesenJonas/Fluid-Sim) | C++, OpenGL compute shaderi | 3D Eulerova simulacija na GPU-u: semi-Lagrangeova advekcija (Euler ili RK4, uz opcionu korekciju greške) i projekcija pomoću Jacobija ili red-black Gauss-Seidela. Koristan za poređenje dva rješavača pritiska. |

### 2. Za učenje i provjeru ispravnosti

| # | Repozitorij | Jezik / platforma | Zašto je koristan |
|---|---|---|---|
| 5 | [tunabrain/incremental-fluids](https://github.com/tunabrain/incremental-fluids) | C++ | Jednodatotečni Eulerovi rješavači na MAC mreži koji prate Bridsonovu knjigu, poredani od najjednostavnijeg do složenijih (bez matrica, bolja advekcija, konjugirani gradijenti, čvrste granice…). Dobar za provjeru serijske implementacije korak po korak. |
| 6 | [cgurps/2DFluidSimulation](https://github.com/cgurps/2DFluidSimulation) | C++, OpenGL 4.3 compute shaderi | 2D, ali dobro dokumentirana GPU implementacija: MacCormack + RK4 advekcija, red-black Jacobi s pakiranjem vrijednosti u teksele i računanje CFL vremenskog koraka redukcijom na GPU-u. |
| 7 | [bassicali/inkbox](https://github.com/bassicali/inkbox) | C++, OpenGL + GLSL, WebGL | Prepis Harrisovog GPU Gems poglavlja (izvor 3.1) u moderni OpenGL i GLSL, uz 2D i 3D verziju. Dobar primjer kako faze algoritma postaju shaderi. |

### 3. Po potrebi

- [CubbyFlow/CubbyFlow](https://github.com/CubbyFlow/CubbyFlow) – veliki simulacijski engine (C++17, OpenMP / TBB, CMake) sa smoke solverom zasnovanim na „Stable Fluids“. Koristan kao referenca za organizaciju koda; prevelik da bi se direktno pratio.
- [EMEEEEMMMM/FluidSimulationRP](https://github.com/EMEEEEMMMM/FluidSimulationRP) – 3D „Stable Fluids“ na MAC mreži s FFT-om za periodične i Jacobijem za fiksne granice. Mali repozitorij (4 commita), a README navodi da je razvijen uz pomoć AI alata, pa ga koristiti samo za poređenje ideja (npr. FFT projekcija), ne kao pouzdanu referencu.

### Ostalo

- **Tutorijal korak po korak (MAC mreža, advekcija, projekcija):** https://alinen.github.io/posts/TutorialFluid.html – prati Bridsonove bilješke (izvor 2.1) i daje izračunate vrijednosti na maloj mreži, pa se vlastiti kod može provjeriti broj po broj. Korisno za prve testove serijske implementacije.
- **Stamov originalni C kod** nalazi se u samom radu 1.2 (*Real-Time Fluid Dynamics for Games*).
- **Bridsonov PCG rješavač** (javno vlasništvo), ako zatreba poređenje s bržim rješavačem: https://www.cs.ubc.ca/~rbridson/fluidsimulation/ (datoteka `pcgsolver.tar.gz`).
