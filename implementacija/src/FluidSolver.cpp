// Jezgro solvera: konstrukcija, korak (redoslijed faza iz tabele 5), maska prepreke, dijagnostika.
// Faze su u Source.cpp, Advection.cpp, Forces.cpp i Pressure.cpp.
#include "FluidSolver.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "MeshVoxelizer.h"
#include "Parallel.h"

FluidSolver::FluidSolver(const SimConfig& cfg) : cfg_(cfg), grid_(cfg.n) {
    // Dodatne prepreke (S16 svijece, S17 dvorac, ...): postave se jednom i dodaju glavnoj mrezi (i svakom uzorku
    // animiranog modela).
    TriMesh extras;
    if (cfg_.hasMesh)
        for (const MeshObstacle& em : cfg_.extraMeshes) {
            extraMeshes_.push_back(buildPlacedMesh(em));
            extras.append(extraMeshes_.back());
        }
    if (cfg_.hasMesh && cfg_.animation.enabled) {
        // Svi uzorci se ucitaju odmah (~80 x 4000 trouglova), pa korak ne ceka na disk.
        anim_ = loadModelAnimation(cfg_.mesh.path);
        MeshObstacle mc = cfg_.mesh;
        mc.placed = true;
        animMeshes_.reserve(anim_.meshPaths.size());
        for (const std::string& path : anim_.meshPaths) {
            mc.path = path;
            animMeshes_.push_back(buildPlacedMesh(mc));
            animMeshes_.back().append(extras);
        }
        mesh_ = animMeshes_.front();
        mc.path = anim_.meshPaths.front();
        baseMesh_ = buildPlacedMesh(mc);
        // Pocetak naleta vatre: prvi uzorak u kojem otvorenost predje sredinu izmedju openStart i openFull.
        const double half = 0.5 * (cfg_.animation.openStart + cfg_.animation.openFull);
        for (int s = 0; s < anim_.sampleCount(); ++s)
            if (anim_.mouth[static_cast<std::size_t>(s)].open >= half) { burstStart_ = s * anim_.sampleDt; break; }
    } else if (cfg_.hasMesh) {
        baseMesh_ = buildPlacedMesh(cfg_.mesh);   // baca izuzetak ako mreza nije valjana
        mesh_ = baseMesh_;
        mesh_.append(extras);
    } else if (cfg_.hasObstacle) {
        // Kugla (S2): maska celija se i dalje racuna iz kugle (spec. 2.9, buildObstacleMask); mreza sluzi samo za
        // prikaz (fluid_app) i za obstacle.stl uz izvoz, da se prepreka vidi i u skriptama i u --play.
        MeshObstacle sphere;
        sphere.path = "builtin:sphere";
        sphere.cx = cfg_.obstacle.cx;
        sphere.cy = cfg_.obstacle.cy;
        sphere.cz = cfg_.obstacle.cz;
        sphere.size = 2.0 * cfg_.obstacle.r;
        mesh_ = buildPlacedMesh(sphere);
    }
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
    steps_ = 0;
    if (cfg_.animation.enabled && cfg_.hasMesh) {
        animSample_ = -1;          // updateAnimation() postavlja uzorak 0 i izvor
        updateAnimation();
    } else {
        buildObstacleMask();
        buildSourceCells();
        buildExtraSourceCells();
    }
    lastDiag_ = Diagnostics{};
    diagCount_ = 0;
    peakCfl_ = 0.0;
    times_ = PhaseTimes{};
    lastPressureIters_ = 0;
    lastRelResidual_ = 0.0;
}

