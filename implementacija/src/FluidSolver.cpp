#include "FluidSolver.h"

#include <algorithm>
#include <cmath>

#include "HashNoise.h"
#include "MeshVoxelizer.h"

FluidSolver::FluidSolver(const SimConfig& cfg) : cfg_(cfg), grid_(cfg.n) {
    if (cfg_.hasMesh) mesh_ = buildPlacedMesh(cfg_.mesh);   // baca izuzetak ako mreza nije valjana
    div_.assign(grid_.cellCount(), 0.0f);
    pNew_.assign(grid_.cellCount(), 0.0f);
    u2_.assign(grid_.uCount(), 0.0f);
    v2_.assign(grid_.vCount(), 0.0f);
    w2_.assign(grid_.wCount(), 0.0f);
    c2_.assign(grid_.cellCount(), 0.0f);
    theta2_.assign(grid_.cellCount(), 0.0f);
    reset();
}

void FluidSolver::reset() {
    grid_.clearFields();
    std::fill(div_.begin(), div_.end(), 0.0f);
    std::fill(pNew_.begin(), pNew_.end(), 0.0f);
    buildObstacleMask();
    buildSourceCells();
    steps_ = 0;
    lastDiag_ = Diagnostics{};
    diagCount_ = 0;
    peakCfl_ = 0.0;
    times_ = PhaseTimes{};
    lastPressureIters_ = 0;
    lastRelResidual_ = 0.0;
}

void FluidSolver::step() {
    timed(Phase::Source, [&] { applySource(); });
    timed(Phase::Advection, [&] { advect(); });
    timed(Phase::Forces, [&] { applyForces(); });
    timed(Phase::Boundaries, [&] { applyBoundaries(); });
    timed(Phase::Divergence, [&] { computeDivergence(); });
    timed(Phase::Pressure, [&] {
        if (cfg_.pressureToTolerance)
            solvePressureToTolerance(cfg_.tolerance, cfg_.maxPressureIters);
        else
            solvePressure();
        });
    timed(Phase::Projection, [&] { projectVelocity(); });
    ++steps_;
    if (cfg_.diagnosticsEvery > 0 && steps_ % cfg_.diagnosticsEvery == 0) {
        timed(Phase::Diagnostics, [&] {
            lastDiag_ = computeDiagnostics();
            ++diagCount_;
            peakCfl_ = std::max(peakCfl_, lastDiag_.cfl);
            });
    }
}

// Spec. 2.9: celija je cvrsta ako joj je centar unutar kugle.
// Faktor 1 / sum(a) za Jacobijevu iteraciju sa djelimicnim stranicama; 0 za cvrste celije i fluidne celije
// bez ijedne otvorene stranice (nemaju jednacinu pritiska).
void FluidSolver::buildInvDiag() {
    invDiag_.clear();
    if (!grid_.hasFractions()) return;
    const Grid3D& g = grid_;
    const int     n = g.n();
    invDiag_.assign(g.cellCount(), 0.0f);
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t idx = g.idxC(i, j, k);
                if (g.solid[idx]) continue;
                const float sum = g.au[g.idxU(i, j, k)] + g.au[g.idxU(i + 1, j, k)] + g.av[g.idxV(i, j, k)] +
                    g.av[g.idxV(i, j + 1, k)] + g.aw[g.idxW(i, j, k)] + g.aw[g.idxW(i, j, k + 1)];
                invDiag_[idx] = sum > 0.0f ? 1.0f / sum : 0.0f;
            }
}

void FluidSolver::buildObstacleMask() {
    // Mreza se pretvara u masku/udjele samo jednom: clearFields() ih ne dira, pa reset() (npr. poslije
    // zagrijavanja) ne mora ponovo uzorkovati povrs.
    if (cfg_.hasMesh) {
        if (!maskBuilt_) {
            meshStats_ = voxelizeMesh(mesh_, grid_, cfg_.mesh);
            maskBuilt_ = true;
            buildInvDiag();
        }
        return;
    }
    grid_.clearFractions();
    invDiag_.clear();
    std::fill(grid_.solid.begin(), grid_.solid.end(), std::uint8_t{ 0 });
    if (!cfg_.hasObstacle) return;

    const int    n = grid_.n();
    const double h = 1.0 / n;
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (cfg_.obstacle.contains((i + 0.5) * h, (j + 0.5) * h, (k + 0.5) * h))
                    grid_.setSolid(i, j, k, true);
}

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

    for (const WeightedSample& s : gaussianCells_) {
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
    auto relax = [&](std::vector<float>& field, const std::vector<WeightedSample>& faces, float speed, unsigned salt) {
        if (speed == 0.0f && !wobble) return;
        for (const WeightedSample& s : faces) {
            const float target = speed * (1.0f + gs.noiseAmplitude * hashSigned(s.i, s.j, s.k, steps_, gs.seed + salt));
            field[s.idx] += s.weight * (target - field[s.idx]);
        }
    };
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
    relax(g.w, gaussianFacesW_, tw * inflowScale, 2u);
    relax(g.u, gaussianFacesU_, tu * inflowScale, 3u);
    relax(g.v, gaussianFacesV_, tv * inflowScale, 4u);
}

// Zid je nepropustan i bez trenja (spec. 2.9): nula je samo komponenta okomita na zid, tj.
// brzina na stranici kojoj je bar jedna od dvije susjedne celije cvrsta.
void FluidSolver::applyBoundaries() {
    Grid3D& g = grid_;
    const int n = g.n();

    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i <= n; ++i)
                if (g.blockedU(i, j, k)) g.u[g.idxU(i, j, k)] = 0.0f;

    for (int k = 0; k < n; ++k)
        for (int j = 0; j <= n; ++j)
            for (int i = 0; i < n; ++i)
                if (g.blockedV(i, j, k)) g.v[g.idxV(i, j, k)] = 0.0f;

    for (int k = 0; k <= n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (g.blockedW(i, j, k)) g.w[g.idxW(i, j, k)] = 0.0f;
}

