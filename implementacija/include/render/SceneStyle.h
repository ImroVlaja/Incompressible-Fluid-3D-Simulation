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
};

struct SceneStyle {
    std::string key;            // "zmaj", "cajnik", "opsta"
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
