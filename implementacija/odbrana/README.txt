Pokretanje scenarija za odbranu (Windows)

meni.bat           izbor scenarija (1-14) i velicine mreze N, pa fluid_app
S1_dim.bat ...     jedan scenarij na N = 64 (dvoklik); dodatne opcije se mogu dodati iz konzole,
                   npr.  S7_logorska_vatra.bat --size 1600 1000
_pokreni.bat       zajednicki dio (provjeri da postoji build\Release\fluid_app.exe i pokrene ga iz implementacija)

Prije prvog pokretanja prevedi iz foldera implementacija:
    cmake --preset vs2022-render
    cmake --build --preset render

Svi koriste --impl omp (sve jezgre). fluid_app racuna i odmah prikazuje (UZIVO), a kad zavrsi pusta animaciju u petlji.
U prozoru: H pomoc, Space play/pauza, strelice frame, R kamera, F vatra, B okvir, P pod, S slika, V video, Q izlaz.