// Formula (7): d = [(u_{i+1} - u_i) + (v_{j+1} - v_j) + (w_{k+1} - w_k)] / h.
// Na MAC mrezi celija (i,j,k) ima lijevu stranicu u(i) i desnu u(i+1).
void FluidSolver::computeDivergence() {
    const Grid3D& g = grid_;
    const int     n = g.n();
    const float   invH = 1.0f / g.h();

    // Djelimicne stranice: d = sum(a * u po stranicama) / h, tj. tok kroz otvorenu povrsinu.
    if (g.hasFractions()) {
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i) {
                    const std::size_t idx = g.idxC(i, j, k);
                    if (g.solid[idx]) {
                        div_[idx] = 0.0f;
                        continue;
                    }
                    const std::size_t ul = g.idxU(i, j, k), ur = g.idxU(i + 1, j, k);
                    const std::size_t vl = g.idxV(i, j, k), vr = g.idxV(i, j + 1, k);
                    const std::size_t wl = g.idxW(i, j, k), wr = g.idxW(i, j, k + 1);
                    const float du = g.au[ur] * g.u[ur] - g.au[ul] * g.u[ul];
                    const float dv = g.av[vr] * g.v[vr] - g.av[vl] * g.v[vl];
                    const float dw = g.aw[wr] * g.w[wr] - g.aw[wl] * g.w[wl];
                    div_[idx] = (du + dv + dw) * invH;
                }
        return;
    }

    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t idx = g.idxC(i, j, k);
                if (g.solid[idx]) {
                    div_[idx] = 0.0f;
                    continue;
                }
                const float du = g.u[g.idxU(i + 1, j, k)] - g.u[g.idxU(i, j, k)];
                const float dv = g.v[g.idxV(i, j + 1, k)] - g.v[g.idxV(i, j, k)];
                const float dw = g.w[g.idxW(i, j, k + 1)] - g.w[g.idxW(i, j, k)];
                div_[idx] = (du + dv + dw) * invH;
            }
}

double FluidSolver::maxAbsDivergence() const {
    double m = 0.0;
    for (std::size_t idx = 0; idx < div_.size(); ++idx)
        if (!grid_.solid[idx]) m = std::max(m, std::abs(static_cast<double>(div_[idx])));
    return m;
}

// Formula (8): p_novo = [sum p_susjed - (rho h^2 / dt) d] / n, suma po fluidnim susjedima.
// Brojanjem samo fluidnih susjeda u n je ugradjen uslov da kroz zid nema protoka
// (Bridson 2007, pogl. 4).
void FluidSolver::jacobiIteration() {
    if (grid_.hasFractions()) {
        jacobiIterationFractions();
        return;
    }
    const Grid3D& g = grid_;
    const int     n = g.n();
    const float   h = g.h();
    const float   coef = cfg_.rho * h * h / cfg_.dt;
    const std::vector<float>& pOld = g.p;

    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t idx = g.idxC(i, j, k);
                if (g.solid[idx]) {
                    pNew_[idx] = 0.0f;
                    continue;
                }
                float sum = 0.0f;
                int   cnt = 0;
                if (g.isFluid(i - 1, j, k)) { sum += pOld[g.idxC(i - 1, j, k)]; ++cnt; }
                if (g.isFluid(i + 1, j, k)) { sum += pOld[g.idxC(i + 1, j, k)]; ++cnt; }
                if (g.isFluid(i, j - 1, k)) { sum += pOld[g.idxC(i, j - 1, k)]; ++cnt; }
                if (g.isFluid(i, j + 1, k)) { sum += pOld[g.idxC(i, j + 1, k)]; ++cnt; }
                if (g.isFluid(i, j, k - 1)) { sum += pOld[g.idxC(i, j, k - 1)]; ++cnt; }
                if (g.isFluid(i, j, k + 1)) { sum += pOld[g.idxC(i, j, k + 1)]; ++cnt; }
                // Fluidna celija potpuno okruzena cvrstim nema jednacinu pritiska.
                pNew_[idx] = cnt > 0 ? (sum - coef * div_[idx]) / static_cast<float>(cnt) : 0.0f;
            }
    grid_.p.swap(pNew_);
}

void FluidSolver::pressureIteration() {
    if (cfg_.pressureSolver == PressureSolver::RedBlack) {
        redBlackSweep(0);
        redBlackSweep(1);
    }
    else {
        jacobiIteration();
    }
}

