#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>

#include "FluidSolver.h"
#include "SimConfig.h"

// fluid_serial [scenarij] [N] [broj_koraka]

int main(int argc, char** argv) {
    try {
        const ScenarioId id = argc > 1 ? parseScenario(argv[1]) : ScenarioId::S1;
        const int n = argc > 2 ? std::atoi(argv[2]) : 32;
        const int  steps = argc > 3 ? std::atoi(argv[3]) : 1;

        const SimConfig cfg = makeScenario(id, n);
        FluidSolver  solver(cfg);

        std::printf("FluidSim3D - serijska implementacija\n");
        std::printf("Scenarij %s | N = %d (h = %.5f m) | dt = %.4f s | rho = %.1f kg/m^3\n",
                    cfg.name.c_str(), n, solver.grid().h(), cfg.dt, cfg.rho);
        std::printf("Celije izvora: %zu | cvrste celije: %zu od %zu\n", solver.sourceCellCount(), solver.grid().solidCount(),
                solver.grid().cellCount());

        for (int s = 0; s < steps; ++s) solver.step();

        std::printf("Koraka: %d | max |div u| = %.3e\n",
                    solver.stepCount(), solver.maxAbsDivergence());
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Greska: %s\n", e.what());
        return 1;
    }
}
