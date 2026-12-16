# Scenariji u OpenGL forward rendereru (FluidApp)

Naši scenariji (S0–S13) prikazani u OpenGL forward rendereru sa predmeta
([bakir004/opengl-forward-renderer](https://github.com/bakir004/opengl-forward-renderer)). Simulacija je ista kao u
`fluid_app`, a prikaz je u rendereru: dim i vatra kao volumen, prepreke i modeli kao 3D mreže sa sjenama, plus voda
u S4 i S5.

Naš VTK viewer (`fluid_app` u `implementacija/`) ostaje kakav jeste i ne zavisi od renderera.

| Folder | Šta je |
|---|---|
| `renderer/` | naš fork renderera, kao git submodule ([ImroVlaja/opengl-forward-renderer](https://github.com/ImroVlaja/opengl-forward-renderer)) |
| `renderer/fluid-app/` | naš program **FluidApp**: scena, volumen (ray-march), snimanje |
| `renderer/fluid.bat` | pokretanje jednog ili više scenarija |

## 1. Preuzimanje

**Repo još nije kloniran:** u terminalu otvori folder u koji želiš projekat (npr. Desktop) i pokreni:

```powershell
git clone --recurse-submodules https://github.com/ImroVlaja/Incompressible-Fluid-3D-Simulation.git
```

**Repo je već kloniran** (folder `renderer/` je prazan): u terminalu otvori root folder repoa (onaj u kojem je
`README.md`) i pokreni:

```powershell
git submodule update --init
```

Istu komandu ponovi i kad neko pusha novu verziju renderera (`git pull` sam ne osvježi folder `renderer/`).

## 2. Prevođenje (jednom)

Treba Visual Studio 2022 i CMake 3.26 ili noviji. Iz root foldera repoa:

```powershell
cmake -S renderer -B renderer/build -G "Visual Studio 17 2022" -A x64
cmake --build renderer/build --config Release --target FluidApp
```

Prvo podešavanje sa interneta preuzima biblioteke renderera (GLFW, ImGui, Assimp, ...) i traje nekoliko minuta.
Simulacija (`implementacija/`) se prevodi sama, kao dio FluidApp-a.

> **Ako git ili CMake javi grešku sa SSL certifikatom**, postavi ovo pa ponovi prvu komandu (važi samo za taj
> prozor konzole):
> ```powershell
> $env:GIT_CONFIG_COUNT=1; $env:GIT_CONFIG_KEY_0="http.sslBackend"; $env:GIT_CONFIG_VALUE_0="schannel"
> ```

## 3. Pokretanje

```powershell
renderer\fluid.bat S12           # jedan scenarij
renderer\fluid.bat S4 S5 S13     # više scenarija; tipke 1, 2, 3 ... prebacuju između njih
renderer\fluid.bat               # podrazumijevano: S1 S2 S3 S4 S5 S7 S11 S12 S13
```

Program prvo računa simulaciju (traka napretka u panelu *Simulacija*). Animacija kreće čim ima prvih frameova i
pušta se glatko, a kad je sve izračunato, ide u petlji. Računa se samo scenarij koji je na ekranu.

| Scenarij | Šta se vidi |
|---|---|
| S1, S2, S3 | dim iz izvora, dim oko kugle, topao dim |
| S4, S5 | boja i kap tinte u akvariju sa vodom |
| S6 | dim kroz dvije pregrade |
| S7, S8 | logorska vatra (vatra i dim) |
| S9, S10 | soba, zmaj (računaju se, ali bez posebnog izgleda kao u VTK vieweru) |
| S11 | čajnik i para |
| S12 | animirani zmaj koji bljuje vatru |
| S13 | aerotunel, Kármánova staza |

S14 (crtanje dimom mišem) radi samo u VTK vieweru.

## 4. Upravljanje

| | |
|---|---|
| **lijevi klik + povuci** | okretanje kamere oko scene |
| **srednji klik** (ili Shift + lijevi) **+ povuci** | pomjeranje pogleda |
| **točkić** | približavanje / udaljavanje |
| **TAB** ili **desni klik**, pa **W A S D** | slobodan let kroz scenu |
| **P** / **R** | pauza / ispočetka |
| **1–9** | izbor scenarija |
| **F12** | slika (PNG) |
| **F9** | početak / kraj snimanja videa (AVI) |

U panelu *Simulacija* su još: klizač vremena, brzina puštanja, gustina dima, jačina vatre i svjetla, kvalitet
(korak zrake, sjene, glatko uzorkovanje, FXAA) i dugmad **Slika**, **Video .avi** i **GIF**.

Slike i videi se spremaju u `renderer/snimci/` (taj folder ne ide u git).

## 5. Snimanje bez klikanja

Program snimi i sam se ugasi. Video i GIF uvijek kreću od početka simulacije.

```powershell
renderer\fluid.bat S12 --gif zmaj.gif --dur 4        # GIF prve 4 sekunde
renderer\fluid.bat S13 --video karman.avi            # AVI cijele simulacije
renderer\fluid.bat S7 --shot vatra.png --at 3        # slika u trenutku t = 3 s
```

Putanje su u odnosu na folder iz kojeg je komanda pokrenuta.

## 6. Ostale opcije

| Opcija | Značenje | Podrazumijevano |
|---|---|---|
| `--N 96` | veličina mreže (veće = ljepše, ali sporije) | 64 |
| `--every K` | frame za puštanje svaki K-ti korak | 2 |
| `--steps K` | broj koraka simulacije | kao scenarij |
| `--threads T` | broj OpenMP niti | sve jezgre osim jedne |
| `--max-ram MB` | najviše RAM-a za frameove jednog scenarija | 1500 |
| `--scene k` | koji scenarij iz liste je prvi na ekranu | 1 |

## Šta je mijenjano u samom rendereru

Gotovo ništa: `Mesh::UpdateVertices` (za animirani model u S12), `fluid-app` dodan u `CMakeLists.txt` (samo ako
postoji `../implementacija`, pa se fork prevodi i sam) i `snimci/` u `.gitignore`. Sve ostalo je u `fluid-app/`.