// Crno-crveni Gauss-Seidel / SOR (izvan specifikacije). Celije se dijele u dvije boje po parnosti
// i + j + k; svih susjeda neke celije je suprotne boje, pa se jedna boja azurira "u mjestu" iz vec
// azuriranih vrijednosti druge. Za razliku od Jacobija:
//   - nema drugog bafera (pNew_) ni zamjene, pa je manje prometa kroz memoriju,
//   - nove vrijednosti se koriste odmah, pa je konvergencija oko dva puta brza po iteraciji
//     (faktor konvergencije se kvadrira), a sa omega ~ 1.8 jos mnogo brza (SOR),
//   - svaka boja je potpuno paralelna (nema zavisnosti unutar boje), pa se OpenMP/GPU verzija
//     pise kao dvije paralelne petlje.
// Jedna "iteracija" = crvena + crna polusweep, pa kosta kao jedna Jacobijeva.
void FluidSolver::redBlackSweep(int color) {
    Grid3D& g = grid_;
    const int   n = g.n();
    const float h = g.h();
    const float coef = cfg_.rho * h * h / cfg_.dt;
    const float omega = cfg_.sorOmega;
    float* p = g.p.data();
    const float* div = div_.data();
    const std::size_t sn = static_cast<std::size_t>(n), nn = sn * sn;

    if (g.hasFractions()) {
        const float* au = g.au.data();
        const float* av = g.av.data();
        const float* aw = g.aw.data();
        const float* invDiag = invDiag_.data();
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j) {
                const std::size_t row = sn * (static_cast<std::size_t>(j) + sn * k);
                const std::size_t uRow = (sn + 1) * (static_cast<std::size_t>(j) + sn * k);
                const std::size_t vRow = sn * (static_cast<std::size_t>(j) + (sn + 1) * static_cast<std::size_t>(k));
                for (int i = (color ^ j ^ k) & 1; i < n; i += 2) {
                    const std::size_t idx = row + i;
                    const float       id = invDiag[idx];
                    if (id == 0.0f) { p[idx] = 0.0f; continue; }
                    float sum = 0.0f, a;
                    a = au[uRow + i];      if (a > 0.0f) sum += a * p[idx - 1];
                    a = au[uRow + i + 1];  if (a > 0.0f) sum += a * p[idx + 1];
                    a = av[vRow + i];      if (a > 0.0f) sum += a * p[idx - sn];
                    a = av[vRow + i + sn]; if (a > 0.0f) sum += a * p[idx + sn];
                    a = aw[idx];           if (a > 0.0f) sum += a * p[idx - nn];
                    a = aw[idx + nn];      if (a > 0.0f) sum += a * p[idx + nn];
                    const float gs = (sum - coef * div[idx]) * id;
                    p[idx] = omega == 1.0f ? gs : p[idx] + omega * (gs - p[idx]);
                }
            }
        return;
    }

    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = (color ^ j ^ k) & 1; i < n; i += 2) {
                const std::size_t idx = g.idxC(i, j, k);
                if (g.solid[idx]) { p[idx] = 0.0f; continue; }
                float sum = 0.0f;
                int   cnt = 0;
                if (g.isFluid(i - 1, j, k)) { sum += p[idx - 1]; ++cnt; }
                if (g.isFluid(i + 1, j, k)) { sum += p[idx + 1]; ++cnt; }
                if (g.isFluid(i, j - 1, k)) { sum += p[idx - sn]; ++cnt; }
                if (g.isFluid(i, j + 1, k)) { sum += p[idx + sn]; ++cnt; }
                if (g.isFluid(i, j, k - 1)) { sum += p[idx - nn]; ++cnt; }
                if (g.isFluid(i, j, k + 1)) { sum += p[idx + nn]; ++cnt; }
                const float gs = cnt > 0 ? (sum - coef * div[idx]) / static_cast<float>(cnt) : 0.0f;
                p[idx] = omega == 1.0f ? gs : p[idx] + omega * (gs - p[idx]);
            }
}

// Isto kao jacobiIteration(), ali sa udjelima otvorenosti stranica (djelimicne stranice, Batty i dr. 2007):
//   sum_f a_f (p_f - p) = (rho h^2 / dt) d,   d = sum(a u po stranicama) / h
//   p_novo = [sum a_f p_f - (rho h^2 / dt) d] / sum a_f
// Za a iz {0, 1} to je tacno formula (8) sa brojanjem fluidnih susjeda. Stranica sa a > 0 uvijek ima
// fluidnog susjeda unutar kutije (zidovi i cvrste celije imaju a = 0), pa pristup pOld[idx +- 1] je siguran.
void FluidSolver::jacobiIterationFractions() {
    const Grid3D& g = grid_;
    const int     n = g.n();
    const float   h = g.h();
    const float   coef = cfg_.rho * h * h / cfg_.dt;
    const float* pOld = g.p.data();
    const float* au = g.au.data();
    const float* av = g.av.data();
    const float* aw = g.aw.data();
    const float* invDiag = invDiag_.data();
    const float* div = div_.data();
    float* pNew = pNew_.data();
    const std::size_t nn = static_cast<std::size_t>(n) * n;
    const std::size_t sn = static_cast<std::size_t>(n);

    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j) {
            const std::size_t row = sn * (static_cast<std::size_t>(j) + sn * k);                          // idxC(0,j,k)
            const std::size_t uRow = (sn + 1) * (static_cast<std::size_t>(j) + sn * k);                   // idxU(0,j,k)
            const std::size_t vRow = sn * (static_cast<std::size_t>(j) + (sn + 1) * static_cast<std::size_t>(k));  // idxV(0,j,k)
            for (int i = 0; i < n; ++i) {
                const std::size_t idx = row + i;
                const float       id = invDiag[idx];
                if (id == 0.0f) {
                    pNew[idx] = 0.0f;
                    continue;
                }
                float sum = 0.0f, a;
                a = au[uRow + i];          if (a > 0.0f) sum += a * pOld[idx - 1];
                a = au[uRow + i + 1];      if (a > 0.0f) sum += a * pOld[idx + 1];
                a = av[vRow + i];          if (a > 0.0f) sum += a * pOld[idx - sn];
                a = av[vRow + i + sn];     if (a > 0.0f) sum += a * pOld[idx + sn];
                a = aw[idx];               if (a > 0.0f) sum += a * pOld[idx - nn];
                a = aw[idx + nn];          if (a > 0.0f) sum += a * pOld[idx + nn];
                pNew[idx] = (sum - coef * div[idx]) * id;
            }
        }
    grid_.p.swap(pNew_);
}

// Suma u double (spec. 5.2): redoslijed sabiranja ne smije primjetno mijenjati rezultat.
void FluidSolver::subtractMeanPressure() {
    double sum = 0.0;
    std::size_t cnt = 0;
    for (std::size_t idx = 0; idx < grid_.p.size(); ++idx)
        if (!grid_.solid[idx]) { sum += grid_.p[idx]; ++cnt; }
    if (cnt == 0) return;
    const float mean = static_cast<float>(sum / static_cast<double>(cnt));
    for (std::size_t idx = 0; idx < grid_.p.size(); ++idx)
        if (!grid_.solid[idx]) grid_.p[idx] -= mean;
}

