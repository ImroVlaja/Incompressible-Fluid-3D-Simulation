#include "Grid3D.h"

#include <algorithm>
#include <stdexcept>

namespace {
    int checkedN(int n) {
        if (n <= 0) {
            throw std::invalid_argument("Grid3D: N mora biti > 0");
        }
        return n;
    }
}  // namespace

Grid3D::Grid3D(int n) : n_(checkedN(n)), h_(1.0f / static_cast<float>(n)) {
    u.assign(uCount(), 0.0f);
    v.assign(vCount(), 0.0f);
    w.assign(wCount(), 0.0f);
    p.assign(cellCount(), 0.0f);
    c.assign(cellCount(), 0.0f);
    theta.assign(cellCount(), 0.0f);
    solid.assign(cellCount(), 0);
}

std::size_t Grid3D::solidCount() const {
    return static_cast<std::size_t>(std::count(solid.begin(), solid.end(), std::uint8_t{ 1 }));
}

void Grid3D::clearFields() {
    std::fill(u.begin(), u.end(), 0.0f);
    std::fill(v.begin(), v.end(), 0.0f);
    std::fill(w.begin(), w.end(), 0.0f);
    std::fill(p.begin(), p.end(), 0.0f);
    std::fill(c.begin(), c.end(), 0.0f);
    std::fill(theta.begin(), theta.end(), 0.0f);
}

void Grid3D::allocFractions() {
    au.assign(uCount(), 1.0f);
    av.assign(vCount(), 1.0f);
    aw.assign(wCount(), 1.0f);
    // Zidovi kutije: stranice na x = 0, x = 1 (i analogno za y, z) su zatvorene.
    for (int k = 0; k < n_; ++k)
        for (int j = 0; j < n_; ++j) au[idxU(0, j, k)] = au[idxU(n_, j, k)] = 0.0f;
    for (int k = 0; k < n_; ++k)
        for (int i = 0; i < n_; ++i) av[idxV(i, 0, k)] = av[idxV(i, n_, k)] = 0.0f;
    for (int j = 0; j < n_; ++j)
        for (int i = 0; i < n_; ++i) aw[idxW(i, j, 0)] = aw[idxW(i, j, n_)] = 0.0f;
}

void Grid3D::fractionsFromMask() {
    allocFractions();
    for (int k = 0; k < n_; ++k)
        for (int j = 0; j < n_; ++j)
            for (int i = 0; i < n_; ++i) {
                if (!solid[idxC(i, j, k)]) continue;
                au[idxU(i, j, k)] = au[idxU(i + 1, j, k)] = 0.0f;
                av[idxV(i, j, k)] = av[idxV(i, j + 1, k)] = 0.0f;
                aw[idxW(i, j, k)] = aw[idxW(i, j, k + 1)] = 0.0f;
            }
}

void Grid3D::clearFractions() {
    std::vector<float>().swap(au);
    std::vector<float>().swap(av);
    std::vector<float>().swap(aw);
}
