// Faza 0: izvor dima/toplote (kugla iz specifikacije ili Gaussov izvor za vizualizaciju).
#include "FluidSolver.h"

#include <algorithm>
#include <cmath>

#include "HashNoise.h"

// Izvor se ne mijenja kroz vrijeme, pa se njegove celije odrede jednom umjesto u svakom koraku.
void FluidSolver::buildSourceCells() {
    sourceCells_.clear();
    gaussianCells_.clear();
    gaussianFacesW_.clear();
    gaussianFacesU_.clear();
    gaussianFacesV_.clear();
    if (!cfg_.hasSource) return;

    const int    n = grid_.n();
    const double h = 1.0 / n;
    if (cfg_.gaussian.enabled) {
        const auto& gs = cfg_.gaussian;
        // Ispod 1e-3 doprinos je nevidljiv, a odsijecanje cuva listu kratkom (oko 3 sigma).
        constexpr double kMinWeight = 1e-3;
        auto weight = [&](double x, double y, double z) {
            const double dx = x - gs.cx, dy = y - gs.cy, dz = z - gs.cz;
            return std::exp(-(dx * dx + dy * dy + dz * dz) / (static_cast<double>(gs.sigma) * gs.sigma));
            };
        // Tezina za brzinu: kao za dim, a uz jetLength > 0 jos i duz ose mlaza (vidi SimConfig.h).
        const double axisLen = std::sqrt(static_cast<double>(gs.inflowU) * gs.inflowU +
            static_cast<double>(gs.inflowV) * gs.inflowV + static_cast<double>(gs.inflowSpeed) * gs.inflowSpeed);
        const bool   jet = gs.jetLength > 0.0f && axisLen > 0.0;
        const double ax = jet ? gs.inflowU / axisLen : 0.0, ay = jet ? gs.inflowV / axisLen : 0.0,
            az = jet ? gs.inflowSpeed / axisLen : 0.0;
        auto faceWeight = [&](double x, double y, double z) {
            const double g = weight(x, y, z);
            if (!jet) return g;
            const double dx = x - gs.cx, dy = y - gs.cy, dz = z - gs.cz;
            const double s = dx * ax + dy * ay + dz * az;            // udaljenost duz ose
            if (s <= 0.0 || s >= gs.jetLength) return g;
            const double t = s / gs.jetLength;
            const double taper = 0.5 * (1.0 + std::cos(3.141592653589793 * t));
            const double sig = gs.sigma * (1.0 + gs.jetSpread * t);
            const double r2 = std::max(0.0, dx * dx + dy * dy + dz * dz - s * s);
            return std::max(g, taper * std::exp(-r2 / (sig * sig)));
            };
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i) {
                    const double g = weight((i + 0.5) * h, (j + 0.5) * h, (k + 0.5) * h);
                    if (g >= kMinWeight && grid_.isFluid(i, j, k)) {
                        gaussianCells_.push_back({ grid_.idxC(i, j, k), i, j, k, static_cast<float>(g) });
                        sourceCells_.push_back(grid_.idxC(i, j, k));
                    }
                }
        for (int k = 1; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i) {
                    const double g = faceWeight((i + 0.5) * h, (j + 0.5) * h, k * h);
                    if (g >= kMinWeight && !grid_.blockedW(i, j, k))
                        gaussianFacesW_.push_back({ grid_.idxW(i, j, k), i, j, k, static_cast<float>(g) });
                }
        // Stranice u (okomite na x): centar na (i h, (j + 0.5) h, (k + 0.5) h), i = 1..n-1
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 1; i < n; ++i) {
                    const double g = faceWeight(i * h, (j + 0.5) * h, (k + 0.5) * h);
                    if (g >= kMinWeight && !grid_.blockedU(i, j, k))
                        gaussianFacesU_.push_back({ grid_.idxU(i, j, k), i, j, k, static_cast<float>(g) });
                }
        // Stranice v (okomite na y): centar na ((i + 0.5) h, j h, (k + 0.5) h), j = 1..n-1
        for (int k = 0; k < n; ++k)
            for (int j = 1; j < n; ++j)
                for (int i = 0; i < n; ++i) {
                    const double g = faceWeight((i + 0.5) * h, j * h, (k + 0.5) * h);
                    if (g >= kMinWeight && !grid_.blockedV(i, j, k))
                        gaussianFacesV_.push_back({ grid_.idxV(i, j, k), i, j, k, static_cast<float>(g) });
                }
        return;
    }
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (grid_.isFluid(i, j, k) &&
                    cfg_.source.contains((i + 0.5) * h, (j + 0.5) * h, (k + 0.5) * h))
                    sourceCells_.push_back(grid_.idxC(i, j, k));
}

