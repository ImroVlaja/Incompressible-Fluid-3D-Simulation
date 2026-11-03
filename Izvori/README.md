# Izvori – P10: 3D simulacija nekompresibilnog fluida

Ovdje su naučni radovi na kojima se zasniva projekat. Izabrano je **10 radova** u tri grupe – samo oni iz kojih zaista nešto koristimo. Za svaki rad piše **zašto je izabran**, **šta je u njemu bitno za nas** i **šta ne preuzimamo**.

Svi radovi su besplatno dostupni kao PDF. Skripta `preuzmi_izvore.ps1` (Windows) ili `preuzmi_izvore.sh` (Linux/macOS/Git Bash) ih preuzima u odgovarajuće foldere. Direktni linkovi su i u tabeli ispod.

| Folder | Šta pokriva |
|---|---|
| [1 Osnova algoritma - Stable Fluids/](1%20Osnova%20algoritma%20-%20Stable%20Fluids/) | Algoritam koji programiramo i model dima (scenariji S1–S4) |
| [2 Pritisak i numerika/](2%20Pritisak%20i%20numerika/) | MAC mreža, jednačina pritiska, Jacobi i crveno-crni Gauss–Seidel |
| [3 Paralelizacija CPU i GPU/](3%20Paralelizacija%20CPU%20i%20GPU/) | Kako se algoritam izvršava na GPU-u i višejezgrenom CPU-u i kako ih pošteno porediti |

---

## 1 Osnova algoritma – Stable Fluids

