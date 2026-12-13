# Pregled urađenog

> Dokument se dopunjava kroz faze rada; potpuna verzija (struktura koda, tok koraka,
> vizualizacija, kako pokrenuti) dolazi na kraju.

## Odstupanja od specifikacije

| Šta | Specifikacija | U kodu | Zašto |
|---|---|---|---|
| Hlađenje u S3 (`coolingK`) | k = 0,5 s⁻¹ (pogl. 4.3) | 0,5 s⁻¹ u `makeScenario`; 2,5 s⁻¹ samo uz `--viz` (`applyVizSettings`, [SimConfig.cpp](../implementacija/src/SimConfig.cpp)) | Vrijednost 2,5 s⁻¹ je podešena za izgled S3 i bila je postavljena kao zadana, zbog čega su padala dva testa (`SimConfig.ParametersMatchSpecification`, `Step.S3TemperatureCoolsAndStaysBounded`). Mjerenja i testovi sada koriste vrijednost iz specifikacije. |
| Zastavica `--viz` | nema | Gaussov izvor sa šumom i pulsiranjem, MacCormack za c i θ, vorticity confinement, 800 koraka | Specifikacija ne dozvoljava mijenjanje S0–S4; sve što služi samo za izgled ide iza `--viz`. Redovi CSV-a imaju kolonu `viz`, a analiza uzima samo `viz = 0`. Bez `--viz` rezultat je bit-identičan ranijem. |
| MacCormack za brzinu uz `--viz` | — | brzina ostaje semi-Lagrange (`velocityAdvection`), MacCormack samo za c i θ | Traženo je i za brzinu; na 64³ je to proizvodilo šum veličine jedne ćelije i pruge umjesto vrtloga (vidi „Zašto je dim izgledao kao cijev“). Može se uključiti sa `--set velocityAdvection=maccormack`. |
| Scenarij S5 (kap tinte u vodi) | nema (S0–S4) | `ScenarioId::S5`, `vizOnly`: uvijek sa izmjenama iz `--viz` | Samo za vizualizaciju; nije u matrici E1–E5 (`bench/run_benchmarks.py`) ni u testu T5. |
| Opcija `noise` programa | nema | uklonjena | Punila je brzine pomoću `std::mt19937`; simulacija ne smije koristiti `std::random`. Nijedan test ni scenarij je nije koristio. |
| S4 uz `--viz` (prikaz) | puna posuda, izvor na z = 0,85 m | uz `--viz` i u `fluid_app`: voda do 4/5 (`waterLevel` 0,8, iznad poklopac), Gaussov izvor tik ispod površine (z = 0,74 m) sa brzinom prema dolje | Da se u prikazu vidi da boja pada u vodu. Bez `--viz` (mjerenja, T5) S4 je kao u specifikaciji. |
| Vrijeme koraka | sve faze 0–7 | faze 0–6; dijagnostika (faza 7) u posebnoj koloni `ms_dijagnostika` | Dijagnostika se izvršava samo svakih 10 koraka i nije dio algoritma koji se poredi između implementacija. |

## Mjerenja (faza B)

- Program `fluid_serial` prima imenovane argumente (`--impl`, `--scenario`, `--N`, `--steps`, `--K`,
  `--threads`, `--schedule`, `--wg`, `--warmup`, `--rep`, `--out`, `--dump`, `--tag`); pozicioni
  oblik `fluid_serial S1 64 200` i dalje radi.
- Ugrađena je samo serijska implementacija. `--impl omp|gpu` završava izlaznim kodom 3 i porukom,
  a `bench/run_benchmarks.py` takve konfiguracije preskače, pa radi i kad se doda OpenMP/GPU.
- `--out` dodaje jedan red u CSV (datum, commit, mašina, kompajler i flagovi, parametri, ms po
  koraku za svaku fazu, ukupno, Mćelija/s, max CFL, max divergencija); postojeći redovi se nikad
  ne prepisuju, a fajl s drugačijim kolonama se odbija.
- `--warmup K` izvrši K koraka pa vrati solver na početno stanje (`FluidSolver::reset()`), tako da
  je mjereni dio bit-identičan pokretanju bez zagrijavanja (test `Warmup.ResetAfterStepsGivesBitIdenticalRun`).
- `--dump 1,10,200` snima u, v, w, p, c, θ u binarni fajl (format u [FieldDump.h](../implementacija/include/FieldDump.h)) za E1.