// grid_.p se ne brise: pritisak iz proslog koraka je pocetna vrijednost, jer se sporo mijenja
// (spec. 2.7).
void FluidSolver::solvePressure() {
    for (int m = 0; m < cfg_.jacobiIters; ++m) pressureIteration();
    subtractMeanPressure();
    lastPressureIters_ = cfg_.jacobiIters;
}

int FluidSolver::solvePressureToTolerance(float tol, int maxIters) {
    const double r0 = pressureResidual();
    int    m = 0;
    double rel = 0.0;
    if (r0 > 0.0) {
        rel = 1.0;
        while (m < maxIters && rel > static_cast<double>(tol)) {
            pressureIteration();
            ++m;
            rel = pressureResidual() / r0;
        }
    }
    subtractMeanPressure();
    lastPressureIters_ = m;
    lastRelResidual_ = rel;
    return m;
}

double FluidSolver::pressureResidual() const {
    const Grid3D& g = grid_;
    const int     n = g.n();
    const double  h = g.h();
    const double  rhsScale = static_cast<double>(cfg_.rho) / static_cast<double>(cfg_.dt);

    double acc = 0.0;
    if (g.hasFractions()) {
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i) {
                    const std::size_t idx = g.idxC(i, j, k);
                    if (g.solid[idx]) continue;
                    const double pc = g.p[idx];
                    double       lap = 0.0;
                    auto         add = [&](float a, std::size_t nb) {
                        if (a > 0.0f) lap += static_cast<double>(a) * (static_cast<double>(g.p[nb]) - pc);
                        };
                    add(g.au[g.idxU(i, j, k)], idx - 1);
                    add(g.au[g.idxU(i + 1, j, k)], idx + 1);
                    add(g.av[g.idxV(i, j, k)], idx - n);
                    add(g.av[g.idxV(i, j + 1, k)], idx + n);
                    add(g.aw[g.idxW(i, j, k)], idx - static_cast<std::size_t>(n) * n);
                    add(g.aw[g.idxW(i, j, k + 1)], idx + static_cast<std::size_t>(n) * n);
                    const double r = rhsScale * static_cast<double>(div_[idx]) - lap / (h * h);
                    acc += r * r;
                }
        return std::sqrt(acc);
    }
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t idx = g.idxC(i, j, k);
                if (g.solid[idx]) continue;
                double sum = 0.0;
                int    cnt = 0;
                if (g.isFluid(i - 1, j, k)) { sum += g.p[g.idxC(i - 1, j, k)]; ++cnt; }
                if (g.isFluid(i + 1, j, k)) { sum += g.p[g.idxC(i + 1, j, k)]; ++cnt; }
                if (g.isFluid(i, j - 1, k)) { sum += g.p[g.idxC(i, j - 1, k)]; ++cnt; }
                if (g.isFluid(i, j + 1, k)) { sum += g.p[g.idxC(i, j + 1, k)]; ++cnt; }
                if (g.isFluid(i, j, k - 1)) { sum += g.p[g.idxC(i, j, k - 1)]; ++cnt; }
                if (g.isFluid(i, j, k + 1)) { sum += g.p[g.idxC(i, j, k + 1)]; ++cnt; }
                const double lap = (sum - cnt * static_cast<double>(g.p[idx])) / (h * h);
                const double r = rhsScale * static_cast<double>(div_[idx]) - lap;
                acc += r * r;
            }
    return std::sqrt(acc);
}

