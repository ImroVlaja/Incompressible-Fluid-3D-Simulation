#include "render/SceneStyle.h"

#include <algorithm>

namespace {

// ROOM_COLORS / SMOKE_OPACITY / FIRE_* iz viz/render_zmaj_cajnik.py
const std::vector<ColorPoint> kSmokeColors = {{0.0, 0.78, 0.80, 0.85}, {0.3, 0.93, 0.94, 0.96}, {1.0, 1.0, 1.0, 1.0}};
const std::vector<OpacityPoint> kSmokeOpacity = {{0.0, 0.0}, {0.03, 0.0}, {0.10, 0.03}, {0.30, 0.12}, {0.60, 0.30}, {1.0, 0.60}};
const std::vector<ColorPoint> kFireColors = {
    {0.0, 0.62, 0.10, 0.03}, {0.2, 0.90, 0.28, 0.05}, {0.5, 1.0, 0.55, 0.12}, {1.0, 1.0, 0.86, 0.48}};
const std::vector<OpacityPoint> kFireOpacity = {{0.0, 0.0}, {0.03, 0.0}, {0.10, 0.04}, {0.30, 0.15}, {0.60, 0.35}, {1.0, 0.65}};
const std::vector<ColorPoint> kFireSmokeColors = {{0.0, 0.58, 0.59, 0.63}, {0.3, 0.80, 0.81, 0.84}, {1.0, 0.95, 0.95, 0.96}};

std::vector<OpacityPoint> scaled(const std::vector<OpacityPoint>& in, double density)
{
    std::vector<OpacityPoint> out = in;
    for (auto& p : out) p.a = std::min(1.0, p.a * density);
    return out;
}

void setCamera(SceneStyle& s, double px, double py, double pz, double fx, double fy, double fz, double angle)
{
    s.camPos[0] = px; s.camPos[1] = py; s.camPos[2] = pz;
    s.camFocal[0] = fx; s.camFocal[1] = fy; s.camFocal[2] = fz;
    s.viewAngle = angle;
}

}  // namespace

SceneStyle sceneStyleFor(ScenarioId id, bool fire, bool shade, double density)
{
    SceneStyle s;
    static const char* const kTitles[] = {
        "S0 - Test (miran fluid)", "S1 - Dim iz izvora", "S2 - Dim oko prepreke", "S3 - Topao dim",
        "S4 - Uzgon bez izvora", "S5 - Kap tinte u vodi", "S6 - Dvije prepreke", "S7 - Logorska vatra",
        "S8 - Logorska vatra (nizak dim)", "S9 - Hodnik i soba", "S10 - Zmaj izdise vatru", "S11 - Cajnik i para",
        "S12 - Zmaj u pokretu", "S13 - Aerotunel (Karmanova staza)",
        "S14 - Crtanje dimom (D)"};
    const int idx = static_cast<int>(id);
    s.title = idx >= 0 && idx < static_cast<int>(sizeof kTitles / sizeof kTitles[0]) ? kTitles[idx] : "fluid_app";
    switch (id) {
        case ScenarioId::S10:
            s.key = "zmaj";
            s.modelVtp = "zmaj_boja.vtp";
            setCamera(s, 2.05, -1.55, 0.95, 0.55, 0.48, 0.40, 28.0);
            s.fire = fire;
            break;
        case ScenarioId::S12:
            // Animirani zmaj (models/fatalis_anim): glava je oko (0.40, 0.45, 0.18) i gleda prema uglu (0, 0);
            // dah zamahuje od pravca -x do pravca -y. Kamera gleda okomito na tijelo, sa strane (-x, +y).
            s.key = "zmaj_anim";
            s.animatedDir = "fatalis_anim";
            setCamera(s, -0.62, 1.50, 0.78, 0.36, 0.40, 0.25, 30.0);
            s.fire = fire;
            break;
        case ScenarioId::S13:
            // Aerotunel: zrak tece po +x, pruge boje su u sloju oko z = 0.5. Kosi pogled odozgo, iz smjera -y.
            s.key = "aerotunel";
            setCamera(s, 0.56, 0.02, 2.30, 0.54, 0.47, 0.45, 36.0);
            break;
        case ScenarioId::S14:
            // Crtanje dimom: pogled sprijeda, ravan crtanja (kroz fokus, okomita na pogled) je sredina kutije.
            s.key = "crtanje";
            setCamera(s, 0.5, -1.75, 0.62, 0.5, 0.5, 0.45, 32.0);
            s.fire = fire;
            break;
        case ScenarioId::S11:
            s.key = "cajnik";
            s.modelVtp = "cajnik_boja.vtp";
            setCamera(s, 1.15, -1.60, 0.78, 0.42, 0.50, 0.42, 30.0);
            break;
        default:
            // Faza 3: soba (render_room.py) i S1-S3 (render_scenario.py). Do tada: dim i siva prepreka.
            s.key = "opsta";
            setCamera(s, 2.0, -1.6, 1.0, 0.5, 0.5, 0.45, 30.0);
            break;
    }
    if (s.fire) {
        s.layers.push_back({"dim", kFireSmokeColors, scaled(kSmokeOpacity, density), shade});
        s.layers.push_back({"vatra", kFireColors, scaled(kFireOpacity, density), false});
    } else {
        s.layers.push_back({"c", kSmokeColors, scaled(kSmokeOpacity, density), shade});
    }
    return s;
}