## Zašto je dim izgledao kao cijev (faza C)

Sve slike su projekcija koncentracije duž y-ose, I = 1 − exp(−k·Σc·h), napravljene skriptom
[viz/preview.py](../viz/preview.py) iz dumpova simulacije na 64³ (800 koraka = 4 s).

### Prije

![S1 prije](img/dim_prije_S1.png)
![S3 prije](img/dim_prije_S3.png)

Šta se vidi:

- Od izvora do plafona ide stub **konstantne debljine** (oko 0,1 m), potpuno ravan, bez ijednog
  pregiba za sve 4 s; glava je glatka „pečurka“ koja se ne uvija.
- Slika je **savršeno simetrična** lijevo-desno i takva ostaje: dim pod plafonom se širi kao ravan
  sloj i spušta niz oba zida istovremeno, kao ogledalo.
- Na dnu je tvrda, svijetla kugla izvora oštrih rubova (c = 1 u svakom koraku).
- S3 je gotovo isti kao S1: hlađenje sa k = 0,5 s⁻¹ za 4 s ne mijenja izgled.

Uzroci:

1. **Numerička viskoznost semi-Lagrangeove advekcije.** Trilinearna interpolacija u svakom koraku
   uprosječava susjedne uzorke, što djeluje kao viskoznost reda ν ≈ h²/(8Δt) ≈ 6·10⁻³ m²/s na 64³
   (gruba procjena za najgori slučaj pomaka od pola ćelije). Uz brzinu stuba od oko 1,5 m/s
   (izmjereno, max |u| = 1,7 m/s) i prečnik od oko 0,16 m to daje Reynoldsov broj ≈ 40, dok bi
   za stvarni zrak bio ≈ 16 000. Pri Re ≈ 40 strujanje je laminarno: male nestabilnosti se
   prigušuju prije nego što narastu, pa se mlaz ne lomi. Ista advekcija prenosi i brzinu, i zato
   je upravo prenos brzine ono što guši vrtloge.
2. **Ništa ne narušava simetriju.** Izvor je tačno na osi kutije, uvijek isti, bez šuma, a početno
   stanje je nula. Simetričan problem sa simetričnim numeričkim postupkom ostaje simetričan.
3. **Stalan, tvrd izvor.** c = 1 u istoj kugli u svakom koraku daje stacionaran mlaz: stub je
   praktično strujnica koja se ne mijenja u vremenu.

### Šta je probano i šta je pomoglo

Sve varijante su S1 na 64³ sa `--viz` i izmjenama preko `--set`.

| Varijanta | Rezultat |
|---|---|
| Gaussov izvor + šum + MacCormack za brzinu i dim, ε = 0 | i dalje cijev; pod plafonom horizontalne pruge |
| isto, ε = 5 | stub se širi, ali tekstura je zrnasta, „pikselizovana“ (šum veličine jedne ćelije) |
| isto, ε = 10 | nestabilno: dim „eksplodira“ i ispuni kutiju |
| MacCormack za brzinu, bez šuma i bez confinementa | zrno i pruge ostaju → potiču od MacCormacka na brzini, ne od šuma |
| tvrdi izvor (c = 1) umjesto Gaussovog, ostalo isto | zrnasto, prugasto, oštra kugla na dnu |
| brzina semi-Lagrange, MacCormack samo za dim, ε = 5–12 | glava se uvija u prsten, stub dobija niti i vijuga |
| isto bez šuma | gotovo isto kao sa šumom |
| **isto, ε = 8, jače pulsiranje (±60 %, 1 Hz)** | **najbolje: glava se uvija, stub se lomi u odvojene „oblačiće“ koji se uvijaju** |

![MacCormack za brzinu](img/dim_varijanta_maccormack_brzina.png)
![MacCormack za brzinu bez šuma](img/dim_varijanta_maccormack_bez_suma.png)
![bez confinementa](img/dim_varijanta_bez_confinementa.png)

Zaključci:

- **Vorticity confinement** (Fedkiw, Stam, Jensen 2001) je izmjena s najvećim efektom: vraća
  energiju malih vrtloga koju advekcija priguši. Stabilan raspon je otprilike ε = 5–12 uz
  semi-Lagrangeov prenos brzine; uz MacCormack za brzinu ε = 10 je već nestabilan.
