#pragma once
// Izgled scene u fluid_app: boje i prozirnost dima/vatre, kamera, model. Vrijednosti su prepisane iz
// viz/render_zmaj_cajnik.py (i implementacija/src/paraview_zmaj_cajnik.py), da slika bude ista kao u ParaView-u.

#include <string>
#include <vector>

#include "SimConfig.h"

struct ColorPoint { double x, r, g, b; };
struct OpacityPoint { double x, a; };

// Jedan volumen (sloj): ime niza u tackama, boja i prozirnost po vrijednosti, sjencenje.
struct VolumeLayerStyle {
    std::string               array;     // "c", "dim" ili "vatra"
    std::vector<ColorPoint>   colors;
    std::vector<OpacityPoint> opacity;
    bool                      shade = true;
    double                    ambient = 0.45;   // osvjetljenje volumena (obojena tinta: manje, da ne izblijedi u bijelo)
    double                    diffuse = 0.7;
};

struct SceneStyle {
    std::string key;            // "zmaj", "cajnik", "kamp", "opsta" ...
    std::string title;          // naslov u prozoru i na slici (ASCII: ugradjeni font VTK-a)
    std::string modelVtp;       // obojeni model u models/ (prazno: siva mreza prepreke)
    // Animirani model (S12): folder u models/ sa prikaz.bin (tools/prepare_fatalis.py). Kad postoji, crta se on
    // (sa teksturama i krilima) umjesto mreze prepreke, u polozaju za vrijeme prikazanog frame-a.
    std::string animatedDir;
    bool        fire = false;   // dim se dijeli na vatru i dim po starosti (theta / c)
    std::vector<VolumeLayerStyle> layers;   // za fire: {dim, vatra}; inace {c}
    double camPos[3] = {2.0, -1.6, 1.0};
    double camFocal[3] = {0.5, 0.5, 0.45};
    double viewAngle = 30.0;
    double background[3] = {0.05, 0.06, 0.10};
    // Dim izlazi kroz zid x = 1 (vjetar u S7, S8): od x = fadeOutletX do zida se postepeno prozire (samo prikaz),
    // da se ne vidi ravna ivica gdje dim nestaje. 0 = iskljuceno.
    double fadeOutletX = 0.0;
    // Pozadina, okvir i pod. S1-S4: bijeli dim na crnoj pozadini sa okvirom kutije; S4, S5: indigo tinta na bijeloj
    // pozadini (kao viz/render_scenario.py); S7, S8: jednobojna noc bez mreze poda.
    bool   solidBackground = false;   // jednobojna pozadina (background) umjesto gradijenta
    bool   lightBackground = false;   // svijetla pozadina: tamni tekst HUD-a
    bool   showBox = false;           // okvir kutije od pocetka (B ga i dalje pali/gasi)
    bool   showFloor = true;          // mreza poda (P)
    double boxColor[3] = {0.55, 0.62, 0.80};
    double boxOpacity = 0.45;
    // Voda do nivoa (S4, S5): prozirna voda od dna do waterLevel, povrsina i linija nivoa na zidovima. Mora biti isto kao
    // SimConfig::waterLevel tih scenarija (0.8); 0 = bez vode.
    double waterLevel = 0.0;
    // Obojena soba (S9): folder u models/ sa scene.json i dijelovima sobe (tools/prepare_room.py, kao viz/render_room.py);
    // crta se umjesto sive kolizione mreze.
    std::string roomDir;
    // Nocna scena oko vatre (S7, S8): model sa tlom iz animatedDir (bez mreze poda), slaba plavkasta mjesecina i
    // tackasto narandzasto svjetlo u vatri cija jacina prati kolicinu vatre u frameu (treperi sa plamenom).
    bool   night = false;
    bool   fireLight = false;
    double fireLightPos[3] = {0.5, 0.5, 0.1};
    double fireLightLevel = -1.0;  // < 0: jacina prati vatru u frameu; inace stalna jacina (S8: zar bez plamena)
    double modelAmbient = 0.55;   // ambijent teksturisanog modela (zmaj 0.55; noc manje, da svjetlo vatre dodje do izrazaja)
};

// Parametri vatre (FIRE_START, FIRE_FULL, FIRE_RATIO u skripti): udio vatre f = smoothstep(start, full, age),
// age = theta / (c + 0.02) / ratio.
struct FireParams {
    double start = 0.55;
    double full = 0.92;
    double ratio = 24.0 / 28.0;
};

// fire = false iskljucuje vatru (zmaj tada ima obican sivi dim, kao --no-fire u skripti).
SceneStyle sceneStyleFor(ScenarioId id, bool fire = true, bool shade = true, double density = 1.0);
