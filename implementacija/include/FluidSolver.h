#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <vector>

#include "Grid3D.h"
#include "Mesh.h"
#include "MeshVoxelizer.h"
#include "ModelAnimation.h"
#include "SimConfig.h"

// Izvor koji korisnik crta misem u fluid_app (izvan specifikacije). Dok je active, u svakom koraku se oko pos
// (Gaussov oblak poluprecnika radius) dodaje dim i toplota, a brzina se privlaci ka vel (pokret misa):
//   c += g smokeRate dt (najvise 1), theta += g thetaRate dt (najvise 1), u += g push (vel - u),  g = exp(-(r/radius)^2).
struct UserSource {
    bool  active = false;
    Vec3  pos{ 0.5f, 0.5f, 0.5f };   // [m]
    Vec3  vel{ 0.0f, 0.0f, 0.0f };   // [m/s]
    float radius = 0.035f;           // [m]
    float smokeRate = 30.0f;         // [1/s]
    float thetaRate = 26.0f;         // [1/s], samo uz useTemperature
    float push = 0.5f;               // udio razlike brzina po koraku u sredini oblaka
};

// Faze jednog koraka iz tabele 5 specifikacije, istim redoslijedom kao u step().
enum class Phase { Source = 0, Advection, Forces, Boundaries, Divergence, Pressure, Projection, Diagnostics, Count };
constexpr std::size_t kPhaseCount = static_cast<std::size_t>(Phase::Count);
const char* phaseName(Phase p);

// Vrijeme [s] po fazama, sabrano preko svih koraka.
struct PhaseTimes {
    std::array<double, kPhaseCount> seconds{};
    double of(Phase p) const { return seconds[static_cast<std::size_t>(p)]; }
    double total() const {
        double t = 0.0;
        for (double s : seconds) t += s;
        return t;
    }
    // Faze 0-6. Dijagnostika se izvrsava samo svakih nekoliko koraka i nije dio algoritma,
    // pa ne ulazi u vrijeme koraka koje se poredi medju implementacijama.
    double stepTotal() const {
        double t = 0.0;
        for (std::size_t i = 0; i < static_cast<std::size_t>(Phase::Diagnostics); ++i) t += seconds[i];
        return t;
    }
};

// Statistike se racunaju samo nad konacnim vrijednostima; NaN/Inf se broje u invalidCount,
// da jedna pokvarena vrijednost ne sakrije ostale.
struct Diagnostics {
    static constexpr double kMaxCfl = 3.0;       // spec. 2.9: ako CFL trajno predje 3, smanjiti dt
    static constexpr double kRangeTol = 1e-5;    // zaokruzivanje float-a oko granica [0, 1]

    int    step = 0;              // 0 = jos nije mjereno
    double maxSpeed = 0.0;        // max |u|, |v|, |w| [m/s]
    double cfl = 0.0;             // maxSpeed * dt / h
    bool   cflAboveLimit = false;
    double maxDivergence = 0.0;   // po fluidnim celijama, nakon projekcije
    double smokeTotal = 0.0;      // sum c * h^3 [m^3]
    double smokeMin = 0.0;
    double smokeMax = 0.0;
    bool   smokeInRange = true;
    std::size_t invalidCount = 0; // NaN/Inf u u, v, w, p, c, theta
    bool   hasInvalid() const { return invalidCount > 0; }
    bool   ok() const { return !hasInvalid() && smokeInRange; }
};

// Polozaj uzoraka polja na MAC mrezi; odredjuje ofset i dimenzije polja.
enum class Stagger { Cell, U, V, W };

class FluidSolver {
public:
    explicit FluidSolver(const SimConfig& cfg);

    void reset();
    void step();

    void applySource();         // faza 0
    void advect();              // faza 1
    void applyForces();         // faza 2
    void applyBoundaries();     // faza 3
    void computeDivergence();   // faza 4
    void solvePressure();       // faza 5
    void projectVelocity();     // faza 6

    // Vorticity confinement (Fedkiw, Stam, Jensen 2001); poziva ga applyForces() kad je
    // cfg.vorticityEps > 0. Javno da se moze testirati zasebno.
    void applyVorticityConfinement();

