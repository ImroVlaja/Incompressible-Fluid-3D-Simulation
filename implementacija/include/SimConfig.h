#pragma once

#include <string>

enum class ScenarioId { S0, S1, S2, S3, S4 };

struct Sphere {
    double cx = 0.0, cy = 0.0, cz = 0.0;  // [m]
    double r = 0.0;                       // [m]

    bool contains(double x, double y, double z) const {
        const double dx = x - cx, dy = y - cy, dz = z - cz;
        return dx * dx + dy * dy + dz * dz <= r * r;
    }
};

enum class AdvectionScheme { SemiLagrange, MacCormack, BFECC };

struct SimConfig {
    ScenarioId  id = ScenarioId::S0;
    std::string name = "S0";

    int   n = 32;          // N: broj celija po osi, h = 1/N
    float dt = 0.005f;     // [s], fiksan u svim scenarijima (spec. 2.9)
    int   steps = 200;
    float rho = 1.2f;      // [kg/m^3]

    int   jacobiIters = 80;              // K
    float tolerance = 1e-3f;             // relativni rezidual
    // false: tacno K iteracija, da sve implementacije rade isti posao (mjerenje brzine);
    // true: iteracije do tolerance (provjera tacnosti), spec. 2.7
    bool  pressureToTolerance = false;
    int   maxPressureIters = 5000;

    int   diagnosticsEvery = 10;  // 0 = iskljuceno

    // fz = b * c (S1, S2, S4) ili fz = -alpha * c + beta * theta (S3), formula (4)
    float buoyancyB = 0.0f;        // [m/s^2]
    bool  useTemperature = false;
    float alpha = 0.0f;            // [m/s^2]
    float beta = 0.0f;             // [m/s^2]
    float coolingK = 0.0f;         // [1/s]

    bool   hasSource = false;
    Sphere source;
    bool   hasObstacle = false;
    Sphere obstacle;

    // Izvan specifikacije (sve iskljuceno u S0-S4): ostrija advekcija i vorticity confinement.
    AdvectionScheme advection = AdvectionScheme::SemiLagrange;
    bool            rk2Backtrace = false;
    float           vorticityEps = 0.0f;  // 0 = iskljuceno
};

SimConfig makeScenario(ScenarioId id, int n);

// Prihvata "S0".."S4", "s1" ili "1"; baca std::invalid_argument.
ScenarioId parseScenario(const std::string& s);

const char* scenarioName(ScenarioId id);