- **MacCormack za brzinu nije pomogao** na ovoj mreži. Iako manje prigušuje, proizvodi oscilacije
  veličine jedne ćelije (zrno i pruge), i to i bez šuma u izvoru i bez confinementa; confinement
  ih zatim pojačava. MacCormack za **dim** (c, θ) daje oštrije rubove i niti bez tih problema.
- **Gaussov izvor i pulsiranje** uklanjaju tvrdu kuglu i stalan mlaz; pulsiranje daje odvojene
  „naboje“ dima koji se svaki za sebe uvijaju. **Pomak van ose** i **šum** narušavaju simetriju,
  ali sam šum (±20 %, po ćeliji i koraku) ima mali vidljiv efekat.

### Poslije

Konačne `--viz` vrijednosti (`applyVizSettings` u [SimConfig.cpp](../implementacija/src/SimConfig.cpp)):
Gaussov izvor σ = 0,04 m s centrom pomaknutim za (+0,02; −0,01; 0) m, ubacivanje 10 s⁻¹, šum ±20 %,
pulsiranje ±60 % na 1 Hz, početna brzina 0,3 m/s naviše, brzina semi-Lagrange, c i θ MacCormack sa
limiterom, ε = 8, 800 koraka; za S3 još coolingK = 2,5 s⁻¹.

![S1 poslije](img/dim_poslije_S1.png)

### Očuvanje količine dima i tinte

Ni semi-Lagrangeova ni MacCormackova advekcija ne čuvaju ukupnu količinu prenesene veličine.
Izmjereno na S5 (32³, 200 koraka, izvor ugašen poslije 0,2 s): semi-Lagrange izgubi oko 24 %
tinte, a MacCormack sa limiterom doda 30–60 %, pa bi kap vidljivo „rasla“ dok tone. Uz `--viz`
i u S5 (`conserveScalarMass`) se c i θ poslije advekcije pomnože jednim faktorom tako da je
ukupna količina ista kao prije advekcije (suma u double, pa ograničenje c ≤ 1). Poslije te
izmjene količina tinte u S5 ostaje 1,3586·10⁻³ m³ → 1,3582·10⁻³ m³ od koraka 40 do 200.

## ParaView (3D prikaz)

ParaView nije bio instaliran na računaru na kojem je ovo rađeno, pa skripta nije pokrenuta;
provjerena je samo sintaksa. Šta je prilagođeno:

- **Izvoz uz `--viz`:** podrazumijevano samo polja potrebna za prikaz (`c`, `theta` u S3,
  `solid` u S2; bez `velocity`, koja bi utrostručila fajlove) i gušći frameovi (svakih 5 koraka,
  S5 svakih 4). Zadani `--export-fields` / `--export-every` i dalje imaju prednost.
- **θ se može izvesti** (`--export-fields c,theta`); `all` i dalje znači c, velocity, solid.
- **[viz/render_scenario.py](../viz/render_scenario.py)** (pvpython): volumni prikaz polja c
  (Representation Volume, interpolacija na tačke), bez „rainbow“ mape: S1–S4 bijeli dim na crnoj
  pozadini, S5 indigo tinta na bijeloj; providnost 0 ispod c = 0,02 i linearna rampa do 0,7;
  Shade uključen; Scalar Opacity Unit Distance = h; prepreka u S2 kao siva površ; tanak okvir
  kutije; fiksna kamera (sprijeda, malo odozgo). Snima PNG sekvencu u `viz/renders/<scenarij>/`,
  opciono video (`--video S5.avi`) i stanje `viz/<scenarij>.pvsm`.

Primjer:

```
implementacija\build\Release\fluid_serial.exe --scenario S3 --N 64 --viz --export on
pvpython viz/render_scenario.py output/fluid_S3_N64.pvd --video S3.avi
```

## S5: kap tinte u vodi (faza D)

Scenarij samo za vizualizaciju (`makeScenario(ScenarioId::S5, …)` u
[SimConfig.cpp](../implementacija/src/SimConfig.cpp)); program ga uvijek pokreće kao uz `--viz`.

