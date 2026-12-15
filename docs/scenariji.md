# Scenariji

Svi scenariji se pokreću iz foldera `implementacija`, npr. `build\Release\fluid_app.exe S5 64 --impl omp`
(prikaz) ili `build\Release\fluid_serial.exe S5 64 --export on` (račun + izvoz). Za odbranu postoji po jedan
`.bat` u `implementacija/odbrana/`.

| | Scenarij | Vrsta | Odjeljak |
|---|---|---|---|
| S0 | miran fluid | test | — |
| S1–S3 | dim iz izvora, dim oko kugle, topao dim | specifikacija, mjerenja E1–E5 | [Odstupanja i izgled dima](#odstupanja-od-specifikacije-mjerenja-i-izgled-dima-s1s5-s9) |
| S4 | boja tone u vodi | specifikacija | isto |
| S5 | kap tinte u vodi | prikaz | [S5](#s5-kap-tinte-u-vodi-faza-d) |
| S6 | dim kroz dvije pregrade (`models/baffles.stl`) | prikaz | — |
| S7, S8 | logorska vatra: gori / tinja | prikaz | [S7 i S8](#s7-i-s8-logorska-vatra) |
| S9 | hodnik i soba | prikaz | [S9](#s9-dim-iz-hodnika-ulazi-u-sobu-faza-e) |
| S10, S11 | zmaj, čajnik | prikaz | [S10 i S11](#scenariji-s10-zmaj-i-s11-čajnik) |
| S12 | animirani zmaj | prikaz | [S12](#s12-animirani-zmaj-sa-pokretnim-izvorom-dima) |
| S13, S14 | aerotunel, crtanje dimom | prikaz | [S13 i S14](#s13-aerotunel-i-s14-crtanje-dimom) |

Scenariji za prikaz (`vizOnly`) ne mijenjaju S0–S4 ni mjerenja: sve nove grane u kodu rade samo kad ih scenarij
uključi.

## Odstupanja od specifikacije, mjerenja i izgled dima (S1–S5, S9)

### Odstupanja od specifikacije

| Šta | Specifikacija | U kodu | Zašto |
|---|---|---|---|
| Hlađenje u S3 (`coolingK`) | k = 0,5 s⁻¹ (pogl. 4.3) | 0,5 s⁻¹ u `makeScenario`; 2,5 s⁻¹ samo uz `--viz` (`applyVizSettings`, [SimConfig.cpp](../implementacija/src/SimConfig.cpp)) | Vrijednost 2,5 s⁻¹ je podešena za izgled S3 i bila je postavljena kao zadana, zbog čega su padala dva testa (`SimConfig.ParametersMatchSpecification`, `Step.S3TemperatureCoolsAndStaysBounded`). Mjerenja i testovi sada koriste vrijednost iz specifikacije. |
| Zastavica `--viz` | nema | Gaussov izvor sa šumom i pulsiranjem, MacCormack za c i θ, vorticity confinement, 800 koraka | Specifikacija ne dozvoljava mijenjanje S0–S4; sve što služi samo za izgled ide iza `--viz`. Redovi CSV-a imaju kolonu `viz`, a analiza uzima samo `viz = 0`. Bez `--viz` rezultat je bit-identičan ranijem. |
| MacCormack za brzinu uz `--viz` | — | brzina ostaje semi-Lagrange (`velocityAdvection`), MacCormack samo za c i θ | Traženo je i za brzinu; na 64³ je to proizvodilo šum veličine jedne ćelije i pruge umjesto vrtloga (vidi „Zašto je dim izgledao kao cijev“). Može se uključiti sa `--set velocityAdvection=maccormack`. |
| Scenarij S5 (kap tinte u vodi) | nema (S0–S4) | `ScenarioId::S5`, `vizOnly`: uvijek sa izmjenama iz `--viz` | Samo za vizualizaciju; nije u matrici E1–E5 (`bench/run_benchmarks.py`) ni u testu T5. |
| Opcija `noise` programa | nema | uklonjena | Punila je brzine pomoću `std::mt19937`; simulacija ne smije koristiti `std::random`. Nijedan test ni scenarij je nije koristio. |
| S4 uz `--viz` (prikaz) | puna posuda, izvor na z = 0,85 m | uz `--viz` i u `fluid_app`: voda do 4/5 (`waterLevel` 0,8, iznad poklopac), Gaussov izvor tik ispod površine (z = 0,74 m) sa brzinom prema dolje | Da se u prikazu vidi da boja pada u vodu. Bez `--viz` (mjerenja, T5) S4 je kao u specifikaciji. |
| Vrijeme koraka | sve faze 0–7 | faze 0–6; dijagnostika (faza 7) u posebnoj koloni `ms_dijagnostika` | Dijagnostika se izvršava samo svakih 10 koraka i nije dio algoritma koji se poredi između implementacija. |

### Mjerenja (faza B)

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

### Zašto je dim izgledao kao cijev (faza C)

Sve slike su projekcija koncentracije duž y-ose, I = 1 − exp(−k·Σc·h), napravljene skriptom
[viz/preview.py](../viz/preview.py) iz dumpova simulacije na 64³ (800 koraka = 4 s).

#### Prije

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

#### Šta je probano i šta je pomoglo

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

#### Poslije

Konačne `--viz` vrijednosti (`applyVizSettings` u [SimConfig.cpp](../implementacija/src/SimConfig.cpp)):
Gaussov izvor σ = 0,04 m s centrom pomaknutim za (+0,02; −0,01; 0) m, ubacivanje 10 s⁻¹, šum ±20 %,
pulsiranje ±60 % na 1 Hz, početna brzina 0,3 m/s naviše, brzina semi-Lagrange, c i θ MacCormack sa
limiterom, ε = 8, 800 koraka; za S3 još coolingK = 2,5 s⁻¹.

![S1 poslije](img/dim_poslije_S1.png)

#### Očuvanje količine dima i tinte

Ni semi-Lagrangeova ni MacCormackova advekcija ne čuvaju ukupnu količinu prenesene veličine.
Izmjereno na S5 (32³, 200 koraka, izvor ugašen poslije 0,2 s): semi-Lagrange izgubi oko 24 %
tinte, a MacCormack sa limiterom doda 30–60 %, pa bi kap vidljivo „rasla“ dok tone. Uz `--viz`
i u S5 (`conserveScalarMass`) se c i θ poslije advekcije pomnože jednim faktorom tako da je
ukupna količina ista kao prije advekcije (suma u double, pa ograničenje c ≤ 1). Poslije te
izmjene količina tinte u S5 ostaje 1,3586·10⁻³ m³ → 1,3582·10⁻³ m³ od koraka 40 do 200.

### ParaView (3D prikaz)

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

### S5: kap tinte u vodi (faza D)

![S5](img/primjeri/S5_tinta.png)

Scenarij samo za vizualizaciju (`makeScenario(ScenarioId::S5, …)` u
[SimConfig.cpp](../implementacija/src/SimConfig.cpp)); program ga uvijek pokreće kao uz `--viz`.
Kap tinte padne u akvarij sa vodom, namota se u **vrtložni prsten** koji tone i iza sebe vuče tanak rep, a na dnu se
prsten raširi u krug.

| Parametar | Vrijednost |
|---|---|
| fluid | voda, ρ = 1000 kg/m³, ν = 0 |
| posuda | napunjena do 4/5 (`waterLevel` = 0,8 m); iznad je zrak, za rješavač poklopac (vidi „Voda u S4 i S5“ u [prikaz_i_izvoz.md](prikaz_i_izvoz.md)) |
| kap | Gaussov oblak σ = 0,035 m, centar (0,52; 0,49; 0,74) m, tik ispod površine vode |
| ubacivanje | 20 s⁻¹ samo prvih 0,2 s (40 koraka), zatim izvor staje |
| početna brzina | w → −1,0 m/s u kapi, ponderisano Gaussom, dok izvor radi |
| uzgon | f_z = b·c, b = −1,5 m/s² (tinta tone) |
| šum | ±35 % na c i na ciljnu brzinu, hash od (i, j, k, korak, seed = 5) |
| advekcija | brzina semi-Lagrange; c MacCormack sa limiterom; očuvanje količine tinte |
| vorticity confinement | ε = 4 |
| trajanje i izvoz | 800 koraka (4 s), izvoz `c` svakih 4 koraka |

Zašto ovi parametri (2026-12-15): ranije (σ = 0,05, −0,6 m/s, ε = 12) tinta se kovitlala kao dim i na dnu
pravila mutan oblak. Jak vorticity confinement (ε ≥ 8) pojačava sitne vrtloge, što je dobro za dim u zraku, ali
tinta u vodi ostaje glatka. Sa ε = 4 i manjom, gušćom kapi koja brže uđe u vodu prsten ostaje uredan do dna, a
rep iza njega je tanak.

Prikaz (`SceneStyle.cpp`, `Viewer::buildWater`): tinta **upija** svjetlo, pa je tamnoplava do skoro crna, bez
sjenčenja, na svijetloj pozadini (kao fotografija eksperimenta); rijetki dijelovi su svjetlije plavi. Akvarij ima
staklene zidove sa odsjajem, zelenkaste ivice stakla, deblje dno, bistru blago tirkiznu vodu, površinu sa odsjajem
i meniskus. S4 ima isti izgled sa crvenom bojom.

```
cd implementacija
build\Release\fluid_app.exe S5 64 --impl omp                 # odbrana: odbrana\S5_kap_tinte.bat
build\Release\fluid_app.exe S5 96 --impl omp --gif tinta.gif # finije niti (~6 min na i5-9500)
```

### S9: dim iz hodnika ulazi u sobu (faza E)

Soba je zamijenjena modelom „Simple Sia's Room“ (EnyongSia, Sketchfab, CC-BY-4.0,
[implementacija/models/soba/simple_sias_room.glb](../implementacija/models/soba/simple_sias_room.glb)).
Lijevo od zida sa vratima je dodan hodnik; na njegovom kraju, iza zadnjeg zida sobe, stoji kanta iz
koje izlazi topao dim. Dim se digne do plafona hodnika, ispuni gornji dio hodnika, prelije se kroz
resetku iznad vrata i gornji dio otvora vrata u sobu i tamo se rasiri ispod plafona.

#### Kako je napravljeno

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

#### Parametri S9 ([SimConfig.cpp](../implementacija/src/SimConfig.cpp))

Termalni uzgon kao u S3 (α = 0,3, β = 4, hladjenje 0,3 s⁻¹ da dim ostane topao do vrata), Gaussov izvor
σ = 0,03 m iznad kante, brzina 0,35 m/s naviše, šum ±20 %, pulsiranje ±40 % na 1 Hz, MacCormack za dim,
vorticity confinement ε = 6, 2400 koraka (12 s), izvoz svakih 5 koraka.
Pritisak: crno-crveni SOR (ω = 1,8, 40 iteracija); dug i uzak hodnik je za Jacobija sa 80 iteracija
predaleko (pritisak ne stigne s kraja na kraj hodnika).

Usput je ispravljena greska u izvoru: `inflowU`/`inflowV` su postojali u konfiguraciji (stari S9 ih je
koristio), ali se nisu primjenjivali; izvor je mijenjao samo w i samo kad je `inflowSpeed` ≠ 0
(test `GaussianSource.HorizontalInflowPushesUAndV`). Test `SimConfig.ParseScenario` je ocekivao da S9 ne
postoji; sad provjerava S10. Novi test `S9Room.SourceIsInCorridorAndDoorConnectsToRoom`.

#### Pokretanje i prikaz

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

## Scenariji S10 (zmaj) i S11 (čajnik)

Pokretanje (iz `implementacija/`, jer su putanje modela relativne):

    build\Release\fluid_serial.exe S10 64 --export on --export-dir output/zmaj      # N = 64 je dovoljno (96 je sporije)
    build\Release\fluid_serial.exe S11 64 --export on --export-dir output/cajnik

(1400 koraka = 7 s je podrazumijevano za obje scene; izvoz svakih 5 koraka.)

Prikaz:

- ParaView: `src/paraview_zmaj_cajnik.py` (Run Script; podesi `SOURCE`, i folder i ime fajla, npr.
  `output/cajnik/fluid_S11_N64.pvd`). Model je obojen, a dim se crta kao **volumen** direktno iz polja `c`
  (na N = 64 to je 65³ tačaka): prozirna para sa sjenčenjem (`SHADE`), bez slojeva i bez gušće mreže. Gustina
  se podešava sa `DENSITY`. Keš geometrije za animaciju je isključen. Kod zmaja je svjež dim narandžast
  (vatra) i blijedi u sivo (`FIRE = True`; vidi *Vatra kod zmaja*). Ranija verzija sa 14 iso slojeva na
  129³, numpy zaglađivanjem i kešom svih frejmova je trošila i preko 10 GB RAM-a i učitavala se frejm po frejm.
  Skripta prikaže zadnji korak i u Python Shell ispiše opseg `c`.
- Video bez ParaView-a: `python viz/render_zmaj_cajnik.py implementacija/output/zmaj/fluid_S10_N96.pvd --video zmaj.mp4`
  (treba `pip install vtk`, i ffmpeg za .mp4).
- Stare skripte (`paraview_plume.py`, `paraview_plume_v2.py`) i dalje rade; model crtaju sivo iz `obstacle.stl`.

### S10: zmaj

`models/zmaj.stl` (Stanford dragon, 40k trouglova), u fajlu zaokrenut za 45° oko z: glava gleda prema uglu
(+x, +y) kutije. Tako ispred usta ima ~0,45 m mjesta iako je zmaj ~25 % veći nego ranije (`size` 0,76
dijagonalno; ranije 0,68 duž x), a kamera u skriptama (sa strane +x, −y) ga vidi tačno iz profila.

- **Izvor je na izlazu iz usta**, između vrhova vilica. Dublje u ustima ne ide: na N = 64 su usta široka
  svega ~3 ćelije, pa bi mlaz zapeo i dim bi se dizao oko glave.
- **Kratak usmjeren mlaz** (`jetLength = 0.04`, `jetSpread = 3`): na prva 4 cm ciljna brzina (0,75 m/s; ranije 0,6) važi
  duž ose usta, a širina raste od σ = 2,2 cm do 4σ. Bez toga numerička difuzija na N = 64 mlaz za par cm
  pretvori u loptu, koja se onda diže oko glave. Ranije je ovaj dio bio 10 cm dug i davao ravnu, glatku cijev.
- **Dah u naletima** (`gustAmplitude = 0.9`, 1,2 Hz): količina dima, toplote i brzina se mijenjaju zbirom tri
  sinusa nesamjerljivih frekvencija (0 – 1,9×), pa mlaz ima zadebljanja i vrtložne prstenove različite
  veličine umjesto jednolične cijevi.
- **Njihanje mlaza** (`wobbleAngle = 0.4`, 0,8 Hz): smjer mlaza se sporo i nepravilno naginje (do ~20°), pa se
  mlaz povija.
- **Jezgro nije zasićeno, dim je obimniji**: izvor je širi i rjeđi (`sigma` 2,6 cm umjesto 1,6, `smokeRate` 28
  umjesto 40), pa u jezgru `c` ne stoji na 1 (bijela cijev) i naleti se vide; dima je ~3× više nego u
  prvobitnoj sceni.
- **Uvis kad uspori**: dim ne tone (`alpha = 0`), a toplota (`thetaRate` 24, `beta` 5, hlađenje 0,5 s⁻¹) ga
  savije uvis kad mlaz uspori. `vorticityEps` 14 (ranije 10).
- **Oči**: žuto-narandžasta šarenica sa uskom zjenicom (vidi *Boje modela*).

### S11: čajnik

`models/cajnik.stl` (Utah teapot, zatvorene rupe). Para izlazi iz otvora sipke duž ose sipke (gore i malo od
tijela).

- **Brži, ali gladak start** (`rampTime = 0.5 s`, ranije 1,2 s): para se vidi iznad sipke već poslije ~0,5 s,
  a ne "puca" kao kad je izvor od prvog koraka radio punom snagom.
- **Brzina i visina**: 0,7 m/s na izlazu (ranije 0,45), uzgon `beta` 2,4 (ranije 1,8) i sporije hlađenje
  (0,7 s⁻¹ umjesto 1,0), pa se pramen diže otprilike do dvostruke visine čajnika, ali ne kao krut stub.
- **Više pare**: `smokeRate` 60 (ranije 45), `sigma` 2 cm (ranije 1,8).
- **Nemiran pramen**: šum ±40 %, nepravilni naleti (`gustAmplitude` 0,35, 1,1 Hz) i blago njihanje (`wobbleAngle`
  0,25, 0,45 Hz). `vorticityEps` 12 (ranije 16, što je davalo sitne oštre listove koji su se vidjeli kao slojevi).

### Novi parametri izvora (samo S10, S11; ostale scene se ne mijenjaju)

| parametar | `--set` ključ | značenje |
|---|---|---|
| `gaussian.rampTime` | `rampTime` | [s] dotok dima, toplote i ciljna brzina rastu od 0 do pune vrijednosti (smoothstep); 0 = isključeno |
| `gaussian.jetLength`, `jetSpread` | `jetLength`, `jetSpread` | [m] usmjeren mlaz: ciljna brzina važi i duž ose mlaza na toj dužini (težina opada kosinusom od 1 do 0), širina raste od σ do σ·(1 + jetSpread); dim se dodaje samo oko izvora; 0 = isključeno |
| `gaussian.pulseInflow` | `pulseInflow` | 1: puls mijenja i ciljnu brzinu (dah u naletima), ne samo količinu dima; nijedna scena ga ne koristi, a zmaj ga dobije sa `--set pulseInflow=1 --set pulseAmplitude=1.5` |
| `gaussian.gustAmplitude`, `gustFrequency` | `gustAmplitude`, `gustFrequency` | nepravilni naleti: dotok dima, toplote i ciljna brzina se množe sa `max(0, 1 + A (0.55 sin(2πft) + 0.30 sin(2π·2.13ft + 1.7) + 0.15 sin(2π·4.37ft + 4.1)))`; 0 = isključeno |
| `gaussian.wobbleAngle`, `wobbleFrequency` | `wobbleAngle`, `wobbleFrequency` | [rad], [Hz] njihanje: smjer ciljne brzine se naginje od ose izvora u dva okomita smjera (različite frekvencije), veličina ostaje ista; tada se zadaju sve tri komponente brzine; 0 = isključeno |
| `smokeDecay` | `smokeDecay` | [1/s] `c *= 1 - k dt` u svakom koraku (blijeđenje); 0 = isključeno |

`pulseAmplitude > 1` je sada dozvoljen: puls je `max(0, 1 + A sin(2πft))`, pa izvor dio perioda miruje
(ranije bi dao negativan dotok). Za postojeće scene (A ≤ 0,7) se ništa ne mijenja.

Primjer podešavanja bez ponovnog prevođenja: `fluid_serial S11 96 --export on --set inflowSpeed=0.35 --set smokeDecay=0.5`.

### Boje modela

`tools/prepare_zmaj_cajnik.py` uz `.stl` (za rješavač) piše i `models/zmaj_boja.vtp` i `models/cajnik_boja.vtp`:
istu mrežu sa glatkim normalama i bojom po vrhu (niz `rgb`, 0–255).

- zmaj: leđa tamnozelena, trbuh i donja strana zlatno-smeđa, rogovi, šiljci, kandže i zubi boje kosti
  (tanki dijelovi), unutrašnjost usta tamnocrvena; **oči** dodaje `tools/add_zmaj_oci.py` (vidi ispod);
- čajnik: crvena glazura (svjetlija gore), zlatno dugme na poklopcu i zlatni rub, tamna ručka.

Opterećenje za ParaView je isto kao za sivu mrežu: isti broj trouglova (~40 000 i ~6 500), bez tekstura i
bez mape boja (`MapScalars = 0`, `InterpolateScalarsBeforeMapping = 0`, isto kao soba u `paraview_room.py`).
Rješavač boje ne koristi.

#### Oči zmaja

Na mreži od ~40 000 trouglova svako oko (izbočina ispod velikog roga) ima svega ~15 vrhova, pa bi bojenje vrhova
dalo mrlju. `tools/add_zmaj_oci.py` zato u `models/zmaj_boja.vtp` na mjesto svake izbočine doda malu glatku kuglu
(~4 500 trouglova po oku) sa bojom po vrhu: žuto-narandžasta šarenica, uska uspravna zjenica, taman rub. Skripta je
idempotentna (stare oči prvo ukloni) i provjerava da se ograđujući kvadar modela ne mijenja, pa ParaView skripta i
`viz/render_zmaj_cajnik.py` postavljaju model isto kao ranije. Poslije `tools/prepare_zmaj_cajnik.py` (koji ponovo
piše `zmaj_boja.vtp`) treba je ponovo pokrenuti: `python tools/add_zmaj_oci.py`. Rješavač oči ne vidi (koristi
`zmaj.stl`).

#### Vatra kod zmaja

Dim i toplota izlaze zajedno iz usta (`thetaRate / smokeRate = 24 / 28`), dim se ne hladi, a toplota se hladi
(`coolingK`), pa je odnos `theta / c` "starost" dima: ~1 tik iz usta, pa pada. ParaView skripta (Programmable
Filter, numpy) iz toga računa udio vatre `f` (0 ispod `FIRE_START = 0.55`, 1 iznad `FIRE_FULL = 0.92`, glatko
između) i dijeli dim na dva volumena: **vatra = c·f** (crveno → narandžasto → žuto po gustini, bez sjenčenja,
pa "svijetli") i **dim = c·(1 − f)** (sivo, malo tamnije, sa sjenčenjem). Zbir je tačno `c`, pa se ukupna
količina i oblik dima ne mijenjaju. Treba `theta` u izvozu (uz `--viz`/S10 se izvozi sam); bez nje skripta crta
običan sivi dim. Dva obična volumena su namjerno: ParaView-ova opcija za zasebnu prozirnost (2 komponente) u
VTK-u uzima jedinicu prozirnosti iz druge komponente, pa bi dim ispao skoro nevidljiv. Isto radi
`viz/render_zmaj_cajnik.py` (`--no-fire` isključuje).

### Modeli i sidra

- Modeli se prave skriptom `tools/prepare_zmaj_cajnik.py` (centar kvadra u 0, najveća dimenzija 1, z gore;
  zmaj još zaokrenut za `DRAGON_YAW_DEG = 45`). Skripta je deterministička: isti ulaz daje bit-po-bit iste
  `.stl` fajlove.
- Izvor dima je u `makeScenario()` zadan kao `centar + size * sidro`, pa ako mijenjaš `--mesh-size/--mesh-pos`,
  pomjeri i izvor (`--set cx=.. cy=.. cz=..`). `--mesh-rotz` za ove scene ne koristiti (sidro to ne prati).
- Ostale scene nisu mijenjane (izlaz S1–S4 i S9 provjeren bit-po-bit; uz `gustAmplitude = 0` i
  `wobbleAngle = 0` izvor radi tačno kao ranije).

## S7 i S8: logorska vatra

Oba scenarija služe samo za vizualizaciju (`vizOnly`) i nisu dio specifikacije. S0–S4 i mjerenja ostaju nepromijenjeni: nove grane u kodu (naleti i profil vjetra) rade samo kad su `tunnel.gustAmplitude` ili `tunnel.profileHeight` veći od nule, a to imaju samo S7 i S8.

| S7: vatra gori | S8: vatra tinja |
| --- | --- |
| ![S7](img/kamp_S7.png) | ![S8](img/kamp_S8.png) |

- **S7:** noć. Plamen izlazi iz procjepa između polusagorjelih panjeva i prelazi u dim. Dim se diže, a vjetar ga savija i nosi. Svjetlo vatre treperi zajedno sa plamenom i obasjava kamenje, pepeo i tlo.
- **S8:** vlažna drva tinjaju. Plamena nema, žar svijetli u drvu, a svjetlo vatre je slabo i mirno. Iz procjepa izlazi gust dim koji se ohladi, postane teži od zraka i vuče se nisko po tlu niz vjetar.

Model: **"Camp fire"** autora **Joe** ([Sketchfab](https://sketchfab.com/3d-models/camp-fire-abff5851ea734cbfa2d9a025425ae5b9), [autor](https://sketchfab.com/jhepic)), licenca [CC-BY-4.0](http://creativecommons.org/licenses/by/4.0/). Model nije naš i autor mora biti naveden (vidi `models/logorska_vatra/license.txt`).

> This work is based on "Camp fire" (https://sketchfab.com/3d-models/camp-fire-abff5851ea734cbfa2d9a025425ae5b9) by Joe (https://sketchfab.com/jhepic) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

### Šta je bilo pogrešno u starom S7/S8

- S6, S7 i S8 su učitavali `models/baffles.obj` i `models/camp.obj`, kojih nema u repou. Na svježem klonu su odmah završavali greškom. S6 sada koristi `baffles.stl`, a S7/S8 novi model.
- U starom `camp.stl` izvor dima bio je ispod tla, a kamp je bio zatvorena kutija, pa se dim skupljao pod plafonom.

### Kako je napravljeno

| Dio | Gdje | Šta radi |
| --- | --- | --- |
| Priprema modela | [tools/prepare_logorska_vatra.py](../implementacija/tools/prepare_logorska_vatra.py) (numpy, Pillow) | Iz glTF-a sa Sketchfaba (`models/camp_fire`) pravi `models/logorska_vatra`: koliziju, mrežu za prikaz, teksture i `.vtp` za ParaView. Krug kamenja je prečnika 0,5 m, leži na podu kutije, a sredina mu je na (0,30; 0,50). |
| Kolizija | `kolizija.stl` | Svi zatvoreni dijelovi modela: 31 kamen, 3 panja i 8 grančica. Ravna ploča pepela nije zatvorena i leži na tlu, pa se samo crta. Zapremina mreže 0,00312 m³ poklapa se sa uzorkovanom na 64³ (0,00315 m³). |
| Prikaz | `prikaz.bin`, isti format kao animirani zmaj (S12) | Jedan uzorak, dva materijala: model vatre i šumsko tlo. `fluid_app` ga crta istim kodom kao zmaja (`SceneStyle::animatedDir`). |
| Žar | `textures/vatra.jpg` | Emisiona tekstura iz glTF-a je tamna (u glTF-u se samo dodaje osnovnoj boji). Alat je pojača i "upeče" u osnovnu boju, pa pukotine u drvu svijetle narandžasto i u mraku. |
| Tlo | `textures/tlo.jpg`, proceduralno | Tamna zemlja, borove iglice, grančice, kamenčići, suho lišće i mahovina dalje od vatre, a pepeo i gar oko kruga. Teksturisani krug poluprečnika 0,8 m nastavlja se tamnim tlom do 6 m, pa scena ne izgleda kao maketa. Nebo je iste tame kao daleko tlo, pa između njih nema linije. |
| Noć i svjetlo vatre | `SceneStyle::night`, `fireLight` (fluid_app), `fire_light` (render skripta) | Jednobojno tamno nebo, iste tame kao tlo u daljini, pa se ne vidi linija horizonta. Plavkasta mjesečina (70 % običnih svjetala) i tačkasto narandžasto svjetlo u vatri koje slabi sa udaljenošću. U S7 jačina prati količinu vatre u frameu (Σ vatra / izglađeni maksimum), pa svjetlo treperi sa plamenom. U S8 je stalno i slabo, nisko u žaru, da ne obasja gusti dim iz neposredne blizine. |
| Vatra | Gaussov izvor | U procjepu između panjeva, na sredini žara (težišni centar emisione teksture). Treperenje plamena su brzi nepravilni naleti (`gustAmplitude`, 2,2 Hz) i njihanje (`wobbleAngle`). |
| Vjetar | aerotunel iz S13 ([Pressure.cpp](../implementacija/src/Pressure.cpp)) | Ulaz kroz zid x = 0 i izlaz kroz x = 1, bez pruga boje, pa dim napušta kutiju. |
| Profil vjetra | `tunnel.profileHeight`, novo | U(z) = U · min(1, z / H)^0,35, sa H = 0,35 m. To je prizemni sloj: u S7 je ~0,18 m/s na z = 5 cm, ~0,23 m/s na 10 cm, a puna brzina 0,35 m/s od 35 cm naviše. Isti profil je na ulazu i izlazu, pa je protok kroz oba zida isti. |
| Naleti vjetra | `tunnel.gustAmplitude`, novo | U(t) se množi istom funkcijom kao naleti izvora (tri nesamjerljive frekvencije, osnovna 0,18 Hz). |
| Izlaz dima u prikazu | `SceneStyle::fadeOutletX`, `fade_x`, `FADE_X` | Pred zidom x = 1 dim se postepeno prozire (S7 od 0,88, S8 od 0,78), da se ne vidi ravna ivica gdje nestaje. Mijenja se samo prikaz, a ne podaci simulacije. |

#### Parametri

| | S7 (gori) | S8 (tinja) |
| --- | --- | --- |
| uzgon fz = −α·c + β·θ | α = 0, β = 8 | α = 0,9, β = 4 |
| hlađenje k | 2,0 s⁻¹ (kratki plamen, pa dim) | 2,0 s⁻¹ |
| `smokeRate` / `thetaRate` | 28 / 24 (θ/c ≈ 0,86 → vatra u prikazu) | 45 / 21 |
| izvor | σ = 3,0 cm, 0,35 m/s naviše | σ = 3,4 cm, 0,15 m/s |
| blijeđenje dima | 0,20 s⁻¹ | 0,04 s⁻¹ (gust dim dugo ostaje) |
| vjetar | 0,35 m/s, naleti ±45 % | 0,30 m/s, naleti ±35 % |
| vorticity confinement | ε = 10 | ε = 8 |
| trajanje | 1600 koraka = 8 s | 1600 koraka = 8 s |

Zajedničko: crveno-crni SOR (ω = 1,8, 40 iteracija), brzina semi-Lagrange, dim i θ MacCormack. `conserveScalarMass` je isključen, jer dim izlazi kroz zid.

U S8 se plamen ne crta (ni tipkom F). U jezgru izvora dim se zasiti (c = 1), pa θ/c tamo raste i formula za vatru (kao kod zmaja) bi pokazala plamen kojeg kod vatre koja tinja nema.

**Zašto se dim u S8 spušta.** Izvor ubacuje c i θ zajedno, pa se odnos θ/c mijenja samo hlađenjem (i blijeđenjem). Sila mijenja znak kad je β·θ = α·c, tj. poslije

t\* ≈ ln(β · θ₀/c₀ / α) / k = ln(4 · 0,47 / 0,9) / 2 ≈ 0,37 s

Do tada se dim digne nekoliko centimetara, a zatim tone i širi se po tlu. U S7 je α = 0, pa dim nikad ne postaje teži od zraka.

### Pokretanje

```
fluid_app S7 64 --impl omp                     # prozor: simulacija i prikaz uživo (F vatra, P mreža poda)
fluid_app S8 64 --impl omp

fluid_serial S7 64 --impl omp --export on --export-dir output/kamp
python viz/render_zmaj_cajnik.py implementacija/output/kamp/fluid_S7_N64.pvd --video kamp.mp4
```

ParaView: u `implementacija/src/paraview_zmaj_cajnik.py` postavi `SOURCE` na `fluid_S7_N64.pvd` ili `fluid_S8_N64.pvd`. Scena se prepoznaje iz imena fajla, a model se crta iz `vatra.vtp` i `tlo.vtp` sa teksturama.

Parametri koji se mogu mijenjati sa `--set` (pored postojećih, npr. `beta`, `alpha`, `smokeRate`, `cx`):

- `tunnelSpeed`: brzina vjetra, npr. `--set tunnelSpeed=0.6` za jak vjetar;
- `windGust`, `windGustFrequency`: naleti (`windGust=0` daje stalan vjetar);
- `windProfileHeight`, `windProfileExponent`: debljina i oblik prizemnog sloja (`windProfileHeight=0` daje istu brzinu na svim visinama, kao u S13).

Generisani fajlovi su u repou, pa izvorni model za pokretanje nije potreban. Za ponovnu pripremu (npr. druge teksture ili tlo) raspakuj preuzeti zip sa Sketchfaba u `implementacija/models/camp_fire` i pokreni `python tools/prepare_logorska_vatra.py` (treba `numpy` i `pillow`). Alat na kraju ispiše sidro vatre. Ako se postavljanje promijeni, isto sidro treba upisati u `setupCamp()` u [SimConfig.cpp](../implementacija/src/SimConfig.cpp).

### Testovi

| Test | Šta provjerava |
| --- | --- |
| `S7S8Camp.ModelOnFloorAndFireSourceOnTheLogs` | Kolizija se učita, leži na podu, krug je prečnika 0,5 m i stane u kutiju. Izvor je u slobodnom prostoru, a drva su najviše 4 cm od njega. S13 nema naleta ni profila. |
| `S7S8Camp.TexturedModelLoads` | `prikaz.bin` se učita istim čitačem kao zmaj: jedan uzorak, dva materijala, obje teksture postoje. |
| `S7S8Camp.WindProfileAndFluxBalance` | Brzina na ulazu ne opada s visinom, a iznad prizemnog sloja je puna. Tok kroz ulaz jednak je toku kroz izlaz i kroz ravni x = const. |
| `S7S8Camp.WindGustsVaryButStayPositive` | Naleti mijenjaju brzinu vjetra (ispod 0,8·U i iznad 1,2·U), ali ona nikad nije negativna. |

## S12: animirani zmaj sa pokretnim izvorom dima

Scenarij samo za vizualizaciju (nije dio mjerenja; S1–S3 i benchmark se ne mijenjaju). Zmaj izvodi animaciju
napada dahom (usporenu 2×): propne se, otvori usta, zamahne glavom ~100° i zatvori usta. Dim i vatra izlaze iz
usta samo dok su otvorena, a mlaz prati glavu.

### Model i izvor

- **Model:** "Fatalis" (https://sketchfab.com/3d-models/fatalis-8ef30ab4d0e34c74ab1df461ef43eb4c),
  autor **sharksly** (https://sketchfab.com/sharksly), licenca **CC-BY-4.0**
  (http://creativecommons.org/licenses/by/4.0/).
- Postavljač na Sketchfab-u navodi da model nije njegov i da potiče iz igre *Monster Hunter Riders (JPN)*.
  Model **nije naš**; koristimo ga samo kao prepreku i za prikaz. Vidi `implementacija/models/fatalis/license.txt`.
- Animacija: `mo_0077_btl_0005` (82 frejma, 24 fps = 3.4 s; u simulaciji 6.8 s).

### Pokretanje

```
cd implementacija
build\Release\fluid_app.exe S12 64 --impl omp            # racuna i prikazuje (1700 koraka = 8.5 s)
build\Release\fluid_app.exe --play output\fluid_S12_N64.pvd   # pusti vec izvezeno
build\Release\fluid_serial.exe S12 64 --impl omp --export on   # samo racun + .vti/.pvd
```

Parametri koji se mogu mijenjati bez prevođenja (`--set kljuc=vrijednost`): `mouthSpeed` (brzina mlaza, m/s),
`openStart`, `openFull` (od koje otvorenosti usta dim kreće / ide punom snagom), nalet vatre `burstGain`,
`burstSmoke`, `burstSpeed`, `burstTime`, hlađenje `coolingK`, te svi parametri Gaussovog izvora kao u S10
(`smokeRate`, `thetaRate`, `sigma`, `jetLength`, `gustAmplitude`, ...).

**Nalet vatre:** kad se usta prvi put otvore (t ≈ 2 s), dotok toplote je 4×, dima 2.5×, a brzina mlaza 1.6×
veća, pa se to smiruje (eksponencijalno, 0.6 s). U prikazu je vatra ono gdje je toplote mnogo u odnosu na dim,
pa dah krene kao jak plamen; hlađenje je brže nego u S10 (`coolingK` 1.1), pa plamen dalje od usta prelazi u sivi dim.

### Snimanje (video / GIF)

```
build\Release\fluid_app.exe --play output\fluid_S12_N64.pvd --video zmaj.avi           # AVI (Motion-JPEG), 30 fps
build\Release\fluid_app.exe --play output\fluid_S12_N64.pvd --video zmaj.mp4           # MP4 ako je ffmpeg na PATH-u
build\Release\fluid_app.exe --play output\fluid_S12_N64.pvd --gif zmaj.gif --orbit 10  # GIF, kamera se okreće
```

Bez dodatnih biblioteka: GIF i AVI piše `src/render/MovieWriter.cpp` (JPEG pravi VTK). AVI se otvara u VLC-u,
Windows playeru i PowerPointu. Opcije: `--gif-scale 0.5` (veličina GIF-a), `--gif-step 2` (svaki drugi frame),
`--orbit D` (stepeni/s), `--camera 1-4`, `--no-hud` (bez teksta), `--no-floor`, `--size W H`, `--fps F`.
U prozoru: **V** video, **G** GIF, **S** slika.

### Kontrole u prozoru (H prikazuje sve)

Space play/pauza · ← → frame · Home/End · + − brzina · L petlja · 1–4 kamere · R reset · O okretanje ·
F vatra · M model · P pod · B okvir · [ ] gustina dima · C bez HUD-a · S slika · V video · G GIF · Q izlaz

### Kako radi

1. **Priprema (jednom, Blender 3.3):** `implementacija/tools/prepare_fatalis.py`

   ```
   "C:\Program Files\Blender Foundation\Blender 3.3\blender.exe" -b --python tools/prepare_fatalis.py
   ```

   čita `models/fatalis/scene.gltf` (raspakovan `models/fatalis.zip`) i piše `models/fatalis_anim/`:
   - `kolizija_NNNN.stl` – tijelo za solver, 12 uzoraka po sekundi simulacije, već u koordinatama kutije.
     Mreža iz igre nije zatvorena, a voxelizer unutrašnjost određuje brojem namotaja, pa se rupe svakog dijela
     zatvore i tijelo spoji voxel remesh-om. (Remesh bez zatvaranja rupa daje zatvorenu, ali **šuplju** ljusku.)
     Krila nisu u koliziji (membrana je tanja od ćelije), samo se crtaju.
   - `usta.csv` – po uzorku: izvor (malo unutar usta), smjer usta, otvorenost 0–1.
   - `prikaz.bin` – mreža za prikaz (sa krilima i teksturama), položaji tačaka za svaki uzorak.
   - `meta.txt`, `textures/`.

2. **Solver** (`FluidSolver::updateAnimation`, prije izvora u svakom koraku):
   - kad vrijeme pređe u novi uzorak (svakih ~17 koraka), prepreka se ponovo prenese na mrežu; ćelije koje
     tijelo zauzme gube dim, toplotu i pritisak, a brzina na zatvorenim stranicama je 0. Brzina zida se ne
     zadaje (pokret je usporen);
   - izvor (Gaussov, kao u S10) se svaki korak pomjeri u usta (linearna interpolacija između uzoraka), ciljna
     brzina mlaza ide duž ose usta, a dotok dima/toplote i brzina se množe sa smoothstep(openStart, openFull,
     otvorenost);
   - ćelije izvora se traže samo u kvadru oko izvora (ista lista kao pretraga cijele mreže, test
     `GaussianSource.BoundedSearchFindsAllCells`), pa ponovna izgradnja svaki korak košta malo (~2 % koraka).

3. **Prikaz** (`fluid_app`): umjesto sive prepreke crta se `prikaz.bin` sa teksturama, u položaju za vrijeme
   prikazanog frame-a (interpolacija između uzoraka). Kamera i vatra kao u S10.

### Ograničenja

- Pri N = 64 zmaj je tanak u odnosu na ćeliju (h = 1.6 cm): potpuno punih ćelija ima malo, tijelo zaustavlja zrak
  uglavnom preko djelimičnih stranica (Fraction). Usta su otvorena ~4 ćelije.
- Krila ne guraju zrak; tijelo ga ne gura aktivno (nema brzine zida), samo mu stoji na putu.
- Izvoz za ParaView (`obstacle.stl`) sadrži samo prvi uzorak; ParaView skripte ne prikazuju pokretnog zmaja.

### Testovi

`S12AnimatedDragon.*` u `implementacija/tests/test_viz.cpp`: učitavanje i interpolacija traga usta, prepreka se
mijenja i dim izlazi kad su usta otvorena, u svakom uzorku sa otvorenim ustima izvor i prostor ispred njih su
slobodni a tijelo puno, mreža za prikaz se poklapa sa simulacijom; S12 je i u testu OpenMP = serijski.

## S13 aerotunel i S14 crtanje dimom

Oba scenarija služe samo za vizualizaciju i nisu dio specifikacije. Scenariji S0–S4 i mjerenja ostaju nepromijenjeni: sve nove grane u kodu rade samo kad je `cfg.tunnel.enabled` ili `UserSource::active`.

### S13 — aerotunel (Kármánova vrtložna staza)

Stub prečnika D = 0.1 m stoji od poda do plafona u struji zraka U = 1 m/s. Iza stuba se vrtlozi naizmjenično odvajaju sa jedne i druge strane. Frekvencija tog odvajanja je f = St · U / D, gdje je Strouhalov broj St ≈ 0.2 za kružni stub u širokom opsegu Reynoldsovog broja.

#### Kako je napravljeno

| Dio | Gdje | Šta radi |
| --- | --- | --- |
| Ulaz i izlaz | `applyBoundaries` ([src/Pressure.cpp](../implementacija/src/Pressure.cpp)) | Na zidovima x = 0 i x = 1 brzina se postavlja na `U(t)` za svaku fluidnu ćeliju uz zid. `U(t)` raste glatko od 0 do U za 0.3 s. Ulaz je jednak izlazu, pa Neumannov problem pritiska ostaje saglasan. Projekcija mijenja samo unutrašnje stranice, pa zadana vrijednost ostaje. |
| Divergencija | `computeDivergence` | Na zidovima x udio otvorenosti `au` ostaje 0, zbog Laplasijana pritiska (Neumann). U toku kroz te stranice ipak se računa sa udjelom 1. |
| Stub | `MeshObstacle::stretchZ` ([src/Mesh.cpp](../implementacija/src/Mesh.cpp)) | Ugrađeni `builtin:cylinder` razvučen je po z na visinu 0.998 m. Pomjeren je 5 mm od sredine po y, da simetrija ne odgodi odvajanje vrtloga. |
| Pruge boje | `injectTunnelDye` ([src/Source.cpp](../implementacija/src/Source.cpp)) | U prve dvije kolone ćelija postavlja c = 1 u 12 niti (razmak 8 cm), u tankom listu \|z − 0.5\| < 2.5 cm. Odozgo se vidi kao 2D dimne niti. |
| Advekcija | konfiguracija S13 | MacCormack za brzinu i dim: manja numerička viskoznost, pa vrtlozi prežive. Bez vorticity confinementa, da frekvencija ostane fizička. |
| Sonda | `fluid_serial --probe`, [src/Probe.cpp](../implementacija/src/Probe.cpp) | Svaki korak upisuje `t,u,v,w` u tački (0.55, 0.5, 0.5). Za frekvenciju se odbacuje prelazni period (prve 2 s), oduzima srednja vrijednost i mjeri razmak prolazaka kroz nulu. |

#### Rezultat (N = 64, 1000 koraka = 5 s)

```
fluid_serial S13 64 --impl omp --probe sonda.csv
Sonda (0.550, 0.500, 0.500): frekvencija v = 1.815 Hz (6 prolazaka, amplituda 0.680 m/s)
Strouhal: St = f D / U = 1.815 * 0.100 / 1.000 = 0.181 (eksperiment za stub: ~0.2)
```

- Izmjereno je St = 0.18, a eksperimentalno je ~0.2. Razlika od ~10 % je očekivana:
  - stub je širok samo 6.4 ćelije;
  - zidovi kutije zatvaraju 10 % presjeka (blokada);
  - numerička viskoznost na N = 64.
- Max |div u| je ≤ 1e-2 tokom cijele simulacije, a CFL ≤ 0.66.
- Prve ~3 s staza je pravilna. Poslije toga trag prelazi u 3D turbulenciju, što je fizički očekivano pri ovom Re.

#### Pokretanje

```
fluid_app S13 64 --impl omp                       # prozor: simulacija i prikaz uživo
fluid_serial S13 64 --impl omp --probe sonda.csv  # samo brojevi: frekvencija i Strouhal
fluid_serial S13 64 --set tunnelSpeed=1.5 --probe s.csv   # druga brzina: f treba porasti ~1.5x
```

Parametri koji se mogu mijenjati sa `--set`:

- `tunnelSpeed`
- `dyeSpacing`
- `dyeWidth`

Tačka sonde se zadaje sa `--probe-at x,y,z`.

### S14 — crtanje dimom

Prazna kutija bez izvora. U `fluid_app` tipka **D** uključuje način crtanja: lijevi klik i vučenje dodaju dim i toplotu ispod kursora, a pokret miša gura zrak u tom smjeru. Topao dim se diže, hladi i polako blijedi (`smokeDecay`), pa se platno samo čisti. Prikaz je kao kod zmaja: svježe je vatra, staro je dim.

#### Kako je napravljeno

- **`UserSource`** ([include/FluidSolver.h](../implementacija/include/FluidSolver.h)): Gaussov oblak poluprečnika 3.5 cm.
  - U svakom koraku dodaje `c += g · 30 · dt` i `theta += g · 26 · dt`, oboje najviše do 1.
  - Brzinu na stranicama privlači ka brzini miša: `u += g · push · (vel − u)`.
  - Primjenjuje se u fazi izvora (`applyUserSource`), samo u kvadru oko oblaka.
- **Viewer:** u načinu crtanja lijevo dugme ne okreće kameru. Tačka u prostoru je presjek zrake kroz kursor sa ravni kroz fokus kamere, okomitom na pravac gledanja. Zato kamera određuje dubinu na kojoj se crta: okreni kameru, pa crtaj u drugoj ravni.
- **fluid_app:**
  - Brzina četkice je pomak miša podijeljen vremenom. Smanjuje se faktorom 0.6 (simulacija ide sporije od stvarnog vremena), izglađuje i ograničava na 1.5 m/s.
  - Kad miš stoji, četkica samo dodaje dim, bez guranja.
  - Nit simulacije preuzima četkicu (pod mutexom) prije svakog koraka.
- **Bez kraja:** S14 ima 100000 koraka. Kad se popuni `--max-ram`, `FrameStore::dropOldest` izbacuje najstarijih 10 % frejmova, pa prikaz uživo nikad ne stane.
- Crtanje radi i u drugim scenarijima dok simulacija računa. Na primjer, u S13 se može dodati boja u struju iza stuba.

#### Pokretanje

```
fluid_app S14 64 --impl omp                       # D, pa lijevi klik + vuci
fluid_app S14 64 1600 --impl omp --demo-brush --gif crtanje.gif   # bez miša: četkica sama crta osminku
```

### Testovi

| Test | Šta provjerava |
| --- | --- |
| `Probe.EstimatesFrequencyOfNoisySine` | Frekvencija i amplituda sinusa sa prelaznim periodom. |
| `S13WindTunnel.CylinderSpansFullHeight` | Stub ima isti broj čvrstih ćelija u svakom sloju po z. |
| `S13WindTunnel.DyeStripesAtInlet` | 12 pruga u prve dvije kolone, i nema boje izvan lista. |
| `S13WindTunnel.InflowEqualsOutflowAndMassIsConserved` | Tok kroz ulaz = U · površina = tok kroz izlaz = tok kroz ravni x = 1/4, 1/2, 3/4. Iza stuba je brzina manja (trag). |
| `S14UserSource.PaintsSmokeOnlyWhileActiveAndPushesFlow` | Bez četkice nema dima. Sa četkicom dim je kod nje, c ∈ [0, 1] i zrak se gura. Kad je četkica puštena, ukupni dim opada. |
| `OpenMP.SerialAndOmpGiveIdenticalFields` | Dodan slučaj S13: serijski i OpenMP rezultat su identični bit po bit. |

