#pragma once

#include <string>

// S5 (kap tinte) je samo za vizualizaciju i nije dio specifikacije.
enum class ScenarioId { S0, S1, S2, S3, S4, S5 };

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
    int   exportEvery = 10;    // podrazumijevani --export-every
    bool  vizOnly = false;     // scenarij postoji samo za vizualizaciju (S5)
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

    // Izvan specifikacije (sve iskljuceno u S0-S4, ukljucuje se sa --viz).
    AdvectionScheme velocityAdvection = AdvectionScheme::SemiLagrange;
    AdvectionScheme scalarAdvection = AdvectionScheme::SemiLagrange;   // c i theta
    bool            rk2Backtrace = false;
    float           vorticityEps = 0.0f;  // 0 = iskljuceno
    // Ni semi-Lagrange ni MacCormack ne cuvaju kolicinu dima (izmjereno u S5 na 32^3 za 200 koraka:
    // SL gubi oko 24 %, MacCormack dodaje 30-60 %), pa se c i theta poslije advekcije skaliraju
    // na kolicinu prije advekcije.
    bool            conserveScalarMass = false;

    // Gaussov izvor umjesto kugle sa c = 1: c += g * rate * dt * (1 + sum), g = exp(-(r/sigma)^2).
    // Tvrda kugla sa c = 1 u svakom koraku daje glatku cijev konstantne debljine; meki rub,
    // sum i pulsiranje daju neravnine iz kojih rastu vrtlozi.
    struct GaussianSource {
        bool   enabled = false;
        double cx = 0.5, cy = 0.5, cz = 0.15;   // [m]
        float  sigma = 0.04f;                    // [m]
        float  smokeRate = 0.0f;                 // [1/s]
        float  thetaRate = 0.0f;                 // [1/s], samo uz useTemperature
        float  inflowSpeed = 0.0f;               // [m/s], ciljna w u izvoru (negativno = prema dolje)
        float  noiseAmplitude = 0.0f;            // relativno, npr. 0.2 = +-20 %
        float  pulseAmplitude = 0.0f;            // relativno
        float  pulseFrequency = 0.0f;            // [Hz]
        float  activeUntil = 1e30f;              // [s]; poslije toga izvor ne radi (kap tinte)
        unsigned seed = 1;
    } gaussian;
};

SimConfig makeScenario(ScenarioId id, int n);

// Izmjene samo za vizualizaciju (--viz); scenariji iz specifikacije ostaju netaknuti.
void applyVizSettings(SimConfig& cfg);

// Promjena jednog parametra po imenu (--set kljuc=vrijednost uz --viz), za podesavanje izgleda
// bez ponovnog prevodjenja. Kljucevi: vorticityEps, coolingK, buoyancyB, alpha, beta,
// velocityAdvection/scalarAdvection (sl|maccormack|bfecc), gaussian (0/1), sigma, smokeRate,
// thetaRate, inflowSpeed, noise, pulseAmplitude, pulseFrequency, activeUntil, cx, cy, cz,
// conserveMass (0/1).
bool setConfigValue(SimConfig& cfg, const std::string& key, const std::string& value, std::string& error);

// Prihvata "S0".."S5", "s1" ili "1"; baca std::invalid_argument.
ScenarioId parseScenario(const std::string& s);

const char* scenarioName(ScenarioId id);