// Formula (5): u -= (dt/rho) (p_i - p_{i-1}) / h. Stranica u(i) lezi izmedju celija i-1 i i,
// pa koristi samo njihovu razliku pritiska. Stranice uz cvrste celije se preskacu i ostaju 0.
void FluidSolver::projectVelocity() {
    Grid3D& g = grid_;
    const int   n = g.n();
    const float s = cfg_.dt / (cfg_.rho * g.h());

    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 1; i < n; ++i)
                if (!g.blockedU(i, j, k))
                    g.u[g.idxU(i, j, k)] -= s * (g.p[g.idxC(i, j, k)] - g.p[g.idxC(i - 1, j, k)]);

    for (int k = 0; k < n; ++k)
        for (int j = 1; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (!g.blockedV(i, j, k))
                    g.v[g.idxV(i, j, k)] -= s * (g.p[g.idxC(i, j, k)] - g.p[g.idxC(i, j - 1, k)]);

    for (int k = 1; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (!g.blockedW(i, j, k))
                    g.w[g.idxW(i, j, k)] -= s * (g.p[g.idxC(i, j, k)] - g.p[g.idxC(i, j, k - 1)]);

    applyBoundaries();
}

namespace {
    // Stagger je parametar sablona: dimenzije i ofseti postaju konstante pri prevodjenju, a osam
    // uzoraka se cita iz jedne bazne adrese (i1 = i0 + 1 uvijek, jer je i0 <= dim - 2).
    // Redoslijed i oblik racuna je isti kao ranije, pa su rezultati bit-po-bit isti.
    template <Stagger Where>
    inline float sampleT(const std::vector<float>& f, int n, float h, Vec3 x, float* lo = nullptr,
        float* hi = nullptr) {
        // Ofset prvog uzorka u jedinicama h: centri celija su na (i + 0.5) h, a stranice
        // na i h duz svoje ose (isto kao uPos/vPos/wPos u Grid3D).
        constexpr bool ex = Where == Stagger::U, ey = Where == Stagger::V, ez = Where == Stagger::W;
        const int   nx = n + (ex ? 1 : 0), ny = n + (ey ? 1 : 0), nz = n + (ez ? 1 : 0);
        constexpr float ox = ex ? 0.0f : 0.5f, oy = ey ? 0.0f : 0.5f, oz = ez ? 0.0f : 0.5f;

        // Zid ne propusta dim ni temperaturu, pa tacka unazad ostaje u kutiji (spec. 2.9).
        x.x = std::min(std::max(x.x, 0.0f), 1.0f);
        x.y = std::min(std::max(x.y, 0.0f), 1.0f);
        x.z = std::min(std::max(x.z, 0.0f), 1.0f);

        // Ogranicenje na [0, dim-1] i i0 <= dim-2, da svih 8 susjeda postoji.
        const float gx = std::min(std::max(x.x / h - ox, 0.0f), static_cast<float>(nx - 1));
        const float gy = std::min(std::max(x.y / h - oy, 0.0f), static_cast<float>(ny - 1));
        const float gz = std::min(std::max(x.z / h - oz, 0.0f), static_cast<float>(nz - 1));

        const int i0 = std::min(static_cast<int>(gx), nx - 2);
        const int j0 = std::min(static_cast<int>(gy), ny - 2);
        const int k0 = std::min(static_cast<int>(gz), nz - 2);
        const float tx = gx - static_cast<float>(i0);
        const float ty = gy - static_cast<float>(j0);
        const float tz = gz - static_cast<float>(k0);

        const std::size_t sy = static_cast<std::size_t>(nx);
        const std::size_t sz = sy * static_cast<std::size_t>(ny);
        const float* p = f.data() + static_cast<std::size_t>(i0) + sy * static_cast<std::size_t>(j0) + sz * static_cast<std::size_t>(k0);

        // Oblik a + t (b - a) za a == b daje tacno a, pa konstantno polje ostaje tacno
        // konstantno (test T2).
        auto lerp = [](float a, float b, float t) { return a + t * (b - a); };

        const float a000 = p[0], a100 = p[1];
        const float a010 = p[sy], a110 = p[sy + 1];
        const float a001 = p[sz], a101 = p[sz + 1];
        const float a011 = p[sz + sy], a111 = p[sz + sy + 1];

        if (lo && hi) {
            *lo = std::min(std::min(std::min(a000, a100), std::min(a010, a110)),
                std::min(std::min(a001, a101), std::min(a011, a111)));
            *hi = std::max(std::max(std::max(a000, a100), std::max(a010, a110)),
                std::max(std::max(a001, a101), std::max(a011, a111)));
        }

        const float c00 = lerp(a000, a100, tx);
        const float c10 = lerp(a010, a110, tx);
        const float c01 = lerp(a001, a101, tx);
        const float c11 = lerp(a011, a111, tx);
        return lerp(lerp(c00, c10, ty), lerp(c01, c11, ty), tz);
    }

    // Ako su lo/hi zadani, vraca i min/max 8 uzoraka oko tacke (limiter za MacCormack/BFECC,
    // Selle i dr. 2008).
    float sampleField(const std::vector<float>& f, int n, float h, Stagger where, Vec3 x,
        float* lo = nullptr, float* hi = nullptr) {
        switch (where) {
        case Stagger::U: return sampleT<Stagger::U>(f, n, h, x, lo, hi);
        case Stagger::V: return sampleT<Stagger::V>(f, n, h, x, lo, hi);
        case Stagger::W: return sampleT<Stagger::W>(f, n, h, x, lo, hi);
        default:         return sampleT<Stagger::Cell>(f, n, h, x, lo, hi);
        }
    }
}  // namespace

float FluidSolver::interpolate(const std::vector<float>& f, Stagger where, Vec3 x) const {
    return sampleField(f, grid_.n(), grid_.h(), where, x);
}

Vec3 FluidSolver::velocityAt(Vec3 x) const {
    const int   n = grid_.n();
    const float h = grid_.h();
    return { sampleT<Stagger::U>(grid_.u, n, h, x), sampleT<Stagger::V>(grid_.v, n, h, x),
            sampleT<Stagger::W>(grid_.w, n, h, x) };
}

// RK2 (midpoint): xm = x - 0.5 signedDt u(x), rezultat x - signedDt u(xm).
// Brzina se cita iz grid_, koji advekcija mijenja tek pri zamjeni bafera na kraju faze,
// pa je to uvijek polje s pocetka koraka (spec. 2.4).
Vec3 FluidSolver::trace(Vec3 x, float signedDt) const {
    const Vec3 v1 = velocityAt(x);
    if (!cfg_.rk2Backtrace)
        return Vec3{ x.x - signedDt * v1.x, x.y - signedDt * v1.y, x.z - signedDt * v1.z };

    const Vec3 xm{ x.x - 0.5f * signedDt * v1.x, x.y - 0.5f * signedDt * v1.y, x.z - 0.5f * signedDt * v1.z };
    const Vec3 v2 = velocityAt(xm);
    return Vec3{ x.x - signedDt * v2.x, x.y - signedDt * v2.y, x.z - signedDt * v2.z };
}

// xb = trace(x, +dt), xf = trace(x, -dt).
//  SemiLagrange (formula (3)): dst(x) = src(xb)
//  MacCormack:  hat(x) = src(xb);  dst(x) = hat(x) + 0.5 (src(x) - hat(xf))
//  BFECC:       hat(x) = src(xb);  err(x) = src(x) + 0.5 (src(x) - hat(xf));  dst(x) = err(xb)
// Kod MacCormack i BFECC rezultat se ogranicava na [min, max] 8 uzoraka src oko xb, jer
// korekcija greske inace pravi nove ekstreme i nestabilnost (Selle i dr. 2008).
// Uzorci na cvrstim celijama i stranicama uz njih su 0.
// Skalar (dim, temperatura) je na pocetku nula u vecem dijelu kutije. Ako je src jednak nuli u svih
// (R = ceil(pomak) + 2) celija oko x, svih osam uzoraka u xb (i u hat(xf)) je nula, pa je rezultat
// advekcije u x tacno nula i trasiranje se moze preskociti; rezultat je isti bit-po-bit.
// pomak = max|u| dt / h (u celijama) s gornje granice brzine iz polja na pocetku koraka.
// Vraca false ako preskakanje ne bi uspjelo (skoro sve je aktivno) pa se obicna petlja koristi bez provjera.
bool FluidSolver::buildActiveMask(const std::vector<float>& src) {
    const Grid3D& g = grid_;
    const int     n = g.n();
    float vmax = 0.0f;
    for (const std::vector<float>* f : { &g.u, &g.v, &g.w })
        for (float x : *f) {
            const float a = std::fabs(x);
            if (!(a <= vmax)) vmax = a;   // NaN postaje vmax, pa se tada ne preskace nista (dolje)
        }
    if (!std::isfinite(vmax)) return false;
    const int R = static_cast<int>(std::ceil(vmax * cfg_.dt / g.h())) + 2;
    if (R > n) return false;

    const std::size_t cells = g.cellCount();
    active_.assign(cells, 0);
    std::size_t nonzero = 0;
    for (std::size_t i = 0; i < cells; ++i)
        if (src[i] != 0.0f) { active_[i] = 1; ++nonzero; }
    if (nonzero == 0) return true;                       // sve je nula
    if (nonzero * 3 > cells) return false;               // vec je zauzeto >1/3 kutije: preskakanje ne isplati

    // Dilatacija po svakoj osi posebno (kocka radijusa R): klizni zbir
    std::vector<int> run(static_cast<std::size_t>(n));
    auto pass = [&](std::size_t base, std::size_t stride) {
        // linija od n celija: base + t * stride
        int sum = 0;
        for (int t = 0; t < std::min(R, n - 1) + 1 && t < n; ++t) sum += active_[base + static_cast<std::size_t>(t) * stride];
        for (int t = 0; t < n; ++t) {
            run[t] = sum > 0;
            const int add = t + R + 1, sub = t - R;
            if (add < n) sum += active_[base + static_cast<std::size_t>(add) * stride];
            if (sub >= 0) sum -= active_[base + static_cast<std::size_t>(sub) * stride];
        }
        for (int t = 0; t < n; ++t) active_[base + static_cast<std::size_t>(t) * stride] = static_cast<std::uint8_t>(run[t]);
        };
    const std::size_t sn = static_cast<std::size_t>(n);
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j) pass(sn * (static_cast<std::size_t>(j) + sn * k), 1);
    for (int k = 0; k < n; ++k)
        for (int i = 0; i < n; ++i) pass(static_cast<std::size_t>(i) + sn * sn * k, sn);
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) pass(static_cast<std::size_t>(i) + sn * j, sn * sn);
    return true;
}

