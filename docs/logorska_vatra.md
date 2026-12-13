# S7 i S8: logorska vatra

Oba scenarija služe samo za vizualizaciju (`vizOnly`) i nisu dio specifikacije. S0–S4 i mjerenja ostaju nepromijenjeni: nove grane u kodu (naleti i profil vjetra) rade samo kad su `tunnel.gustAmplitude` ili `tunnel.profileHeight` veći od nule, a to imaju samo S7 i S8.

| S7: vatra gori | S8: vatra tinja |
| --- | --- |
| ![S7](img/kamp_S7.png) | ![S8](img/kamp_S8.png) |

- **S7:** noć. Plamen izlazi iz procjepa između polusagorjelih panjeva i prelazi u dim. Dim se diže, a vjetar ga savija i nosi. Svjetlo vatre treperi zajedno sa plamenom i obasjava kamenje, pepeo i tlo.
- **S8:** vlažna drva tinjaju. Plamena nema, žar svijetli u drvu, a svjetlo vatre je slabo i mirno. Iz procjepa izlazi gust dim koji se ohladi, postane teži od zraka i vuče se nisko po tlu niz vjetar.

Model: **"Camp fire"** autora **Joe** ([Sketchfab](https://sketchfab.com/3d-models/camp-fire-abff5851ea734cbfa2d9a025425ae5b9), [autor](https://sketchfab.com/jhepic)), licenca [CC-BY-4.0](http://creativecommons.org/licenses/by/4.0/). Model nije naš i autor mora biti naveden (vidi `models/logorska_vatra/license.txt`).

> This work is based on "Camp fire" (https://sketchfab.com/3d-models/camp-fire-abff5851ea734cbfa2d9a025425ae5b9) by Joe (https://sketchfab.com/jhepic) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

## Šta je bilo pogrešno u starom S7/S8

- S6, S7 i S8 su učitavali `models/baffles.obj` i `models/camp.obj`, kojih nema u repou. Na svježem klonu su odmah završavali greškom. S6 sada koristi `baffles.stl`, a S7/S8 novi model.
- U starom `camp.stl` izvor dima bio je ispod tla, a kamp je bio zatvorena kutija, pa se dim skupljao pod plafonom.

## Kako je napravljeno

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

### Parametri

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

## Pokretanje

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

## Testovi

| Test | Šta provjerava |
| --- | --- |
| `S7S8Camp.ModelOnFloorAndFireSourceOnTheLogs` | Kolizija se učita, leži na podu, krug je prečnika 0,5 m i stane u kutiju. Izvor je u slobodnom prostoru, a drva su najviše 4 cm od njega. S13 nema naleta ni profila. |
| `S7S8Camp.TexturedModelLoads` | `prikaz.bin` se učita istim čitačem kao zmaj: jedan uzorak, dva materijala, obje teksture postoje. |
| `S7S8Camp.WindProfileAndFluxBalance` | Brzina na ulazu ne opada s visinom, a iznad prizemnog sloja je puna. Tok kroz ulaz jednak je toku kroz izlaz i kroz ravni x = const. |
| `S7S8Camp.WindGustsVaryButStayPositive` | Naleti mijenjaju brzinu vjetra (ispod 0,8·U i iznad 1,2·U), ali ona nikad nije negativna. |
