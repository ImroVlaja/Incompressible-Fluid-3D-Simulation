# S13 aerotunel i S14 crtanje dimom

Oba scenarija služe samo za vizualizaciju i nisu dio specifikacije. Scenariji S0–S4 i mjerenja ostaju nepromijenjeni: sve nove grane u kodu rade samo kad je `cfg.tunnel.enabled` ili `UserSource::active`.

## S13 — aerotunel (Kármánova vrtložna staza)

Stub prečnika D = 0.1 m stoji od poda do plafona u struji zraka U = 1 m/s. Iza stuba se vrtlozi naizmjenično odvajaju sa jedne i druge strane. Frekvencija tog odvajanja je f = St · U / D, gdje je Strouhalov broj St ≈ 0.2 za kružni stub u širokom opsegu Reynoldsovog broja.

### Kako je napravljeno

| Dio | Gdje | Šta radi |
| --- | --- | --- |
| Ulaz i izlaz | `applyBoundaries` ([src/Pressure.cpp](../implementacija/src/Pressure.cpp)) | Na zidovima x = 0 i x = 1 brzina se postavlja na `U(t)` za svaku fluidnu ćeliju uz zid. `U(t)` raste glatko od 0 do U za 0.3 s. Ulaz je jednak izlazu, pa Neumannov problem pritiska ostaje saglasan. Projekcija mijenja samo unutrašnje stranice, pa zadana vrijednost ostaje. |
| Divergencija | `computeDivergence` | Na zidovima x udio otvorenosti `au` ostaje 0, zbog Laplasijana pritiska (Neumann). U toku kroz te stranice ipak se računa sa udjelom 1. |
| Stub | `MeshObstacle::stretchZ` ([src/Mesh.cpp](../implementacija/src/Mesh.cpp)) | Ugrađeni `builtin:cylinder` razvučen je po z na visinu 0.998 m. Pomjeren je 5 mm od sredine po y, da simetrija ne odgodi odvajanje vrtloga. |
| Pruge boje | `injectTunnelDye` ([src/Source.cpp](../implementacija/src/Source.cpp)) | U prve dvije kolone ćelija postavlja c = 1 u 12 niti (razmak 8 cm), u tankom listu \|z − 0.5\| < 2.5 cm. Odozgo se vidi kao 2D dimne niti. |
| Advekcija | konfiguracija S13 | MacCormack za brzinu i dim: manja numerička viskoznost, pa vrtlozi prežive. Bez vorticity confinementa, da frekvencija ostane fizička. |
| Sonda | `fluid_serial --probe`, [src/Probe.cpp](../implementacija/src/Probe.cpp) | Svaki korak upisuje `t,u,v,w` u tački (0.55, 0.5, 0.5). Za frekvenciju se odbacuje prelazni period (prve 2 s), oduzima srednja vrijednost i mjeri razmak prolazaka kroz nulu. |

### Rezultat (N = 64, 1000 koraka = 5 s)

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

### Pokretanje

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

## S14 — crtanje dimom

Prazna kutija bez izvora. U `fluid_app` tipka **D** uključuje način crtanja: lijevi klik i vučenje dodaju dim i toplotu ispod kursora, a pokret miša gura zrak u tom smjeru. Topao dim se diže, hladi i polako blijedi (`smokeDecay`), pa se platno samo čisti. Prikaz je kao kod zmaja: svježe je vatra, staro je dim.

### Kako je napravljeno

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

### Pokretanje

```
fluid_app S14 64 --impl omp                       # D, pa lijevi klik + vuci
fluid_app S14 64 1600 --impl omp --demo-brush --gif crtanje.gif   # bez miša: četkica sama crta osminku
```

## Testovi

| Test | Šta provjerava |
| --- | --- |
| `Probe.EstimatesFrequencyOfNoisySine` | Frekvencija i amplituda sinusa sa prelaznim periodom. |
| `S13WindTunnel.CylinderSpansFullHeight` | Stub ima isti broj čvrstih ćelija u svakom sloju po z. |
| `S13WindTunnel.DyeStripesAtInlet` | 12 pruga u prve dvije kolone, i nema boje izvan lista. |
| `S13WindTunnel.InflowEqualsOutflowAndMassIsConserved` | Tok kroz ulaz = U · površina = tok kroz izlaz = tok kroz ravni x = 1/4, 1/2, 3/4. Iza stuba je brzina manja (trag). |
| `S14UserSource.PaintsSmokeOnlyWhileActiveAndPushesFlow` | Bez četkice nema dima. Sa četkicom dim je kod nje, c ∈ [0, 1] i zrak se gura. Kad je četkica puštena, ukupni dim opada. |
| `OpenMP.SerialAndOmpGiveIdenticalFields` | Dodan slučaj S13: serijski i OpenMP rezultat su identični bit po bit. |