    // Vraca broj iteracija.
    int  solvePressureToTolerance(float tol, int maxIters);
    void jacobiIteration();
    // Jedna iteracija izabranog rjesavaca (Jacobi ili crno-crveni Gauss-Seidel/SOR, cfg.pressureSolver).
    void pressureIteration();
    void setPressureMethod(PressureSolver s, float omega) { cfg_.pressureSolver = s; cfg_.sorOmega = omega; }
    // Pritisak u zatvorenoj kutiji je odredjen do konstante (spec. 2.7).
    void subtractMeanPressure();

    // Trilinearna interpolacija; tacka se prvo ogranici na kutiju [0,1]^3 (spec. 2.9),
    // a zatim na raspon uzoraka polja.
    float interpolate(const std::vector<float>& f, Stagger where, Vec3 x) const;
    Vec3  velocityAt(Vec3 x) const;

    // x - signedDt * u(x): +dt prati tacku unazad, -dt unaprijed (za MacCormack).
    Vec3  trace(Vec3 x, float signedDt) const;

    // Racuna i divergenciju, pa je maxAbsDivergence() nakon poziva azuran.
    Diagnostics computeDiagnostics();
    const Diagnostics& lastDiagnostics() const { return lastDiag_; }
    int    diagnosticsCount() const { return diagCount_; }
    double peakCfl() const { return peakCfl_; }

    const PhaseTimes& phaseTimes() const { return times_; }
    void resetPhaseTimes() { times_ = PhaseTimes{}; }

    const SimConfig& config() const { return cfg_; }

    // OpenMP (--impl omp): paralelne petlje imaju klauzulu if(omp_), pa false = serijska implementacija.
    // Broj niti i raspored postavlja program (Parallel.h: setThreadCount, setLoopSchedule).
    void setOpenMP(bool on) { omp_ = on; }
    bool openMP() const { return omp_; }
    Grid3D& grid() { return grid_; }
    const Grid3D& grid() const { return grid_; }
    const std::vector<float>& divergence() const { return div_; }
    int   stepCount() const { return steps_; }

    std::size_t sourceCellCount() const { return sourceCells_.size(); }
    // Broj celija dodatnog izvora s (cfg.extraSources[s]).
    std::size_t extraSourceCellCount(std::size_t s) const {
        return s < extraGaussian_.size() ? extraGaussian_[s].cells.size() : 0;
    }

    // Prepreka zadana mrezom (prazna ako cfg.hasMesh nije postavljen) i statistika njenog prenosa na mrezu.
    // obstacleMesh() je sve sto je cvrsto (cfg.mesh i cfg.extraMeshes); extraObstacleMeshes() su dodatne prepreke
    // pojedinacno, u koordinatama simulacije (prikaz ih boji posebno, npr. krovovi dvorca u S17).
    const TriMesh& obstacleMesh() const { return mesh_; }
    const std::vector<TriMesh>& extraObstacleMeshes() const { return extraMeshes_; }
    // Samo cfg.mesh, bez dodatnih prepreka (za animirani model: uzorak 0).
    const TriMesh& baseObstacleMesh() const { return baseMesh_; }
    const VoxelizeStats& meshStats() const { return meshStats_; }

    // Animirani model (cfg.animation.enabled, S12): trenutni uzorak prepreke (-1 bez animacije), podaci animacije
    // i faktor 0..1 kojim otvorenost usta mnozi dotok dima, toplote i brzinu mlaza.
    int   animationSample() const { return animSample_; }
    const ModelAnimation& animation() const { return anim_; }
    float mouthScale() const { return animScale_; }
    double fireBurstStart() const { return burstStart_; }
    float  thetaMultiplier() const { return animThetaMul_; }
    // Aerotunel (S13): trenutna brzina na ulazu/izlazu (0 bez tunela).
    float  tunnelSpeed() const;
    // Izvor koji crta korisnik (fluid_app, nacin crtanja). Primjenjuje se u fazi izvora svakog koraka dok je active.
    void   setUserSource(const UserSource& s) { user_ = s; }
    const UserSource& userSource() const { return user_; }

    // Iz zadnjeg computeDivergence().
    double maxAbsDivergence() const;