template <Stagger Where>
void FluidSolver::advectFieldT(const std::vector<float>& src, std::vector<float>& dst, AdvectionScheme scheme) {
    constexpr Stagger where = Where;   // konstanta pri prevodjenju: switch-evi ispod se svode na jednu granu
    const Grid3D& g = grid_;
    const int     n = g.n();
    const float   h = g.h();
    const float   dt = cfg_.dt;

    int nx = n, ny = n, nz = n;
    switch (where) {
    case Stagger::U: nx = n + 1; break;
    case Stagger::V: ny = n + 1; break;
    case Stagger::W: nz = n + 1; break;
    case Stagger::Cell: break;
    }

    auto pos = [&](int i, int j, int k) -> Vec3 {
        switch (where) {
        case Stagger::U: return g.uPos(i, j, k);
        case Stagger::V: return g.vPos(i, j, k);
        case Stagger::W: return g.wPos(i, j, k);
        default:         return g.cellCenter(i, j, k);
        }
        };
    auto masked = [&](int i, int j, int k) -> bool {
        switch (where) {
        case Stagger::U: return g.blockedU(i, j, k);
        case Stagger::V: return g.blockedV(i, j, k);
        case Stagger::W: return g.blockedW(i, j, k);
        default:         return g.isSolid(i, j, k);
        }
        };
    auto index = [&](int i, int j, int k) {
        return static_cast<std::size_t>(i) + static_cast<std::size_t>(nx) *
            (static_cast<std::size_t>(j) + static_cast<std::size_t>(ny) * k);
        };
    auto sample = [&](const std::vector<float>& f, Vec3 x, float* lo = nullptr, float* hi = nullptr) {
        return sampleT<Where>(f, n, h, x, lo, hi);
        };

    // Preskakanje praznih dijelova polja (samo dim/temperatura; vidi buildActiveMask). BFECC ostaje
    // bez toga jer njegova korekcija greske cita siri okoliš.
    bool useSkip = false;
    if constexpr (Where == Stagger::Cell) {
        if (scheme != AdvectionScheme::BFECC) useSkip = buildActiveMask(src);
    }

    std::vector<float>& semiLagrangeOut = (scheme == AdvectionScheme::SemiLagrange) ? dst : hat_;
    for (int k = 0; k < nz; ++k)
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                const std::size_t idx = index(i, j, k);
                if (useSkip && !active_[idx]) { semiLagrangeOut[idx] = 0.0f; continue; }
                semiLagrangeOut[idx] = masked(i, j, k) ? 0.0f : sample(src, trace(pos(i, j, k), dt));
            }
    if (scheme == AdvectionScheme::SemiLagrange) return;

    if (scheme == AdvectionScheme::MacCormack) {
        for (int k = 0; k < nz; ++k)
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i) {
                    const std::size_t idx = index(i, j, k);
                    if ((useSkip && !active_[idx]) || masked(i, j, k)) { dst[idx] = 0.0f; continue; }
                    const Vec3 p = pos(i, j, k);
                    float lo, hi;
                    (void)sample(src, trace(p, dt), &lo, &hi);
                    const float back = sample(hat_, trace(p, -dt));
                    const float val = hat_[idx] + 0.5f * (src[idx] - back);
                    dst[idx] = std::min(std::max(val, lo), hi);
                }
        return;
    }

    for (int k = 0; k < nz; ++k)
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                const std::size_t idx = index(i, j, k);
                if (masked(i, j, k)) { err_[idx] = 0.0f; continue; }
                const float back = sample(hat_, trace(pos(i, j, k), -dt));
                err_[idx] = src[idx] + 0.5f * (src[idx] - back);
            }
    for (int k = 0; k < nz; ++k)
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                const std::size_t idx = index(i, j, k);
                if (masked(i, j, k)) { dst[idx] = 0.0f; continue; }
                const Vec3 xb = trace(pos(i, j, k), dt);
                float lo, hi;
                (void)sample(src, xb, &lo, &hi);
                const float val = sample(err_, xb);
                dst[idx] = std::min(std::max(val, lo), hi);
            }
}