### 1.1 *Stable Fluids* – J. Stam, SIGGRAPH 1999
PDF: https://pages.cs.wisc.edu/~chaol/data/cs777/stam-stable_fluids.pdf
(rezervni link: https://cgweb.informatik.uni-freiburg.de/intern/seminar/gridFluids_StableFluids.pdf)

- **Zašto:** osnovni rad cijelog projekta. Iz njega dolazi naziv metode i struktura jednog vremenskog koraka.
- **Bitno za nas:** semi-Lagrangeova advekcija (praćenje unazad + interpolacija) i projekcija brzine pomoću pritiska. Metoda je stabilna za bilo koji vremenski korak, pa sve tri implementacije mogu koristiti isti fiksni Δt.
- **Ne preuzimamo:** rješavanje pritiska preko FFT-a, koje radi za periodične granice. Mi imamo zatvorenu kutiju sa zidovima, pa koristimo iterativni rješavač.

### 1.2 *Real-Time Fluid Dynamics for Games* – J. Stam, GDC 2003
PDF: https://cg.informatik.uni-freiburg.de/intern/seminar/gridFluids_StableFluidsImplementation.pdf

- **Zašto:** ista metoda kao 1.1, ali objašnjena jednostavno i s **kompletnim C kodom** (oko 100 linija). Ovo je praktična verzija „Stable Fluids“ – najbolje mjesto za početak čitanja.
- **Bitno za nas:**
  - polja kao jednodimenzionalni nizovi s makroom `IX(i,j)` za indeksiranje;
  - zamjena starih i novih nizova zamjenom pokazivača (`SWAP`), bez kopiranja;
  - zidovi kutije (`set_bnd`) i ograničavanje tačke unazad na unutrašnjost kutije (`advect`);
  - rad kaže da je prelazak u 3D direktan i da se prepreke mogu dodati Boolean mrežom (naš scenarij S2).
- **Važna razlika (dobra tema za prezentaciju):** Stam pritisak računa **Gauss–Seidelom koji piše u isti niz iz kojeg čita** (20 iteracija). Takva petlja ima zavisnost između ćelija i ne može se direktno paralelizovati. Zato mi koristimo **Jacobi s dva bafera** (ili crveno-crni Gauss–Seidel). Stam također čuva sve na centrima ćelija; mi koristimo MAC mrežu (rad 2.1).

### 1.3 *Visual Simulation of Smoke* – R. Fedkiw, J. Stam, H. W. Jensen, SIGGRAPH 2001
PDF: https://cs237d.stanford.edu/smoke.pdf

- **Zašto:** model dima na kojem se zasnivaju scenariji S1–S3.
- **Bitno za nas:** dim se računa Eulerovim jednačinama bez viskoznosti (zato je kod nas ν = 0). Sila uzgona zavisi od gustine dima i od temperature – S1/S2 koriste pojednostavljeni oblik, a S3 puni oblik s temperaturom. Rad prikazuje i dim koji struji oko sfere, što odgovara scenariju S2.
- **Ne preuzimamo:** „vorticity confinement“ i kubnu interpolaciju – moguće proširenje, ali nije potrebno za paralelizaciju.

---

## 2 Pritisak i numerika

### 2.1 *Fluid Simulation – SIGGRAPH 2007 Course Notes* – R. Bridson, M. Müller-Fischer
PDF: https://www.cs.ubc.ca/~rbridson/fluidsimulation/fluids_notes.pdf

- **Zašto:** besplatna verzija gradiva iz Bridsonove knjige *Fluid Simulation for Computer Graphics*. Najjasnije objašnjenje svakog koraka i najbolji vodič za pisanje koda.
- **Bitno za nas (po poglavljima):**
  - **pogl. 1:** jednačine, zašto se viskoznost izostavlja, granični uslovi na zidu;
  - **pogl. 2:** razdvajanje na faze i redoslijed advekcija → sile → projekcija; MAC mreža u 3D;
  - **pogl. 3:** semi-Lagrangeova advekcija, šta raditi kad tačka unazad izađe iz kutije, numerička difuzija;
  - **pogl. 4:** diskretna divergencija i gradijent na MAC mreži. Jednačina pritiska u kojoj je koeficijent ćelije jednak **broju susjeda koji nisu zid** – tačno naše `n` u Jacobijevoj formuli. Pritisak u zatvorenoj kutiji određen je do konstante. Rezidual i kriterij zaustavljanja;
  - **pogl. 5:** dim.
- **Ne preuzimamo:** rješavač MICCG(0) iz pogl. 4 – brži je, ali njegov predkondicioner radi sekvencijalno, ćeliju po ćeliju (vidi i rad 2.3).

### 2.2 *A Multigrid Tutorial* (slajdovi) – W. L. Briggs, V. E. Henson
PDF: https://www.sci.utah.edu/~beiwang/teaching/cs6210-fall-2016/mgtut.pdf

- **Zašto:** kratko i vizuelno objašnjenje iterativnih metoda koje koristimo za pritisak.
- **Bitno za nas:**
  - Jacobi, težinski Jacobi, Gauss–Seidel i **crveno-crni Gauss–Seidel** (prvo parne, pa neparne tačke);
  - grafici pokazuju da Jacobi brzo uklanja „nazubljenu“ grešku, ali da konvergencija zastaje kod glatke greške. To objašnjava zašto na većoj mreži treba više iteracija (hipoteza H5 i eksperiment E6).
- **Ne preuzimamo:** sam multigrid – ostaje van opsega projekta.

### 2.3 *A Parallel Multigrid Poisson Solver for Fluids Simulation on Large Grids* – A. McAdams, E. Sifakis, J. Teran, SCA 2010
PDF: https://www.math.ucdavis.edu/~jteran/papers/MST10.pdf

- **Zašto:** pokazuje da je **rješavanje pritiska najskuplji dio** simulacije na velikim mrežama i kako se paralelizuje na višejezgrenom procesoru. To je oslonac za hipotezu H2.
- **Bitno za nas:**
  - rad navodi da se klasični predkondicioner s nepotpunom Cholesky faktorizacijom zbog unatrag-supstitucije ne može paralelizovati bez dodatnih izmjena. To je argument za naš izbor Jacobija;
  - rad prijavljuje vrijeme po iteraciji na 16 jezgara, što je primjer kako se rezultati rješavača izvještavaju.
- **Ne preuzimamo:** multigrid predkondicioner – previše složen za ovaj obim. Spominjemo ga samo kao smjer za dalji rad.

---

## 3 Paralelizacija CPU i GPU

### 3.1 *Fast Fluid Dynamics Simulation on the GPU* – M. Harris, GPU Gems, pogl. 38 (2004)
PDF: https://cgweb.informatik.uni-freiburg.de/intern/seminar/gridFluids_GPU_Gems.pdf
(službena HTML verzija: https://developer.nvidia.com/gpugems/GPUGems/gpugems_ch38.html)

- **Zašto:** klasičan opis kako se „Stable Fluids“ izvršava u potpunosti na GPU-u.
- **Bitno za nas:**
  - svako polje je u memoriji grafičke kartice, a svaka faza je mali program koji se izvršava za svaku ćeliju;
  - pošto se ne može čitati i pisati u isti bafer, koriste se dva bafera koji mijenjaju uloge („ping-pong“);
  - Jacobijeve iteracije za pritisak na GPU-u;
  - granice se obrađuju posebnim prolazom.
  - Ovo je predložak za našu GPU implementaciju.
- **Ne preuzimamo:** 2D i stari fragment shaderi (Cg). Mi prelazimo na 3D i compute shadere.

### 3.2 *Real-Time Simulation and Rendering of 3D Fluids* – K. Crane, I. Llamas, S. Tariq, GPU Gems 3, pogl. 30 (2007)
PDF: https://wo1fsea.github.io/files/About_NavMesh/P5_GPU_Gems_3_Real-Time_Simulation_and_Rendering_of_3D_Fluids.pdf
(službena HTML verzija: https://developer.nvidia.com/gpugems/GPUGems3/gpugems3_ch30.html)

- **Zašto:** isti pristup kao 3.1, ali **u 3D** – što je naš slučaj.
- **Bitno za nas:**
  - polja kao 3D teksture i jedan kernel po fazi nad cijelom 3D mrežom;
  - prepreke unutar fluida (veza sa S2);
  - prikaz dima metodom ray-marchinga – korisno ako budemo radili vlastitu vizualizaciju.
- **Napomena:** PDF je na privatnoj stranici. Ako link prestane raditi, isti sadržaj je besplatno na službenom NVIDIA linku iznad.

### 3.3 *Stencil Computation Optimization and Auto-tuning on State-of-the-Art Multicore Architectures* – K. Datta i dr., SC 2008
PDF: https://www.osti.gov/servlets/purl/1407060

- **Zašto:** rad mjeri upravo naš najskuplji kernel – **3D šablon od 7 tačaka** (isti kao Jacobi za pritisak) – na više procesora i na GPU-u.
- **Bitno za nas:**
  - naivna paralelna verzija na procesorima s kešom **ne skalira** dobro s brojem jezgara jer je ograničena memorijskom propusnošću (podrška za H3);
  - optimizacije koje pomažu: podjela mreže na blokove, „first-touch“ raspored memorije, SIMD;
  - kod GPU-a usko grlo može biti prenos preko PCIe sabirnice (zato mjerimo prenos posebno).
- **Ne preuzimamo:** automatski tuner (auto-tuning) – za nas je dovoljno ručno probati nekoliko podjela posla (eksperiment E5).

### 3.4 *Debunking the 100X GPU vs. CPU Myth* – V. W. Lee i dr. (Intel), ISCA 2010
PDF: https://www.cs.umd.edu/class/fall2019/cmsc714/readings/Lee-GPU.pdf

- **Zašto:** daje pravila za **pošteno poređenje CPU-a i GPU-a**, što je srž našeg eksperimenta E4 i hipoteze H4.
- **Bitno za nas:**
  - kad se optimizuju i CPU i GPU kod, razlika je u prosjeku oko 2,5×, a ne 100×;
  - za simulaciju fluida na 3D mreži (LBM) ubrzanje GPU-a je približno jednako omjeru memorijskih propusnosti dva uređaja (oko 5×), iako su raniji radovi tvrdili 114×;
  - globalna sinhronizacija na GPU-u zahtijeva ponovno pokretanje kernela i skupa je – kod nas je to barijera poslije svake Jacobijeve iteracije;
  - vrijeme prenosa podataka može bitno smanjiti ubrzanje.
- **Šta iz toga slijedi za nas:** GPU poredimo s **najboljom OpenMP konfiguracijom**, a ne samo sa serijskom verzijom, i vrijeme prenosa prijavljujemo odvojeno.

---

## Kako se izvori uklapaju u specifikaciju

| Dio specifikacije | Izvori |
|---|---|
| Struktura koraka, advekcija, projekcija (pogl. 2–3) | 1.1, 1.2, 2.1 |
| MAC mreža, divergencija, granice, jednačina pritiska | 2.1 (pogl. 2 i 4) |
| Uzgon, scenariji S1–S4 | 1.3, 2.1 (pogl. 5) |
| Jacobi i crveno-crni Gauss–Seidel, H5, E6 | 2.2, 1.2 (zašto ne Gauss–Seidel u istom nizu) |
| H2 – pritisak je usko grlo | 2.3 |
| GPU implementacija | 3.1, 3.2 |
| H3 – CPU skaliranje ograničeno memorijom | 3.3, 3.4 |
| H4 – kada se GPU isplati, pošteno poređenje | 3.4, 3.3 |

## Napomene

- **Stamova knjiga** *The Art of Fluid Animation* (CRC Press, 2015) nije besplatno dostupna i nisam našao legalan PDF. Isti algoritam, s kompletnim kodom, nalazi se u radu 1.2, pa knjiga nije potrebna.
- **Bridsonova knjiga** *Fluid Simulation for Computer Graphics* takođe nije besplatna. Zamjenjuju je njegove službene bilješke s kursa (rad 2.1).
- **Chorin (1968)** i **Harlow i Welch (1965)** su originalni izvori za metodu projekcije i MAC mrežu. Obje ideje su objašnjene u radovima 1.1 i 2.1. Ako ih specifikacija citira, Chorinov rad je dostupan ovdje: https://www3.nd.edu/~zxu2/acms60790S13/Chorin-Projection.pdf
- Autorska prava na PDF-ove imaju autori i izdavači. Ako je repozitorij javan, sigurnije je u njemu čuvati samo ovaj README i skriptu za preuzimanje, a same PDF-ove držati lokalno (npr. dodati `*.pdf` u `.gitignore`).