    // L2 norma reziduala jednacine (6), r = (rho/dt) d - lap(p), po fluidnim celijama;
    // racuna se u double da rezidual 1e-6 (test T3) ne utone u gresku zaokruzivanja.
    double pressureResidual() const;
    int    lastPressureIters() const { return lastPressureIters_; }
    double lastRelativeResidual() const { return lastRelResidual_; }

private:
    void buildObstacleMask();
    void buildInvDiag();
    void redBlackSweep(int color);   // 0 = crvene (i+j+k paran), 1 = crne
    void buildSourceCells();
    void buildExtraSourceCells();
    void updateAnimation();              // prije izvora u svakom koraku (samo uz cfg.animation.enabled)
    void setObstacleSample(int sample);  // prepreka iz uzorka animacije + ciscenje polja u novim cvrstim celijama

    void advectField(const std::vector<float>& src, std::vector<float>& dst, Stagger where, AdvectionScheme scheme);
    bool buildActiveMask(const std::vector<float>& src);
    template <Stagger Where>
    void advectFieldT(const std::vector<float>& src, std::vector<float>& dst, AdvectionScheme scheme);
    struct GaussianLists;
    void buildGaussianLists(const SimConfig::GaussianSource& gs, GaussianLists& out) const;
    void applyGaussianSource(const SimConfig::GaussianSource& gs, const GaussianLists& lists, float smokeMul,
                             float thetaMul, float speedMul);
    void injectTunnelDye();
    void applyUserSource();
    void restoreTotal(const std::vector<float>& before, std::vector<float>& after);

    // Tezine Gaussovog izvora racunaju se jednom na CPU-u, pa ih buduce implementacije mogu
    // prepisati u svoje bafere i dobiti isti izvor bez razlika u exp().
    struct WeightedSample {
        std::size_t idx;
        int         i, j, k;
        float       weight;
    };

    template <class F>
    void timed(Phase p, F&& f) {
        const auto t0 = std::chrono::steady_clock::now();
        f();
        const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - t0;
        times_.seconds[static_cast<std::size_t>(p)] += elapsed.count();
    }

    SimConfig cfg_;
    bool    omp_ = false;
    Grid3D  grid_;
    std::vector<float>  div_;
    std::vector<float>  pNew_;
    // Advekcija pise u druge bafere i na kraju ih zamijeni s poljima u grid_ (bez kopiranja),
    // jer svaka tacka mora citati polja s pocetka koraka.
    std::vector<float>  u2_, v2_, w2_, c2_, theta2_;
    // Alociraju se tek kad su MacCormack ili vorticity confinement ukljuceni.
    std::vector<float>  hat_;
    std::vector<float>  cu_, cv_, cw_, ox_, oy_, oz_, om_;
    std::vector<std::size_t> sourceCells_;
    struct GaussianLists {
        std::vector<WeightedSample> cells, facesW, facesU, facesV;
    };
    GaussianLists              gaussian_;        // glavni izvor (cfg.gaussian)
    std::vector<GaussianLists> extraGaussian_;   // cfg.extraSources, istim redom
    // Mreza prepreke: ucitava se u konstruktoru, a u masku/udjele pretvara jednom (maskBuilt_).
    TriMesh       mesh_;
    std::vector<TriMesh> extraMeshes_;   // cfg.extraMeshes postavljene u kutiju (vec spojene u mesh_)
    TriMesh              baseMesh_;      // cfg.mesh bez dodatnih prepreka
    VoxelizeStats meshStats_;
    bool          maskBuilt_ = false;
    ModelAnimation       anim_;
    std::vector<TriMesh> animMeshes_;    // prepreka za svaki uzorak (ucitano jednom u konstruktoru)
    int                  animSample_ = -1;
    float                animScale_ = 1.0f;
    double               burstStart_ = -1.0;   // [s] prvo otvaranje usta (nalet vatre); < 0 = nema
    float                animSmokeMul_ = 1.0f, animThetaMul_ = 1.0f, animSpeedMul_ = 1.0f;
    UserSource           user_;
    std::vector<std::uint8_t> active_;   // maska celija u kojima skalar treba advektovati (buildActiveMask)
    std::vector<float> invDiag_;   // 1 / sum(a) po celijama (samo uz djelimicne stranice)
    int steps_ = 0;
    Diagnostics lastDiag_;
    int         diagCount_ = 0;
    double      peakCfl_ = 0.0;
    PhaseTimes  times_;
    int lastPressureIters_ = 0;
    double lastRelResidual_ = 0.0;
};