void FluidSolver::step() {
    timed(Phase::Source, [&] {
        if (cfg_.animation.enabled && cfg_.hasMesh) updateAnimation();
        applySource();
        applyUserSource();
        });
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
    // Udjeli stranica postoje uvijek (jedna putanja za pritisak): mreza u nacinu Fraction ih racuna sama,
    // a za kuglu i mrezu u nacinu Voxel izvode se iz maske celija (0 ili 1).
    if (cfg_.hasMesh) {
        if (!maskBuilt_) {
            meshStats_ = voxelizeMesh(mesh_, grid_, cfg_.mesh);
            if (!grid_.hasFractions()) grid_.fractionsFromMask();
            maskBuilt_ = true;
            buildInvDiag();
        }
        return;
    }
    std::fill(grid_.solid.begin(), grid_.solid.end(), std::uint8_t{ 0 });
    if (cfg_.hasObstacle) {
        const int    n = grid_.n();
        const double h = 1.0 / n;
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i)
                    if (cfg_.obstacle.contains((i + 0.5) * h, (j + 0.5) * h, (k + 0.5) * h))
                        grid_.setSolid(i, j, k, true);
    }
    if (cfg_.waterLevel > 0.0) {
        // Posuda do waterLevel (S4 uz --viz, S5): celije iznad povrsine vode su zrak, za rjesavac cvrste (poklopac).
        const int    n = grid_.n();
        const double h = 1.0 / n;
        for (int k = 0; k < n; ++k)
            if ((k + 0.5) * h > cfg_.waterLevel)
                for (int j = 0; j < n; ++j)
                    for (int i = 0; i < n; ++i) grid_.setSolid(i, j, k, true);
    }
    grid_.fractionsFromMask();
    buildInvDiag();
}

// Animirani model (S12). Prepreka se mijenja samo kad vrijeme predje u novi uzorak (pri dt = 5 ms i 12 uzoraka/s
// svakih ~17 koraka); brzina zida se ne zadaje (pokret je usporen, pa je zid skoro miran). Izvor prati usta
// u svakom koraku (linearna interpolacija izmedju uzoraka).
void FluidSolver::updateAnimation() {
    const double t = static_cast<double>(steps_) * cfg_.dt;
    const int    s = anim_.sampleAt(t);
    if (s != animSample_) setObstacleSample(s);

    const MouthState m = anim_.mouthAt(t);
    auto&            gs = cfg_.gaussian;
    gs.cx = m.x;
    gs.cy = m.y;
    gs.cz = m.z;
    const float sp = cfg_.animation.mouthSpeed;
    gs.inflowU = static_cast<float>(sp * m.dx);
    gs.inflowV = static_cast<float>(sp * m.dy);
    gs.inflowSpeed = static_cast<float>(sp * m.dz);
    const double a = cfg_.animation.openStart, b = cfg_.animation.openFull;
    const double x = b > a ? std::clamp((m.open - a) / (b - a), 0.0, 1.0) : (m.open >= a ? 1.0 : 0.0);
    animScale_ = static_cast<float>(x * x * (3.0 - 2.0 * x));
    double burst = 0.0;
    if (burstStart_ >= 0.0 && t >= burstStart_ && cfg_.animation.burstTime > 0.0f)
        burst = std::exp(-(t - burstStart_) / cfg_.animation.burstTime);
    animSmokeMul_ = static_cast<float>(animScale_ * (1.0 + cfg_.animation.burstSmoke * burst));
    animThetaMul_ = static_cast<float>(animScale_ * (1.0 + cfg_.animation.burstGain * burst));
    animSpeedMul_ = static_cast<float>(animScale_ * (1.0 + cfg_.animation.burstSpeed * burst));
    buildSourceCells();
}

