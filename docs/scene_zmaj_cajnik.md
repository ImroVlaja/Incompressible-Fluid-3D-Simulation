# Scenariji S10 (zmaj) i S11 (čajnik)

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

## S10: zmaj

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

## S11: čajnik

`models/cajnik.stl` (Utah teapot, zatvorene rupe). Para izlazi iz otvora sipke duž ose sipke (gore i malo od
tijela).

- **Brži, ali gladak start** (`rampTime = 0.5 s`, ranije 1,2 s): para se vidi iznad sipke već poslije ~0,5 s,
  a ne "puca" kao kad je izvor od prvog koraka radio punom snagom.
- **Brzina i visina**: 0,7 m/s na izlazu (ranije 0,45), uzgon `beta` 2,4 (ranije 1,8) i sporije hlađenje
  (0,7 s⁻¹ umjesto 1,0), pa se pramen diže otprilike do dvostruke visine čajnika, ali ne kao krut stub.
- **Više pare**: `smokeRate` 60 (ranije 45), `sigma` 2 cm (ranije 1,8).
- **Nemiran pramen**: šum ±40 %, nepravilni naleti (`gustAmplitude` 0,35, 1,1 Hz) i blago njihanje (`wobbleAngle`
  0,25, 0,45 Hz). `vorticityEps` 12 (ranije 16, što je davalo sitne oštre listove koji su se vidjeli kao slojevi).

## Novi parametri izvora (samo S10, S11; ostale scene se ne mijenjaju)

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

## Boje modela

`tools/prepare_zmaj_cajnik.py` uz `.stl` (za rješavač) piše i `models/zmaj_boja.vtp` i `models/cajnik_boja.vtp`:
istu mrežu sa glatkim normalama i bojom po vrhu (niz `rgb`, 0–255).

- zmaj: leđa tamnozelena, trbuh i donja strana zlatno-smeđa, rogovi, šiljci, kandže i zubi boje kosti
  (tanki dijelovi), unutrašnjost usta tamnocrvena; **oči** dodaje `tools/add_zmaj_oci.py` (vidi ispod);
- čajnik: crvena glazura (svjetlija gore), zlatno dugme na poklopcu i zlatni rub, tamna ručka.

Opterećenje za ParaView je isto kao za sivu mrežu: isti broj trouglova (~40 000 i ~6 500), bez tekstura i
bez mape boja (`MapScalars = 0`, `InterpolateScalarsBeforeMapping = 0`, isto kao soba u `paraview_room.py`).
Rješavač boje ne koristi.

### Oči zmaja

Na mreži od ~40 000 trouglova svako oko (izbočina ispod velikog roga) ima svega ~15 vrhova, pa bi bojenje vrhova
dalo mrlju. `tools/add_zmaj_oci.py` zato u `models/zmaj_boja.vtp` na mjesto svake izbočine doda malu glatku kuglu
(~4 500 trouglova po oku) sa bojom po vrhu: žuto-narandžasta šarenica, uska uspravna zjenica, taman rub. Skripta je
idempotentna (stare oči prvo ukloni) i provjerava da se ograđujući kvadar modela ne mijenja, pa ParaView skripta i
`viz/render_zmaj_cajnik.py` postavljaju model isto kao ranije. Poslije `tools/prepare_zmaj_cajnik.py` (koji ponovo
piše `zmaj_boja.vtp`) treba je ponovo pokrenuti: `python tools/add_zmaj_oci.py`. Rješavač oči ne vidi (koristi
`zmaj.stl`).

### Vatra kod zmaja

Dim i toplota izlaze zajedno iz usta (`thetaRate / smokeRate = 24 / 28`), dim se ne hladi, a toplota se hladi
(`coolingK`), pa je odnos `theta / c` "starost" dima: ~1 tik iz usta, pa pada. ParaView skripta (Programmable
Filter, numpy) iz toga računa udio vatre `f` (0 ispod `FIRE_START = 0.55`, 1 iznad `FIRE_FULL = 0.92`, glatko
između) i dijeli dim na dva volumena: **vatra = c·f** (crveno → narandžasto → žuto po gustini, bez sjenčenja,
pa "svijetli") i **dim = c·(1 − f)** (sivo, malo tamnije, sa sjenčenjem). Zbir je tačno `c`, pa se ukupna
količina i oblik dima ne mijenjaju. Treba `theta` u izvozu (uz `--viz`/S10 se izvozi sam); bez nje skripta crta
običan sivi dim. Dva obična volumena su namjerno: ParaView-ova opcija za zasebnu prozirnost (2 komponente) u
VTK-u uzima jedinicu prozirnosti iz druge komponente, pa bi dim ispao skoro nevidljiv. Isto radi
`viz/render_zmaj_cajnik.py` (`--no-fire` isključuje).

## Modeli i sidra

- Modeli se prave skriptom `tools/prepare_zmaj_cajnik.py` (centar kvadra u 0, najveća dimenzija 1, z gore;
  zmaj još zaokrenut za `DRAGON_YAW_DEG = 45`). Skripta je deterministička: isti ulaz daje bit-po-bit iste
  `.stl` fajlove.
- Izvor dima je u `makeScenario()` zadan kao `centar + size * sidro`, pa ako mijenjaš `--mesh-size/--mesh-pos`,
  pomjeri i izvor (`--set cx=.. cy=.. cz=..`). `--mesh-rotz` za ove scene ne koristiti (sidro to ne prati).
- Ostale scene nisu mijenjane (izlaz S1–S4 i S9 provjeren bit-po-bit; uz `gustAmplitude = 0` i
  `wobbleAngle = 0` izvor radi tačno kao ranije).