void FluidSolver::advectField(const std::vector<float>& src, std::vector<float>& dst, Stagger where,
    AdvectionScheme scheme) {
    switch (where) {
    case Stagger::U: advectFieldT<Stagger::U>(src, dst, scheme); break;
    case Stagger::V: advectFieldT<Stagger::V>(src, dst, scheme); break;
    case Stagger::W: advectFieldT<Stagger::W>(src, dst, scheme); break;
    case Stagger::Cell: advectFieldT<Stagger::Cell>(src, dst, scheme); break;
    }
}

// Suma u double (spec. 5.2), da redoslijed sabiranja u paralelnim verzijama ne mijenja faktor.
void FluidSolver::restoreTotal(const std::vector<float>& before, std::vector<float>& after) {
    double sumBefore = 0.0, sumAfter = 0.0;
    for (float x : before) sumBefore += x;
    for (float x : after) sumAfter += x;
    if (sumAfter <= 0.0) return;
    const float scale = static_cast<float>(sumBefore / sumAfter);
    for (float& x : after) x = std::min(1.0f, x * scale);
}

void FluidSolver::advect() {
    const Grid3D& g = grid_;

    const AdvectionScheme vel = cfg_.velocityAdvection, scal = cfg_.scalarAdvection;
    if (vel != AdvectionScheme::SemiLagrange || scal != AdvectionScheme::SemiLagrange) {
        const std::size_t need = std::max(std::max(g.uCount(), g.vCount()), std::max(g.wCount(), g.cellCount()));
        if (hat_.size() < need) hat_.assign(need, 0.0f);
        if ((vel == AdvectionScheme::BFECC || scal == AdvectionScheme::BFECC) && err_.size() < need)
            err_.assign(need, 0.0f);
    }

    advectField(g.u, u2_, Stagger::U, vel);
    advectField(g.v, v2_, Stagger::V, vel);
    advectField(g.w, w2_, Stagger::W, vel);
    advectField(g.c, c2_, Stagger::Cell, scal);
    if (cfg_.useTemperature) advectField(g.theta, theta2_, Stagger::Cell, scal);
    if (cfg_.conserveScalarMass) {
        restoreTotal(g.c, c2_);
        if (cfg_.useTemperature) restoreTotal(g.theta, theta2_);
    }

    grid_.u.swap(u2_);
    grid_.v.swap(v2_);
    grid_.w.swap(w2_);
    grid_.c.swap(c2_);
    if (cfg_.useTemperature) grid_.theta.swap(theta2_);
}

// Uzgon, formula (4), na vertikalnu brzinu w (osa z prema gore):
//   S1, S2, S4: fz = b c;   S3: fz = -alpha c + beta theta, zatim hladjenje theta *= (1 - k dt).
// w-stranica lezi izmedju dvije celije i nema svoje c ni theta, pa se uzima njihova srednja
// vrijednost. Uzgon koristi theta prije hladjenja (redoslijed iz tabele 5).
void FluidSolver::applyForces() {
    Grid3D& g = grid_;
    const int   n = g.n();
    const float dt = cfg_.dt;

    for (int k = 1; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                if (g.blockedW(i, j, k)) continue;
                const std::size_t below = g.idxC(i, j, k - 1);
                const std::size_t above = g.idxC(i, j, k);
                const float       smokeOnFace = 0.5f * (g.c[below] + g.c[above]);
                float             fz;
                if (cfg_.useTemperature) {
                    const float thetaOnFace = 0.5f * (g.theta[below] + g.theta[above]);
                    fz = -cfg_.alpha * smokeOnFace + cfg_.beta * thetaOnFace;
                }
                else {
                    fz = cfg_.buoyancyB * smokeOnFace;
                }
                g.w[g.idxW(i, j, k)] += dt * fz;
            }

    if (cfg_.useTemperature) {
        const float keep = 1.0f - cfg_.coolingK * dt;
        for (float& t : g.theta) t *= keep;
    }
    // Blijedjenje dima (S10, S11): para isparava, pa oblak postepeno nestaje umjesto da se gomila pod plafonom.
    if (cfg_.smokeDecay > 0.0f) {
        const float keep = 1.0f - cfg_.smokeDecay * dt;
        for (float& c : g.c) c *= keep;
    }

    if (cfg_.vorticityEps > 0.0f) applyVorticityConfinement();
}

