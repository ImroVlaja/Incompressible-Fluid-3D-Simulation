#include "render/SceneStyle.h"

#include <algorithm>

namespace {

// ROOM_COLORS / SMOKE_OPACITY / FIRE_* iz viz/render_zmaj_cajnik.py
const std::vector<ColorPoint> kSmokeColors = {{0.0, 0.78, 0.80, 0.85}, {0.3, 0.93, 0.94, 0.96}, {1.0, 1.0, 1.0, 1.0}};
const std::vector<OpacityPoint> kSmokeOpacity = {{0.0, 0.0}, {0.03, 0.0}, {0.10, 0.03}, {0.30, 0.12}, {0.60, 0.30}, {1.0, 0.60}};
const std::vector<ColorPoint> kFireColors = {
    {0.0, 0.62, 0.10, 0.03}, {0.2, 0.90, 0.28, 0.05}, {0.5, 1.0, 0.55, 0.12}, {1.0, 1.0, 0.86, 0.48}};
const std::vector<OpacityPoint> kFireOpacity = {{0.0, 0.0}, {0.03, 0.0}, {0.10, 0.04}, {0.30, 0.15}, {0.60, 0.35}, {1.0, 0.65}};
// viz/render_scenario.py: S1-S4 bijeli dim (STYLES["smoke"]), S4/S5 indigo tinta (STYLES["ink"]); providnost 0 ispod
// c = 0.02 (OPACITY_START), pa linearno do 0.7 (OPACITY_MAX)
const std::vector<ColorPoint> kWhiteSmokeColors = {{0.0, 0.80, 0.80, 0.82}, {1.0, 1.0, 1.0, 1.0}};
// S4: crvena boja, S5: plava tinta. Tinta ne svijetli kao dim nego upija svjetlo: tamne boje bez sjencenja, na svijetloj
// pozadini, pa gust dio izgleda skoro crn, a tanke niti plavo (rijedak sloj propusta svjetlo pozadine).
const std::vector<ColorPoint> kRedDyeColors = {{0.0, 0.88, 0.16, 0.20}, {0.15, 0.68, 0.04, 0.10}, {1.0, 0.36, 0.0, 0.04}};
const std::vector<ColorPoint> kInkColors = {{0.0, 0.10, 0.22, 0.62}, {0.10, 0.03, 0.07, 0.36}, {1.0, 0.0, 0.01, 0.08}};
const std::vector<OpacityPoint> kRampOpacity = {{0.0, 0.0}, {0.02, 0.0}, {1.0, 0.70}};
// boja je razrijedjena (c u prstenu ~0.1-0.3): strma rampa, da se i tanke niti vide
const std::vector<OpacityPoint> kInkOpacity = {
    {0.0, 0.0}, {0.004, 0.0}, {0.02, 0.16}, {0.08, 0.40}, {0.25, 0.62}, {1.0, 0.85}};
// S9 soba: viz/render_room.py (bijel dim, providnost raste sa c)
const std::vector<ColorPoint> kRoomSmokeColors = {{0.0, 0.86, 0.87, 0.89}, {0.3, 0.96, 0.96, 0.97}, {1.0, 1.0, 1.0, 1.0}};
const std::vector<OpacityPoint> kRoomSmokeOpacity = {
    {0.0, 0.0}, {0.012, 0.0}, {0.05, 0.10}, {0.15, 0.30}, {0.35, 0.60}, {0.7, 0.85}, {1.0, 0.95}};
const std::vector<ColorPoint> kFireSmokeColors = {{0.0, 0.58, 0.59, 0.63}, {0.3, 0.80, 0.81, 0.84}, {1.0, 0.95, 0.95, 0.96}};
// S15: vulkanski pepeo, taman i gust (gusci dio tamniji)
const std::vector<ColorPoint> kAshColors = {{0.0, 0.30, 0.28, 0.27}, {0.3, 0.19, 0.18, 0.17}, {1.0, 0.10, 0.095, 0.09}};
const std::vector<OpacityPoint> kAshOpacity = {{0.0, 0.0}, {0.02, 0.0}, {0.08, 0.06}, {0.25, 0.25}, {0.55, 0.55}, {1.0, 0.85}};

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
        "S4 - Boja u vodi", "S5 - Kap tinte u vodi", "S6 - Dvije prepreke", "S7 - Logorska vatra",
        "S8 - Logorska vatra tinja (nizak dim)", "S9 - Hodnik i soba", "S10 - Zmaj izdise vatru", "S11 - Cajnik i para",
        "S12 - Zmaj u pokretu", "S13 - Aerotunel (Karmanova staza)",
        "S14 - Crtanje dimom (D)", "S15 - Erupcija vulkana", "S16 - Svijece i nalet vjetra",
        "S17 - Zmaj napada dvorac", "S18 - Krv kroz suzenu arteriju (stenoza)"};
    const int idx = static_cast<int>(id);
    s.title = idx >= 0 && idx < static_cast<int>(sizeof kTitles / sizeof kTitles[0]) ? kTitles[idx] : "fluid_app";
    std::vector<ColorPoint>   smokeColors = kSmokeColors;
    std::vector<OpacityPoint> smokeOpacity = kSmokeOpacity;
    double                    smokeAmbient = 0.45, smokeDiffuse = 0.7;
    bool                      smokeShade = shade;
    switch (id) {
        case ScenarioId::S1:
        case ScenarioId::S2:
        case ScenarioId::S3:
            // Scenariji iz specifikacije: bijeli dim (viz/render_scenario.py) na pozadini kao kod ostalih scena (zmaj),
            // tanak okvir kutije, kamera sprijeda i malo odozgo; S2: kugla kao siva povrs (FluidSolver pravi mrezu kugle).
            s.key = "dim";
            setCamera(s, 0.5, -2.1, 0.95, 0.5, 0.5, 0.48, 30.0);
            s.showBox = true;
            smokeColors = kWhiteSmokeColors;
            smokeOpacity = kRampOpacity;
            break;
        case ScenarioId::S4:
        case ScenarioId::S5:
            // Boja u vodi (S4, crvena) i kap tinte (S5, plava): staklena posuda (akvarij) na stolu, napunjena do 4/5
            // (SimConfig::waterLevel), svijetla pozadina kao na fotografiji eksperimenta. Voda je bistra, blago
            // tirkizna, sa povrsinom i meniskusom; boja ulazi tik ispod povrsine i tone. Tinta upija svjetlo, pa je
            // bez sjencenja (Viewer: buildWater, staklo i sto).
            s.key = "voda";
            setCamera(s, 0.5, -2.35, 1.0, 0.5, 0.5, 0.40, 30.0);
            s.showBox = true;
            s.showFloor = false;
            s.lightBackground = true;
            s.background[0] = 0.93;
            s.background[1] = 0.945;
            s.background[2] = 0.955;
            s.boxColor[0] = 0.38;   // ivice stakla: zelenkasto-tirkizne, kao debelo staklo gledano sa strane
            s.boxColor[1] = 0.58;
            s.boxColor[2] = 0.58;
            s.boxOpacity = 0.85;
            s.waterLevel = 0.80;
            smokeColors = id == ScenarioId::S4 ? kRedDyeColors : kInkColors;
            smokeOpacity = kInkOpacity;
            smokeShade = false;
            smokeAmbient = 1.0;
            smokeDiffuse = 0.0;
            break;
        case ScenarioId::S9:
            // Hodnik i soba: obojena soba sa teksturama (models/soba/visual, kao viz/render_room.py), bez plafona, pogled
            // odozgo; dim bijel i gusci kao u skripti. Pod sobe zamjenjuje mrezu poda.
            s.key = "soba";
            s.roomDir = "soba/visual";
            setCamera(s, 0.40, -1.05, 1.50, 0.57, 0.52, 0.06, 34.0);   // camera iz scene.json
            s.showFloor = false;
            smokeColors = kRoomSmokeColors;
            smokeOpacity = kRoomSmokeOpacity;
            smokeAmbient = 0.35;
            break;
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
        case ScenarioId::S7:
        case ScenarioId::S8:
            // Logorska vatra (models/logorska_vatra, tools/prepare_logorska_vatra.py): teksturisan model sa zarom i
            // sumskim tlom, kao animirani zmaj. Noc: tamna pozadina, mjesecina i svjetlo vatre. Vatra je lijevo, vjetar
            // nosi dim udesno; S8 (tinja) ima nizak dim, pa kamera gleda nize. Isto kao "kamp" u
            // viz/render_zmaj_cajnik.py.
            s.key = id == ScenarioId::S7 ? "kamp" : "kamp_tinja";
            s.animatedDir = "logorska_vatra";
            if (id == ScenarioId::S7) setCamera(s, 0.86, -1.05, 0.62, 0.52, 0.50, 0.30, 40.0);
            else setCamera(s, 0.42, -1.00, 0.46, 0.58, 0.50, 0.12, 42.0);
            // S8 tinja: bez plamena (u jezgru izvora je c = 1, pa bi theta / c pokazivao plamen kojeg nema); zar je u
            // teksturi drva, a svjetlo vatre je slabo i mirno.
            s.fire = fire && id == ScenarioId::S7;
            s.fadeOutletX = id == ScenarioId::S7 ? 0.88 : 0.78;   // S8: gust nizak dim do zida, siri prelaz
            s.night = true;
            s.fireLight = fire;
            s.fireLightLevel = id == ScenarioId::S7 ? -1.0 : 0.30;
            s.fireLightPos[0] = 0.371;
            s.fireLightPos[1] = 0.471;
            s.fireLightPos[2] = id == ScenarioId::S7 ? 0.11 : 0.035;   // S8: nisko, u zaru (ne usred gustog dima)
            s.modelAmbient = 0.32;
            s.solidBackground = true;
            s.showFloor = false;
            s.background[0] = 0.003;   // jednobojno nebo (Viewer: night), iste tame kao daleko tlo
            s.background[1] = 0.004;
            s.background[2] = 0.006;
            break;
        case ScenarioId::S15:
            // Vulkan: pogled sprijeda i malo odozgo, da stane i oblak pepela pod plafonom.
            s.key = "vulkan";
            setCamera(s, 0.5, -1.95, 0.70, 0.5, 0.5, 0.42, 34.0);
            s.fire = fire;
            s.background[0] = 0.025; s.background[1] = 0.025; s.background[2] = 0.04;
            break;
        case ScenarioId::S16:
            // Svijece na postolju: nisko, sprijeda; vjetar duva slijeva nadesno.
            s.key = "svijece";
            setCamera(s, 0.5, -1.20, 0.50, 0.5, 0.5, 0.17, 36.0);
            s.fire = fire;
            s.background[0] = 0.012; s.background[1] = 0.010; s.background[2] = 0.018;
            break;
        case ScenarioId::S17:
            // Zmaj i dvorac: kamera iza desnog ramena zmaja (+x, -y), vidi i lice zmaja i oba zida dvorca.
            s.key = "dvorac";
            s.animatedDir = "fatalis_anim";
            setCamera(s, 1.40, -1.05, 0.95, 0.33, 0.36, 0.16, 34.0);
            s.fire = fire;
            break;
        case ScenarioId::S18:
            // Arterija: pogled sa strane (iz -y) na uzduzni presjek; prikaz brzine je u rendereru (bez dima).
            s.key = "stenoza";
            setCamera(s, 0.50, -0.42, 0.80, 0.50, 0.5, 0.47, 34.0);
            break;
        case ScenarioId::S11:
            s.key = "cajnik";
            s.modelVtp = "cajnik_boja.vtp";
            setCamera(s, 1.15, -1.60, 0.78, 0.42, 0.50, 0.42, 30.0);
            break;
        default:
            // S6: dim i siva prepreka (pregrade).
            s.key = "opsta";
            setCamera(s, 2.0, -1.6, 1.0, 0.5, 0.5, 0.45, 30.0);
            break;
    }
    if (s.fire && id == ScenarioId::S15) {
        s.layers.push_back({"dim", kAshColors, scaled(kAshOpacity, density), shade, 0.40, 0.5});
        s.layers.push_back({"vatra", kFireColors, scaled(kFireOpacity, density), false});
    } else if (s.fire) {
        s.layers.push_back({"dim", kFireSmokeColors, scaled(kSmokeOpacity, density), shade});
        s.layers.push_back({"vatra", kFireColors, scaled(kFireOpacity, density), false});
    } else {
        s.layers.push_back({"c", smokeColors, scaled(smokeOpacity, density), smokeShade, smokeAmbient, smokeDiffuse});
    }
    return s;
}