void FluidSolver::applySource() {
    if (cfg_.gaussian.enabled) {
        applyGaussianSource();
        return;
    }
    for (std::size_t idx : sourceCells_) {
        grid_.c[idx] = 1.0f;
        if (cfg_.useTemperature) grid_.theta[idx] = 1.0f;
    }
}

// Sum ima razlicit seed za c, theta i brzinu, da ta tri polja ne dobiju istu sliku suma.
// Faktor pulsiranja zavisi samo od vremena, pa ga GPU verzija moze dobiti kao uniform
// izracunat na CPU-u (isti sin() za sve implementacije).
void FluidSolver::applyGaussianSource() {
    const auto& gs = cfg_.gaussian;
    // Granica u cijelim koracima: 40 * 0.005f u float-u pada tacno na granicu 0.2 s, pa bi
    // poredjenje vremena moglo dati jedan korak vise ili manje zavisno od zaokruzivanja.
    if (steps_ >= std::round(static_cast<double>(gs.activeUntil) / cfg_.dt)) return;
    const float time = static_cast<float>(steps_) * cfg_.dt;

    constexpr double kTwoPi = 6.283185307179586;
    // Uz pulseAmplitude > 1 puls je dio perioda 0 (izvor miruje izmedju naleta); nikad nije negativan.
    const float pulse = std::max(0.0f, 1.0f + gs.pulseAmplitude *
        static_cast<float>(std::sin(kTwoPi * static_cast<double>(gs.pulseFrequency) * static_cast<double>(time))));
    // Postepeni start (rampTime > 0): smoothstep od 0 do 1, pa izvor ne "eksplodira" u prvom koraku.
    float ramp = 1.0f;
    if (gs.rampTime > 0.0f) {
        const float x = std::min(1.0f, time / gs.rampTime);
        ramp = x * x * (3.0f - 2.0f * x);
    }
    // Nepravilni naleti (gustAmplitude > 0): zbir tri sinusa nesamjerljivih frekvencija, mnozi i dim i brzinu.
    float gust = 1.0f;
    if (gs.gustAmplitude > 0.0f) {
        const double ft = kTwoPi * static_cast<double>(gs.gustFrequency) * static_cast<double>(time);
        const double s = 0.55 * std::sin(ft) + 0.30 * std::sin(2.13 * ft + 1.7) + 0.15 * std::sin(4.37 * ft + 4.1);
        gust = std::max(0.0f, 1.0f + gs.gustAmplitude * static_cast<float>(s));
    }
    const float smokeStep = gs.smokeRate * cfg_.dt * pulse * ramp * gust;
    const float thetaStep = gs.thetaRate * cfg_.dt * pulse * ramp * gust;
    // Ciljna brzina: uz pulseInflow i ona prati puls (dah), a uz rampTime krece od nule.
    const float inflowScale = ramp * gust * (gs.pulseInflow ? std::max(0.0f, pulse) : 1.0f);
    Grid3D& g = grid_;

    // Faza 1, B5: svaki uzorak ima svoj idx (listu pravi buildSourceCells, bez ponavljanja), a sum zavisi samo od
    // (i, j, k, steps_, seed), pa redoslijed izvrsavanja ne mijenja rezultat. Ravna petlja: schedule(static).
    const int cellCount = static_cast<int>(gaussianCells_.size());
#pragma omp parallel for schedule(static) if(omp_)
    for (int m = 0; m < cellCount; ++m) {
        const WeightedSample& s = gaussianCells_[static_cast<std::size_t>(m)];
        const float noiseC = 1.0f + gs.noiseAmplitude * hashSigned(s.i, s.j, s.k, steps_, gs.seed);
        g.c[s.idx] = std::min(1.0f, g.c[s.idx] + s.weight * smokeStep * noiseC);
        if (cfg_.useTemperature) {
            const float noiseT = 1.0f + gs.noiseAmplitude * hashSigned(s.i, s.j, s.k, steps_, gs.seed + 1u);
            g.theta[s.idx] = std::min(1.0f, g.theta[s.idx] + s.weight * thetaStep * noiseT);
        }
    }
    // Komponenta brzine se priblizava ciljnoj srazmjerno tezini: u centru izvora skoro je postigne,
    // na rubu je gotovo ne mijenja, pa na rubu izvora nema skoka brzine. Komponente sa ciljem 0 se ne
    // diraju (inace bi izvor kocio strujanje kroz sebe); ranije se inflowU/inflowV nisu primjenjivali.
    // Uz njihanje (wobbleAngle > 0) se zadaju sve tri komponente, jer nagnut smjer ima i one koje su u osi 0.
    const bool wobble = gs.wobbleAngle > 0.0f;
    float tu = gs.inflowU, tv = gs.inflowV, tw = gs.inflowSpeed;
    if (wobble) {
        // Osa a = smjer izvora; p1, p2 okomiti na nju. Smjer = a + nagib u ravni (p1, p2), pa normiran.
        const double len = std::sqrt(static_cast<double>(tu) * tu + static_cast<double>(tv) * tv +
            static_cast<double>(tw) * tw);
        if (len > 0.0) {
            const double ax = tu / len, ay = tv / len, az = tw / len;
            double p1x = ay, p1y = -ax;                           // a x z (vodoravno)
            double p1l = std::sqrt(p1x * p1x + p1y * p1y);
            if (p1l < 1e-6) { p1x = 1.0; p1y = 0.0; p1l = 1.0; }  // os izvora je uspravna
            p1x /= p1l; p1y /= p1l;
            const double p2x = -az * p1y, p2y = az * p1x, p2z = ax * p1y - ay * p1x;   // a x p1
            const double ft = kTwoPi * static_cast<double>(gs.wobbleFrequency) * static_cast<double>(time);
            const double w1 = gs.wobbleAngle * (0.7 * std::sin(ft) + 0.3 * std::sin(2.71 * ft + 2.3));
            const double w2 = gs.wobbleAngle * (0.7 * std::sin(1.37 * ft + 0.9) + 0.3 * std::sin(3.19 * ft + 5.1));
            const double dx = ax + w1 * p1x + w2 * p2x, dy = ay + w1 * p1y + w2 * p2y, dz = az + w2 * p2z;
            const double dl = std::sqrt(dx * dx + dy * dy + dz * dz);
            tu = static_cast<float>(len * dx / dl);
            tv = static_cast<float>(len * dy / dl);
            tw = static_cast<float>(len * dz / dl);
        }
    }
    // B5: komponenta brzine se priblizava cilju na svakoj stranici iz liste. Bez lambde, jer MSVC ne dozvoljava da
    // klauzule #pragma omp unutar lambde koriste uhvacene varijable. Svaka stranica ima svoj idx u svom polju.
    struct FaceSet { std::vector<float>* field; const std::vector<WeightedSample>* faces; float speed; unsigned salt; };
    const FaceSet sets[3] = { { &g.w, &gaussianFacesW_, tw * inflowScale, 2u },
                              { &g.u, &gaussianFacesU_, tu * inflowScale, 3u },
                              { &g.v, &gaussianFacesV_, tv * inflowScale, 4u } };
    for (const FaceSet& fs : sets) {
        if (fs.speed == 0.0f && !wobble) continue;
        std::vector<float>& field = *fs.field;
        const std::vector<WeightedSample>& faces = *fs.faces;
        const float                          speed = fs.speed;
        const unsigned                       salt = fs.salt;
        const int                            count = static_cast<int>(faces.size());
#pragma omp parallel for schedule(static) if(omp_)
        for (int m = 0; m < count; ++m) {
            const WeightedSample& s = faces[static_cast<std::size_t>(m)];
            const float target = speed * (1.0f + gs.noiseAmplitude * hashSigned(s.i, s.j, s.k, steps_, gs.seed + salt));
            field[s.idx] += s.weight * (target - field[s.idx]);
        }
    }
}