// Vorticity confinement (Fedkiw, Stam, Jensen 2001, pogl. 3):
//   omega = rot u,  N = grad|omega| / |grad|omega||,  f = eps h (N x omega)
// vraca energiju malih vrtloga koju semi-Lagrangeova advekcija numericki prigusi.
// Sve se racuna u centrima celija (brzina = prosjek dvije stranice); na stranicu izmedju
// dvije fluidne celije dodaje se dt * prosjek f te dvije celije. Derivacije su centralne,
// a uz zid ili prepreku jednostrane.
void FluidSolver::applyVorticityConfinement() {
    Grid3D& g = grid_;
    const int   n = g.n();
    const float h = g.h();
    const float dt = cfg_.dt;
    const float eps = cfg_.vorticityEps;
    const std::size_t cells = g.cellCount();

    for (std::vector<float>* b : { &cu_, &cv_, &cw_, &ox_, &oy_, &oz_, &om_ })
        if (b->size() != cells) b->assign(cells, 0.0f);

    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t c = g.idxC(i, j, k);
                cu_[c] = 0.5f * (g.u[g.idxU(i, j, k)] + g.u[g.idxU(i + 1, j, k)]);
                cv_[c] = 0.5f * (g.v[g.idxV(i, j, k)] + g.v[g.idxV(i, j + 1, k)]);
                cw_[c] = 0.5f * (g.w[g.idxW(i, j, k)] + g.w[g.idxW(i, j, k + 1)]);
            }

    auto diff = [&](const std::vector<float>& f, int i, int j, int k, int axis) -> float {
        int ip = i, jp = j, kp = k, im = i, jm = j, km = k;
        if (axis == 0) { ++ip; --im; }
        else if (axis == 1) { ++jp; --jm; }
        else { ++kp; --km; }
        const bool plusIsFluid = g.isFluid(ip, jp, kp);
        const bool minusIsFluid = g.isFluid(im, jm, km);
        const std::size_t c = g.idxC(i, j, k);
        const float fp = plusIsFluid ? f[g.idxC(ip, jp, kp)] : f[c];
        const float fm = minusIsFluid ? f[g.idxC(im, jm, km)] : f[c];
        const int spanCells = (plusIsFluid ? 1 : 0) + (minusIsFluid ? 1 : 0);
        return spanCells > 0 ? (fp - fm) / (static_cast<float>(spanCells) * h) : 0.0f;
        };

    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t c = g.idxC(i, j, k);
                if (g.solid[c]) { ox_[c] = oy_[c] = oz_[c] = om_[c] = 0.0f; continue; }
                const float wx = diff(cw_, i, j, k, 1) - diff(cv_, i, j, k, 2);
                const float wy = diff(cu_, i, j, k, 2) - diff(cw_, i, j, k, 0);
                const float wz = diff(cv_, i, j, k, 0) - diff(cu_, i, j, k, 1);
                ox_[c] = wx; oy_[c] = wy; oz_[c] = wz;
                om_[c] = std::sqrt(wx * wx + wy * wy + wz * wz);
            }

    // Brzine u centrima vise ne trebaju, pa se cu_, cv_, cw_ ponovo koriste za silu.
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t c = g.idxC(i, j, k);
                if (g.solid[c]) { cu_[c] = cv_[c] = cw_[c] = 0.0f; continue; }
                const float gx = diff(om_, i, j, k, 0);
                const float gy = diff(om_, i, j, k, 1);
                const float gz = diff(om_, i, j, k, 2);
                // Gdje je grad|omega| = 0, N nije definisan; mali dodatak daje N = 0 umjesto dijeljenja nulom.
                const float len = std::sqrt(gx * gx + gy * gy + gz * gz) + 1e-20f;
                const float Nx = gx / len, Ny = gy / len, Nz = gz / len;
                cu_[c] = eps * h * (Ny * oz_[c] - Nz * oy_[c]);
                cv_[c] = eps * h * (Nz * ox_[c] - Nx * oz_[c]);
                cw_[c] = eps * h * (Nx * oy_[c] - Ny * ox_[c]);
            }

    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 1; i < n; ++i)
                if (!g.blockedU(i, j, k))
                    g.u[g.idxU(i, j, k)] += dt * 0.5f * (cu_[g.idxC(i - 1, j, k)] + cu_[g.idxC(i, j, k)]);
    for (int k = 0; k < n; ++k)
        for (int j = 1; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (!g.blockedV(i, j, k))
                    g.v[g.idxV(i, j, k)] += dt * 0.5f * (cv_[g.idxC(i, j - 1, k)] + cv_[g.idxC(i, j, k)]);
    for (int k = 1; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (!g.blockedW(i, j, k))
                    g.w[g.idxW(i, j, k)] += dt * 0.5f * (cw_[g.idxC(i, j, k - 1)] + cw_[g.idxC(i, j, k)]);
}

const char* phaseName(Phase p) {
    switch (p) {
    case Phase::Source:      return "Izvor";
    case Phase::Advection:   return "Advekcija";
    case Phase::Forces:      return "Sile";
    case Phase::Boundaries:  return "Granice";
    case Phase::Divergence:  return "Divergencija";
    case Phase::Pressure:    return "Pritisak";
    case Phase::Projection:  return "Projekcija";
    case Phase::Diagnostics: return "Dijagnostika";
    case Phase::Count:       break;
    }
    return "?";
}

Diagnostics FluidSolver::computeDiagnostics() {
    const Grid3D& g = grid_;
    Diagnostics   d;
    d.step = steps_;

    std::size_t invalid = 0;

    double maxSpeed = 0.0;
    auto scanVelocity = [&](const std::vector<float>& f) {
        for (float x : f) {
            if (!std::isfinite(x)) { ++invalid; continue; }
            const double a = std::fabs(static_cast<double>(x));
            if (a > maxSpeed) maxSpeed = a;
        }
        };
    scanVelocity(g.u);
    scanVelocity(g.v);
    scanVelocity(g.w);

    auto countInvalid = [&](const std::vector<float>& f) {
        for (float x : f)
            if (!std::isfinite(x)) ++invalid;
        };
    countInvalid(g.p);
    countInvalid(g.theta);

    double sum = 0.0, cMin = 0.0, cMax = 0.0;
    bool   first = true;
    for (float x : g.c) {
        if (!std::isfinite(x)) { ++invalid; continue; }
        const double c = static_cast<double>(x);
        sum += c;
        if (first) { cMin = cMax = c; first = false; }
        else { cMin = std::min(cMin, c); cMax = std::max(cMax, c); }
    }

    const double h = static_cast<double>(g.h());
    d.maxSpeed = maxSpeed;
    d.cfl = maxSpeed * static_cast<double>(cfg_.dt) / h;
    d.cflAboveLimit = d.cfl > Diagnostics::kMaxCfl;
    d.smokeTotal = sum * h * h * h;
    d.smokeMin = cMin;
    d.smokeMax = cMax;
    d.smokeInRange = cMin >= -Diagnostics::kRangeTol && cMax <= 1.0 + Diagnostics::kRangeTol;
    d.invalidCount = invalid;

    computeDivergence();
    d.maxDivergence = maxAbsDivergence();
    return d;
}
