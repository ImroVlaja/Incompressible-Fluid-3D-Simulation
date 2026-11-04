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
    return static_cast<std::size_t>(std::count(solid.begin(), solid.end(), std::uint8_t{1}));
}

void Grid3D::clearFields() {
    std::fill(u.begin(), u.end(), 0.0f);
    std::fill(v.begin(), v.end(), 0.0f);
    std::fill(w.begin(), w.end(), 0.0f);
    std::fill(p.begin(), p.end(), 0.0f);
    std::fill(c.begin(), c.end(), 0.0f);
    std::fill(theta.begin(), theta.end(), 0.0f);
}
