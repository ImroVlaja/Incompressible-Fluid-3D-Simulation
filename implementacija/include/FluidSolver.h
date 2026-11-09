#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <vector>

#include "Grid3D.h"
#include "SimConfig.h"

// Faze jednog koraka (tabela 5 u specifikaciji); redoslijed = redoslijed u step().
enum class Phase { Source = 0, Advection, Forces, Boundaries, Divergence, Pressure, Projection, Diagnostics, Count };
constexpr std::size_t kPhaseCount = static_cast<std::size_t>(Phase::Count);
const char* phaseName(Phase p);

// Ukupno izmjereno vrijeme [s] po fazama, zbrojeno preko svih koraka (za eksperiment E2).
struct PhaseTimes {
    std::array<double, kPhaseCount> seconds{};
    double of(Phase p) const { return seconds[static_cast<std::size_t>(p)]; }
    double total() const {
        double t = 0.0;
        for (double s : seconds) t += s;
        return t;
    }
};

// Rezultat dijagnostike (faza 7). Sve statistike se racunaju nad konacnim vrijednostima;
// NaN i beskonacne vrijednosti se broje posebno u invalidCount.
struct Diagnostics {
    static constexpr double kMaxCfl = 3.0;       // spec. 2.9: trajno > 3 -> smanjiti korak prije mjerenja
    static constexpr double kRangeTol = 1e-5;    // tolerancija za c u [0, 1] (zaokruzivanje u float-u)

    int    step = 0;              // poslije kojeg koraka je izmjereno (0 = nije mjereno)
    double maxSpeed = 0.0;        // max |u|, |v|, |w| po svim stranicama [m/s]
    double cfl = 0.0;             // max brzina * dt / h: koliko celija fluid najvise predje u koraku
    bool   cflAboveLimit = false; // cfl > kMaxCfl
    double maxDivergence = 0.0;   // max |d| po fluidnim celijama (nakon projekcije)
    double smokeTotal = 0.0;      // ukupna kolicina dima: suma c * h^3 [m^3]
    double smokeMin = 0.0;        // min c
    double smokeMax = 0.0;        // max c
    bool   smokeInRange = true;   // c u [0, 1] (uz kRangeTol)
    std::size_t invalidCount = 0; // broj NaN/Inf vrijednosti u u, v, w, p, c, theta
    bool   hasInvalid() const { return invalidCount > 0; }
    bool   ok() const { return !hasInvalid() && smokeInRange; }
};

// Gdje se uzorci polja nalaze na MAC mrezi (odredjuje ofset i velicinu polja).
enum class Stagger { Cell, U, V, W };

class FluidSolver {
public:
    explicit FluidSolver(const SimConfig& cfg);

    // vraca sim na pocetno stanje: sva polja 0
    void reset();

    // jedan vremenski korak
    void step();

    // --- faze ---------------
    void applySource();   // faza 0: c = 1 (theta = 1) u celijama izvora
    void advect();        // faza 1: semi-Lagrange / MacCormack / BFECC (cfg.advection), backtrace Euler ili RK2
    void applyForces();   // faza 2: uzgon (4) na w; u S3 i hladjenje theta; opciono vorticity confinement
    void applyBoundaries();  // faza 3: brzina kroz zidove i prepreku = 0
    void computeDivergence();  // faza 4: d = div(u)
    void solvePressure();      // faza 5: K Jacobi iteracija + oduzimanje srednje vrijednosti
    void projectVelocity();    // faza 6: u -= dt/rho * grad p, zatim ponovo granice

    // Vorticity confinement (Fedkiw et al. 2001): f = eps * h * (N x omega), N = grad|omega| / |grad|omega||.
    // Dodaje dt * f na stranice izmedju dvije fluidne celije. Poziva se na kraju applyForces()
    // ako je cfg.vorticityEps > 0; javno da se moze testirati zasebno.
    void applyVorticityConfinement();

    // Pritisak do zadate tacnosti (relativni rezidual); vraca broj iteracija.
    int  solvePressureToTolerance(float tol, int maxIters);
    // Jedna Jacobijeva iteracija (8): cita p, pise u pomocni bafer, zamijeni ih.
    void jacobiIteration();
    // Pritisak je odredjen do konstante: oduzmi srednju vrijednost po fluidnim celijama.
    void subtractMeanPressure();

