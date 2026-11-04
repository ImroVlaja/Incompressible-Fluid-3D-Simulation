#pragma once

#include <vector>

#include "Grid3D.h"
#include "SimConfig.h"

class FluidSolver {
public:
    explicit FluidSolver(const SimConfig& cfg);

    // vraca sim na pocetno stanje: sva polja 0
    void reset();

    // jedan vremenski korak
    void step();

    // --- faze ---------------
    void applySource();   // faza 0: c = 1 (theta = 1) u celijama izvora
    void applyBoundaries();  // faza 3: brzina kroz zidove i prepreku = 0
    void computeDivergence();  // faza 4: d = div(u)

    // -- pristup ----
    const SimConfig& config() const { return cfg_; }
    Grid3D&  grid() { return grid_; }
    const Grid3D&  grid() const { return grid_; }
    const std::vector<float>& divergence() const { return div_; }
    int   stepCount() const { return steps_; }

    // br celija izvora (racuna se jednom)
    std::size_t sourceCellCount() const { return sourceCells_.size(); }

    // najveca |d| po fluidnim celijama (iz zadnjeg computeDivergence()).
    double maxAbsDivergence() const;

private:
    void buildObstacleMask();
    void buildSourceCells();

    SimConfig cfg_;
    Grid3D  grid_;
    std::vector<float>  div_;  // divergencija, N^3
    std::vector<std::size_t> sourceCells_;  // indeksi celija izvora
    int steps_ = 0;
};
