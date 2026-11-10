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
        case ScenarioId::S5: return "S5";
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
    if (t == "S5") return ScenarioId::S5;
    throw std::invalid_argument("Nepoznat scenarij: " + s);
}

// Parametri iz spec. 4.3.
SimConfig makeScenario(ScenarioId id, int n) {
    SimConfig cfg;
    cfg.id   = id;
    cfg.name = scenarioName(id);
    cfg.n    = n;

    const Sphere smokeSource{0.5, 0.5, 0.15, 0.08};

    switch (id) {
        case ScenarioId::S0:
            cfg.rho = kRhoAir;
            break;

        case ScenarioId::S1:
            cfg.rho       = kRhoAir;
            cfg.buoyancyB = 2.0f;
            cfg.hasSource = true;
            cfg.source    = smokeSource;
            break;

        case ScenarioId::S2:
            cfg.rho         = kRhoAir;
            cfg.buoyancyB   = 2.0f;
            cfg.hasSource   = true;
            cfg.source      = smokeSource;
            cfg.hasObstacle = true;
            cfg.obstacle    = Sphere{0.5, 0.5, 0.55, 0.12};
            break;

        case ScenarioId::S3:
            cfg.rho            = kRhoAir;
            cfg.useTemperature = true;
            cfg.alpha          = 0.3f;
            cfg.beta           = 3.0f;
            cfg.coolingK       = 0.5f;
            cfg.hasSource      = true;
            cfg.source         = smokeSource;
            break;

        // Zrcalna slika S1 gore-dolje (test T5): izvor na 1 - 0.15 m i suprotan predznak uzgona.
        case ScenarioId::S4:
            cfg.rho       = kRhoWater;
            cfg.buoyancyB = -2.0f;
            cfg.hasSource = true;
            cfg.source    = Sphere{0.5, 0.5, 0.85, 0.08};
            break;

        // Kap tinte u vodi: samo za vizualizaciju (nije u specifikaciji, ne ulazi u E1-E5 ni T5),
        // pa uvijek koristi izmjene iz --viz. Kap se ubacuje kratko (activeUntil) sa brzinom
        // prema dolje; teza tinta zatim tone i namotava se u vrtlozni prsten.
        case ScenarioId::S5: {
            cfg.rho        = kRhoWater;
            cfg.buoyancyB  = -1.5f;
            cfg.hasSource  = true;
            cfg.vizOnly    = true;
            cfg.steps      = 800;
            cfg.exportEvery = 4;
            cfg.velocityAdvection = AdvectionScheme::SemiLagrange;
            cfg.scalarAdvection   = AdvectionScheme::MacCormack;
            // eps = 8 zadrzava prsten uredan do dna; 16 ga lomi, ali tinta postaje zrnasta (64^3).
            cfg.vorticityEps      = 12.0f;
            cfg.conserveScalarMass = true;
            auto& gs = cfg.gaussian;
            gs.enabled        = true;
            gs.cx = 0.52;
            gs.cy = 0.49;
            gs.cz = 0.85;
            gs.sigma          = 0.05f;
            gs.smokeRate      = 10.0f;
            gs.inflowSpeed    = -0.6f;
            gs.noiseAmplitude = 0.2f;
            gs.activeUntil    = 0.2f;
            gs.seed           = 5;
            cfg.source = Sphere{gs.cx, gs.cy, gs.cz, 3.0 * gs.sigma};
            break;
        }
    }
    return cfg;
}