    // Trilinearna interpolacija polja f (raspored uzoraka zadaje `where`) u tacki x [m].
    // Tacka se prvo ogranici na kutiju [0,1]^3 (spec. 2.9), a zatim na raspon uzoraka.
    float interpolate(const std::vector<float>& f, Stagger where, Vec3 x) const;
    // Brzina fluida u proizvoljnoj tacki x (u, v, w interpolirani iz trenutnih polja).
    Vec3  velocityAt(Vec3 x) const;

    // Pomak tacke duz strujanja: x - signedDt * u(x). signedDt = +dt je backtrace, -dt je forward trace.
    // Ako je cfg.rk2Backtrace, koristi se RK2 (midpoint), inace Eulerov korak.
    Vec3  trace(Vec3 x, float signedDt) const;

    // Faza 7: izmjeri stanje simulacije. Poziva computeDivergence(), pa nakon poziva
    // maxAbsDivergence() odgovara trenutnom polju brzina.
    Diagnostics computeDiagnostics();
    // zadnja dijagnostika zabiljezena u step() (svakih cfg.diagnosticsEvery koraka)
    const Diagnostics& lastDiagnostics() const { return lastDiag_; }
    int    diagnosticsCount() const { return diagCount_; }
    double peakCfl() const { return peakCfl_; }   // najveci CFL medju zabiljezenim dijagnostikama

    // Vrijeme po fazama (mjeri se samo unutar step()).
    const PhaseTimes& phaseTimes() const { return times_; }
    void resetPhaseTimes() { times_ = PhaseTimes{}; }

    // -- pristup ----
    const SimConfig& config() const { return cfg_; }
    Grid3D& grid() { return grid_; }
    const Grid3D& grid() const { return grid_; }
    const std::vector<float>& divergence() const { return div_; }
    int   stepCount() const { return steps_; }

    // br celija izvora (racuna se jednom)
    std::size_t sourceCellCount() const { return sourceCells_.size(); }

    // najveca |d| po fluidnim celijama (iz zadnjeg computeDivergence()).
    double maxAbsDivergence() const;

    // L2 norma reziduala jednacine (6): r = (rho/dt) d - (sum p_susjed - n p) / h^2,
    // po fluidnim celijama (d iz zadnjeg computeDivergence()). Racuna se u double.
    double pressureResidual() const;
    int    lastPressureIters() const { return lastPressureIters_; }
    double lastRelativeResidual() const { return lastRelResidual_; }

private:
    void buildObstacleMask();
    void buildSourceCells();

    // Advekcija jednog polja (src -> dst) prema cfg_.advection; maskirane tacke (cvrsto) postaju 0.
    void advectField(const std::vector<float>& src, std::vector<float>& dst, Stagger where);

    // izvrsi f() i dodaj izmjereno vrijeme fazi p
    template <class F>
    void timed(Phase p, F&& f) {
        const auto t0 = std::chrono::steady_clock::now();
        f();
        const std::chrono::duration<double> dt = std::chrono::steady_clock::now() - t0;
        times_.seconds[static_cast<std::size_t>(p)] += dt.count();
    }

    SimConfig cfg_;
    Grid3D  grid_;
    std::vector<float>  div_;  // divergencija, N^3
    std::vector<float>  pNew_; // drugi bafer za Jacobija (p <-> pNew_ se zamjenjuju)
    // drugi baferi za advekciju (stara polja -> nova polja, pa se zamijene bez kopiranja)
    std::vector<float>  u2_, v2_, w2_, c2_, theta2_;
    // pomocni baferi za MacCormack / BFECC (prave se tek kad zatreba)
    std::vector<float>  hat_, err_;
    // pomocni baferi za vorticity confinement (prave se tek kad zatreba)
    std::vector<float>  cu_, cv_, cw_, ox_, oy_, oz_, om_;
    std::vector<std::size_t> sourceCells_;  // indeksi celija izvora
    int steps_ = 0;
    Diagnostics lastDiag_;
    int         diagCount_ = 0;
    double      peakCfl_ = 0.0;
    PhaseTimes  times_;
    int lastPressureIters_ = 0;
    double lastRelResidual_ = 0.0;
};