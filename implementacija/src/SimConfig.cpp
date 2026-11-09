#include "SimConfig.h"

#include <cctype>
#include <stdexcept>

namespace {
constexpr float kRhoAir   = 1.2f;     // [kg/m^3]
constexpr float kRhoWater = 1000.0f;  // [kg/m^3]
}  // namespace

const char* scenarioName(ScenarioId id) {
    switch (id) {
        case ScenarioId::S0: return "S0";
        case ScenarioId::S1: return "S1";
        case ScenarioId::S2: return "S2";
        case ScenarioId::S3: return "S3";
        case ScenarioId::S4: return "S4";
    }
    return "?";
}

ScenarioId parseScenario(const std::string& s) {
    std::string t;
    for (char ch : s) t += static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    if (t.size() == 1) t = "S" + t;
    if (t == "S0") return ScenarioId::S0;
    if (t == "S1") return ScenarioId::S1;
    if (t == "S2") return ScenarioId::S2;
    if (t == "S3") return ScenarioId::S3;
    if (t == "S4") return ScenarioId::S4;
    throw std::invalid_argument("Nepoznat scenarij: " + s);
}

SimConfig makeScenario(ScenarioId id, int n) {
    SimConfig cfg;
    cfg.id   = id;
    cfg.name = scenarioName(id);
    cfg.n    = n;

    // Izvor dima pri dnu (S1, S2, S3)
    const Sphere smokeSource{0.5, 0.5, 0.15, 0.08};

    switch (id) {
        case ScenarioId::S0:  // mirovanje: nema izvora ni sila
            cfg.rho = kRhoAir;
            break;

        case ScenarioId::S1:  // osnovni dim
            cfg.rho       = kRhoAir;
            cfg.buoyancyB = 2.0f;
            cfg.hasSource = true;
            cfg.source    = smokeSource;
            break;

        case ScenarioId::S2:  // dim i prepreka
            cfg.rho         = kRhoAir;
            cfg.buoyancyB   = 2.0f;
            cfg.hasSource   = true;
            cfg.source      = smokeSource;
            cfg.hasObstacle = true;
            cfg.obstacle    = Sphere{0.5, 0.5, 0.55, 0.12};
            break;

        case ScenarioId::S3:  // topli zrak (prosirenje)
            cfg.rho            = kRhoAir;
            cfg.useTemperature = true;
            cfg.alpha          = 0.3f;
            cfg.beta           = 3.0f;
            cfg.coolingK       = 2.5f; //testiranje pada temperature prije je bila 0.5 bog visine je povecana
            cfg.hasSource      = true;
            cfg.source         = smokeSource;
            break;

        case ScenarioId::S4:  // boja u vodi - zrcalna slika S1 (gore-dolje)
            cfg.rho       = kRhoWater;
            cfg.buoyancyB = -2.0f;
            cfg.hasSource = true;
            cfg.source    = Sphere{0.5, 0.5, 0.85, 0.08};
            break;
    }
    return cfg;
}
