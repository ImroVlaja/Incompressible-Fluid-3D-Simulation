#pragma once

#include <string>

enum class ScenarioId { S0, S1, S2, S3, S4 };

struct Sphere {
    double cx = 0.0, cy = 0.0, cz = 0.0;  // centar [m]
    double r = 0.0;

    bool contains(double x, double y, double z) const {
        const double dx = x - cx, dy = y - cy, dz = z - cz;
        return dx * dx + dy * dy + dz * dz <= r * r;
    }
};

enum class AdvectionScheme { SemiLagrange, MacCormack, BFECC };

struct SimConfig {
    ScenarioId  id = ScenarioId::S0;
    std::string name = "S0";

    int n = 32;     // celija po osi
    float dt = 0.005f;
    int steps = 200;     // broj koraka za mjerenja (1 s)
    float rho = 1.2f;   // gustina fluida [kg/m^3]

    // -- solver pritiska 
    int jacobiIters = 80;   // K broj iteracija
    float tolerance = 1e-3f;  // relativni rezidual
    bool  pressureToTolerance = false;  // false: tacno K iteracija (mjerenje), true: do tolerance (tacnost)
    int   maxPressureIters = 5000;   // sigurnosna granica za rad do tolerance

    // --- dijagnostika (faza 7) ---
    int   diagnosticsEvery = 10;  // svakih toliko koraka ("povremeno"); 0 = iskljuceno

    // --- uzgon 
    float buoyancyB = 0.0f;
    // puni oblik (S3): fz = -alpha * c + beta * theta
    bool  useTemperature = false;
    float alpha = 0.0f;  // [m/s^2]
    float beta = 0.0f; // [m/s^2]
    float coolingK = 0.0f;  // [1/s]

    // --- geometrija ---
    bool hasSource = false;
    Sphere source;          // c = 1 (i theta = 1) u svakom koraku
    bool  hasObstacle = false;
    Sphere obstacle;        // cvrsta kugla

    AdvectionScheme advection = AdvectionScheme::SemiLagrange; // MacCormack ili BFECC za ostriji dim
    bool            rk2Backtrace = false;                         // true = RK2 (midpoint) umjesto Eulera
    float           vorticityEps = 0.0f;                          // 0 = iskljuceno; tipicno 1–5
};

// Pravi konfiguraciju za dati scenarij i velicinu mreze.
SimConfig makeScenario(ScenarioId id, int n);

// "S0".."S4" (ili "s1", "1") -> ScenarioId; baca std::invalid_argument.
ScenarioId parseScenario(const std::string& s);

const char* scenarioName(ScenarioId id);