| Parametar | Vrijednost |
|---|---|
| fluid | voda, ρ = 1000 kg/m³, ν = 0 |
| posuda | napunjena do 4/5 (`waterLevel` = 0,8 m); iznad je zrak, za rješavač poklopac (vidi docs/render.md) |
| kap | Gaussov oblak σ = 0,05 m, centar (0,52; 0,49; 0,74) m, tik ispod površine vode |
| ubacivanje | 10 s⁻¹ samo prvih 0,2 s (40 koraka), zatim izvor staje |
| početna brzina | w → −0,6 m/s u kapi, ponderisano Gaussom, dok izvor radi |
| uzgon | f_z = b·c, b = −1,5 m/s² (tinta tone) |
| šum | ±20 % na c i na ciljnu brzinu, hash od (i, j, k, korak, seed = 5) |
| advekcija | brzina semi-Lagrange; c MacCormack sa limiterom; očuvanje količine tinte |
| vorticity confinement | ε = 12 |
| trajanje i izvoz | 800 koraka (4 s), izvoz `c` svakih 4 koraka |

Podešavanje na 64³ (projekcija I = exp(−k·Σc·h), tinta na bijelom):

- Već sa ε = 8 kap se za 0,5 s namota u **vrtložni prsten** (dva režnja u presjeku) koji tone,
  a iza sebe ostavlja niti; oko 2,5–3 s udari u dno i razlije se.
- Prsten ostaje uredan do dna. ε = 12 daje bogatiji trag i prste ispod prstena; ε = 16 lomi i
  naginje prsten već oko 1–2 s, ali kasnije tinta postaje zrnasta (šum veličine ćelije).
- Kraće ubacivanje (0,1 s) daje slabiji, blijeđi prsten; brži početni udar (−1 m/s) samo
  ranije dovede prsten do dna; sporije tonjenje (b = −0,8) daje više prstiju, a prsten
  stigne do dna tek oko 3,5–4 s.
- Izabrano je ε = 12 sa šumom ±20 %, kao kompromis između raspada i čiste slike; na 128³ su
  nestabilnosti prstena bolje razlučene nego na 64³.

Konačna verzija je pokrenuta na 128³:

```
cd implementacija
build\Releaseluid_serial.exe --scenario S5 --N 128 --export on
pvpython ..iz
ender_scenario.py outputluid_S5_N128.pvd --video S5.avi
```

## S9: dim iz hodnika ulazi u sobu (faza E)

Soba je zamijenjena modelom „Simple Sia's Room“ (EnyongSia, Sketchfab, CC-BY-4.0,
[implementacija/models/soba/simple_sias_room.glb](../implementacija/models/soba/simple_sias_room.glb)).
Lijevo od zida sa vratima je dodan hodnik; na njegovom kraju, iza zadnjeg zida sobe, stoji kanta iz
koje izlazi topao dim. Dim se digne do plafona hodnika, ispuni gornji dio hodnika, prelije se kroz
resetku iznad vrata i gornji dio otvora vrata u sobu i tamo se rasiri ispod plafona.

### Kako je napravljeno

[tools/prepare_room.py](../implementacija/tools/prepare_room.py) iz `.glb` pravi dvije stvari, obje
vec u koordinatama simulacije (kutija [0,1]^3, z gore):

| Izlaz | Za sta | Sadrzaj |
|---|---|---|
| `models/soba/room_collision.obj` | rjesavac (S9 ga ucitava sa size 1, centar 0,5) | zatvorene povrsi: plafon (sve iznad vrha zidova je cvrsto), zid sa vratima (otvor vrata i resetka iznad njih ostaju otvoreni), zadnji zid sa svim iza sobe, kraj hodnika, otvoreno krilo vrata, stolovi i polica (vokselizovani pa marching cubes), kanta |
| `models/soba/visual/` | prikaz | jedan `.vtp` po dijelu modela sa normalama i teksturnim koordinatama, teksture (`.jpg`, najvise 1024 px), `scene.json` sa bojama, teksturama i kamerom; plus hodnik, kanta i zid na kraju hodnika (poluprovidan, da se vidi dim u hodniku) |

- Soba je u modelu zaokrenuta za ~2,3° oko vertikale; skripta je poravna sa osama (orijentisani kvadar poda).
- 1 jedinica modela ≈ 10 cm; stranica kutije je 72 jedinice, pa je soba u simulaciji 0,79 × 0,64 × 0,38 m.
  Kutija mora biti kocka (rjesavac je N³), pa je ~70 % celija cvrsto (iznad plafona i iza sobe).
- Mreza za rjesavac je zatvorena (provjereno: 0 otvorenih ivica); dijelovi se malo preklapaju da im se
  vrhovi ne poklope, a namjestaj se vokselizuje zajedno.
