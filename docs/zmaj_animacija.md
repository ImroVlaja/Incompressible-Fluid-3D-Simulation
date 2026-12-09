# S12: animirani zmaj sa pokretnim izvorom dima

Scenarij samo za vizualizaciju (nije dio mjerenja; S1–S3 i benchmark se ne mijenjaju). Zmaj izvodi animaciju
napada dahom (usporenu 2×): propne se, otvori usta, zamahne glavom ~100° i zatvori usta. Dim i vatra izlaze iz
usta samo dok su otvorena, a mlaz prati glavu.

## Model i izvor

- **Model:** "Fatalis" (https://sketchfab.com/3d-models/fatalis-8ef30ab4d0e34c74ab1df461ef43eb4c),
  autor **sharksly** (https://sketchfab.com/sharksly), licenca **CC-BY-4.0**
  (http://creativecommons.org/licenses/by/4.0/).
- Postavljač na Sketchfab-u navodi da model nije njegov i da potiče iz igre *Monster Hunter Riders (JPN)*.
  Model **nije naš**; koristimo ga samo kao prepreku i za prikaz. Vidi `implementacija/models/fatalis/license.txt`.
- Animacija: `mo_0077_btl_0005` (82 frejma, 24 fps = 3.4 s; u simulaciji 6.8 s).

## Pokretanje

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

## Snimanje (video / GIF)

```
build\Releaseluid_app.exe --play outputluid_S12_N64.pvd --video zmaj.avi          # AVI (Motion-JPEG), 30 fps
build\Releaseluid_app.exe --play outputluid_S12_N64.pvd --video zmaj.mp4          # MP4 ako je ffmpeg na PATH-u
build\Releaseluid_app.exe --play outputluid_S12_N64.pvd --gif zmaj.gif --orbit 10 # GIF, kamera se okreće
```

Bez dodatnih biblioteka: GIF i AVI piše `src/render/MovieWriter.cpp` (JPEG pravi VTK). AVI se otvara u VLC-u,
Windows playeru i PowerPointu. Opcije: `--gif-scale 0.5` (veličina GIF-a), `--gif-step 2` (svaki drugi frame),
`--orbit D` (stepeni/s), `--camera 1-4`, `--no-hud` (bez teksta), `--no-floor`, `--size W H`, `--fps F`.
U prozoru: **V** video, **G** GIF, **S** slika.

## Kontrole u prozoru (H prikazuje sve)

Space play/pauza · ← → frame · Home/End · + − brzina · L petlja · 1–4 kamere · R reset · O okretanje ·
F vatra · M model · P pod · B okvir · [ ] gustina dima · C bez HUD-a · S slika · V video · G GIF · Q izlaz

## Kako radi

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

## Ograničenja

- Pri N = 64 zmaj je tanak u odnosu na ćeliju (h = 1.6 cm): potpuno punih ćelija ima malo, tijelo zaustavlja zrak
  uglavnom preko djelimičnih stranica (Fraction). Usta su otvorena ~4 ćelije.
- Krila ne guraju zrak; tijelo ga ne gura aktivno (nema brzine zida), samo mu stoji na putu.
- Izvoz za ParaView (`obstacle.stl`) sadrži samo prvi uzorak; ParaView skripte ne prikazuju pokretnog zmaja.

## Testovi

`S12AnimatedDragon.*` u `implementacija/tests/test_viz.cpp`: učitavanje i interpolacija traga usta, prepreka se
mijenja i dim izlazi kad su usta otvorena, u svakom uzorku sa otvorenim ustima izvor i prostor ispred njih su
slobodni a tijelo puno, mreža za prikaz se poklapa sa simulacijom; S12 je i u testu OpenMP = serijski.