void FluidSolver::setObstacleSample(int sample) {
    mesh_ = animMeshes_[static_cast<std::size_t>(sample)];
    meshStats_ = voxelizeMesh(mesh_, grid_, cfg_.mesh);
    if (!grid_.hasFractions()) grid_.fractionsFromMask();
    buildInvDiag();
    maskBuilt_ = true;
    animSample_ = sample;
    // Celija koju je tijelo upravo zauzelo gubi dim, toplotu i pritisak (dim se ne "nosi" sa tijelom); celija koju
    // je tijelo napustilo vec ima nule (ocistena je kad je postala cvrsta), pa krece kao mirni cisti zrak.
    Grid3D& g = grid_;
    const bool hasTheta = g.theta.size() == g.cellCount();
    for (std::size_t idx = 0; idx < g.cellCount(); ++idx) {
        if (!g.solid[idx]) continue;
        g.c[idx] = 0.0f;
        g.p[idx] = 0.0f;
        if (hasTheta) g.theta[idx] = 0.0f;
    }
    applyBoundaries();   // brzina na stranicama koje su sada zatvorene = 0
    buildExtraSourceCells();   // dodatni izvori samo u fluidnim celijama nove maske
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

    // OpenMP: maksimum, minimum i broj NaN/Inf ne zavise od redoslijeda obrade, pa su reduction(max/min/+)
    // deterministicki (isti rezultat za bilo koji broj niti). Sabiranje dima nije, pa ono ide preko sumSlices.
    long long invalid = 0;
    double    maxSpeed = 0.0;
    for (const std::vector<float>* f : { &g.u, &g.v, &g.w }) {
        const float*         x = f->data();
        const std::ptrdiff_t cnt = static_cast<std::ptrdiff_t>(f->size());
#pragma omp parallel for schedule(static) reduction(max : maxSpeed) reduction(+ : invalid) if(omp_)
        for (std::ptrdiff_t i = 0; i < cnt; ++i) {
            if (!std::isfinite(x[i])) { ++invalid; continue; }
            const double a = std::fabs(static_cast<double>(x[i]));
            if (a > maxSpeed) maxSpeed = a;
        }
    }
    for (const std::vector<float>* f : { &g.p, &g.theta }) {
        const float*         x = f->data();
        const std::ptrdiff_t cnt = static_cast<std::ptrdiff_t>(f->size());
#pragma omp parallel for schedule(static) reduction(+ : invalid) if(omp_)
        for (std::ptrdiff_t i = 0; i < cnt; ++i)
            if (!std::isfinite(x[i])) ++invalid;
    }

    // Min i max dima samo po konacnim vrijednostima; ako ih nema, ostaju 0 (kao ranije).
    double    cMin = std::numeric_limits<double>::infinity(), cMax = -std::numeric_limits<double>::infinity();
    long long finite = 0;
    {
        const float*         x = g.c.data();
        const std::ptrdiff_t cnt = static_cast<std::ptrdiff_t>(g.c.size());
#pragma omp parallel for schedule(static) reduction(min : cMin) reduction(max : cMax) reduction(+ : invalid, finite) if(omp_)
        for (std::ptrdiff_t i = 0; i < cnt; ++i) {
            if (!std::isfinite(x[i])) { ++invalid; continue; }
            const double c = static_cast<double>(x[i]);
            ++finite;
            cMin = std::min(cMin, c);
            cMax = std::max(cMax, c);
        }
    }
    if (finite == 0) cMin = cMax = 0.0;
    // Suma po k-slojevima (sumSlices), da ne zavisi od broja niti.
    const std::size_t slice = static_cast<std::size_t>(g.n()) * g.n();
    const double sum = sumSlices(g.n(), omp_, [&](int k) {
        double s = 0.0;
        for (std::size_t idx = slice * k; idx < slice * (k + 1); ++idx)
            if (std::isfinite(g.c[idx])) s += g.c[idx];
        return s;
    });

    const double h = static_cast<double>(g.h());
    d.maxSpeed = maxSpeed;
    d.cfl = maxSpeed * static_cast<double>(cfg_.dt) / h;
    d.cflAboveLimit = d.cfl > Diagnostics::kMaxCfl;
    d.smokeTotal = sum * h * h * h;
    d.smokeMin = cMin;
    d.smokeMax = cMax;
    d.smokeInRange = cMin >= -Diagnostics::kRangeTol && cMax <= 1.0 + Diagnostics::kRangeTol;
    d.invalidCount = static_cast<std::size_t>(invalid);

    computeDivergence();
    d.maxDivergence = maxAbsDivergence();
    return d;
}