// Uzroci "glatke cijevi" i sta pomaze su opisani u docs/pregled_uradjenog.md.
void applyVizSettings(SimConfig& cfg) {
    if (cfg.vizOnly) return;   // S5 vec ima svoja podesavanja
    cfg.steps = 800;   // 4 s: dim stigne do plafona, rasiri se i spusti niz zidove
    cfg.exportEvery = 5;

    if (cfg.id == ScenarioId::S0) return;
    // MacCormack za brzinu je na 64^3 pravio sum velicine jedne celije i pruge (i bez suma u
    // izvoru i bez confinementa), pa brzina ostaje semi-Lagrange; ostar je samo prenos dima.
    cfg.velocityAdvection = AdvectionScheme::SemiLagrange;
    cfg.scalarAdvection = AdvectionScheme::MacCormack;
    cfg.vorticityEps = 8.0f;
    cfg.conserveScalarMass = true;

    if (cfg.hasSource && cfg.id != ScenarioId::S4) {
        auto& gs = cfg.gaussian;
        gs.enabled = true;
        gs.cx = cfg.source.cx + 0.02;   // malo van ose, da dim ne ostane savrseno simetrican
        gs.cy = cfg.source.cy - 0.01;
        gs.cz = cfg.source.cz;
        gs.sigma = 0.04f;
        gs.smokeRate = 10.0f;
        gs.thetaRate = cfg.useTemperature ? 10.0f : 0.0f;
        gs.inflowSpeed = 0.3f;
        gs.noiseAmplitude = 0.2f;
        gs.pulseAmplitude = 0.6f;
        gs.pulseFrequency = 1.0f;
    }
    // coolingK = 2.5 1/s je vrijednost podesena za izgled S3; specifikacija (4.3) trazi 0.5 1/s.
    if (cfg.id == ScenarioId::S3) cfg.coolingK = 2.5f;
}

namespace {
bool parseScheme(const std::string& v, AdvectionScheme& out) {
    if (v == "sl" || v == "semilagrange") out = AdvectionScheme::SemiLagrange;
    else if (v == "maccormack") out = AdvectionScheme::MacCormack;
    else if (v == "bfecc") out = AdvectionScheme::BFECC;
    else return false;
    return true;
}
}  // namespace

bool setConfigValue(SimConfig& cfg, const std::string& key, const std::string& value, std::string& error) {
    if (key == "velocityAdvection" || key == "scalarAdvection") {
        AdvectionScheme s;
        if (!parseScheme(value, s)) {
            error = key + ": sl, maccormack ili bfecc";
            return false;
        }
        (key == "velocityAdvection" ? cfg.velocityAdvection : cfg.scalarAdvection) = s;
        return true;
    }
    double v = 0.0;
    try {
        std::size_t used = 0;
        v = std::stod(value, &used);
        if (used != value.size()) throw std::invalid_argument(value);
    } catch (const std::exception&) {
        error = key + ": ocekuje broj, a dobio je '" + value + "'";
        return false;
    }
    auto& gs = cfg.gaussian;
    const struct { const char* name; float* f; double* d; } fields[] = {
        {"vorticityEps", &cfg.vorticityEps, nullptr}, {"coolingK", &cfg.coolingK, nullptr},
        {"buoyancyB", &cfg.buoyancyB, nullptr}, {"alpha", &cfg.alpha, nullptr}, {"beta", &cfg.beta, nullptr},
        {"sigma", &gs.sigma, nullptr}, {"smokeRate", &gs.smokeRate, nullptr}, {"thetaRate", &gs.thetaRate, nullptr},
        {"inflowSpeed", &gs.inflowSpeed, nullptr}, {"noise", &gs.noiseAmplitude, nullptr},
        {"pulseAmplitude", &gs.pulseAmplitude, nullptr}, {"pulseFrequency", &gs.pulseFrequency, nullptr},
        {"activeUntil", &gs.activeUntil, nullptr},
        {"cx", nullptr, &gs.cx}, {"cy", nullptr, &gs.cy}, {"cz", nullptr, &gs.cz},
    };
    for (const auto& f : fields) {
        if (key != f.name) continue;
        if (f.f) *f.f = static_cast<float>(v);
        else *f.d = v;
        return true;
    }
    if (key == "gaussian") {
        gs.enabled = v != 0.0;
        return true;
    }
    if (key == "conserveMass") {
        cfg.conserveScalarMass = v != 0.0;
        return true;
    }
    error = "nepoznat parametar '" + key + "'";
    return false;
}