- Prednja i desna strana sobe nemaju zid ni u modelu ni u prikazu: tu su zidovi kutije simulacije.
- Hodnik je zatvoren odmah iza vrata. Sa hodnikom cijelom duzinom kutije vecina dima je otisla u prednji
  dio hodnika i za 10 s u sobu je uslo vrlo malo dima.

### Parametri S9 ([SimConfig.cpp](../implementacija/src/SimConfig.cpp))

Termalni uzgon kao u S3 (α = 0,3, β = 4, hladjenje 0,3 s⁻¹ da dim ostane topao do vrata), Gaussov izvor
σ = 0,03 m iznad kante, brzina 0,35 m/s naviše, šum ±20 %, pulsiranje ±40 % na 1 Hz, MacCormack za dim,
vorticity confinement ε = 6, 2400 koraka (12 s), izvoz svakih 5 koraka.
Pritisak: crno-crveni SOR (ω = 1,8, 40 iteracija); dug i uzak hodnik je za Jacobija sa 80 iteracija
predaleko (pritisak ne stigne s kraja na kraj hodnika).

Usput je ispravljena greska u izvoru: `inflowU`/`inflowV` su postojali u konfiguraciji (stari S9 ih je
koristio), ali se nisu primjenjivali; izvor je mijenjao samo w i samo kad je `inflowSpeed` ≠ 0
(test `GaussianSource.HorizontalInflowPushesUAndV`). Test `SimConfig.ParseScenario` je ocekivao da S9 ne
postoji; sad provjerava S10. Novi test `S9Room.SourceIsInCorridorAndDoorConnectsToRoom`.

### Pokretanje i prikaz

```
cd implementacija
build\Release\fluid_serial.exe --scenario S9 --N 96 --export on
```

- ParaView: `src/paraview_room.py` (Run Script). Soba je teksturisana mreza iz `models/soba/visual`, dim
  bijeli poluprozirni slojevi (`SMOKE_MODE = "iso"`; `"volume"` je volumni prikaz, koji je na jednom
  laptopu srusio ParaView sa GPU maperom, pa je tamo podrazumijevano `Ray Cast Only`), bez okvira kutije
  (`SHOW_BOX = True` ga vraca) i bez plafona. Teksture su u ParaView-u 6.2 na tom laptopu takodje
  srusile program („Hardware does not support the number of textures defined“), pa `prepare_room.py`
  teksture uzorkuje u boje po vrhu (niz `rgb`; veliki trouglovi, npr. pod, se prvo podijele na ivice
  ≤ 0,35 jedinica da se vide plocice). Upozorenje se javljalo i bez tekstura, pa skripta sada
  podrazumijevano crta cijelu sobu kao jedan objekat (`soba.vtp`, `ROOM_MODE = "merged"`) i iskljucuje
  depth peeling i FXAA (`SAFE_RENDERING = True`). Ako ni to ne pomogne: `paraview.exe --mesa`
  (softversko crtanje, bez graficke kartice).
- Lagani prikaz (podrazumijevan u `paraview_room.py`, `ROOM_MODE = "lagano"`): isti pristup kao
  `scene_dnevna_lagana` u mesh grani, koja radi bez problema. `prepare_room.py` pravi i
  `models/soba/lagano/*.stl`: ~26 neprozirnih binarnih STL-ova, svaki jedne boje (u zaglavlju `COLOR=r,g,b`;
  za dijelove sa teksturom prosjek teksture), veliki dijelovi decimirani (fast-simplification), ukupno
  ~15 000 trouglova umjesto ~600 000; bez tekstura i bez poluprovidnog zida. Dim je volumen na grafickoj
  kartici (`VOLUME_MAPPER = "Smart"`), kao u `paraview_gui_lagano.py`.
- Bez ParaView-a ili za video: `python ../viz/render_room.py output/fluid_S9_N96.pvd --video S9.mp4`
  (treba `pip install vtk`; radi i sa `pvpython`). `--room-only` crta samo sobu, `--camera` i
  `--density` mijenjaju kameru i gustinu dima.
- Novi model sobe: `python tools/prepare_room.py drugi_model.glb` (treba numpy, trimesh, scipy,
  scikit-image, pillow, vtk); mjere zidova i vrata na vrhu skripte su za ovaj model i za drugi se
  moraju procitati ponovo.

Trajanje (Linux, g++ -O3, jedna nit): 64³ ≈ 56 ms po koraku (2,3 min za 2400 koraka),
96³ ≈ 185 ms po koraku (~7,5 min).
