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
    switch (id) {
        case ScenarioId::S10:
            s.key = "zmaj";
            s.modelVtp = "zmaj_boja.vtp";
            setCamera(s, 2.05, -1.55, 0.95, 0.55, 0.48, 0.40, 28.0);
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
