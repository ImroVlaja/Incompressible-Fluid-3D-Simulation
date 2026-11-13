#include "MeshVoxelizer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace {

// Trougao projektovan na ravan (y, z): zraka ide duz +x kroz tacku (y, z).
struct RayTri {
    double y0, z0, y1, z1, y2, z2;
    double x0;
    double den;        // x-komponenta normale = 2 * povrsina projekcije, sa predznakom
    double ny, nz;     // ostale komponente normale (za ravan trougla)
};

}  // namespace

// Metoda: povrs se uzorkuje zrakama duz x na finoj resetki R = N * S (S uzoraka po celiji po osi).
// Za svaku zraku se nadju presjeci sa trouglovima i broj namotaja (+1 ulaz, -1 izlaz); tacka je unutar
// tijela kad je namotaj != 0. Iz tako dobijene fine maske racunaju se
//   - centar celije u tijelu (za MeshMode::Voxel),
//   - udio zatvorene povrsi svake stranice (za MeshMode::Fraction): prosjek maske na S x S uzoraka u
//     ravni stranice, a po normali polovina gornjeg i polovina donjeg sloja (stranica lezi izmedju njih).
VoxelizeStats voxelizeMesh(const TriMesh& mesh, Grid3D& g, const MeshObstacle& cfg) {
    VoxelizeStats stats;
    const int  n = g.n();
    const bool frac = cfg.mode == MeshMode::Fraction;
    int        S = frac ? std::max(1, cfg.samples) : 1;
    if (S % 2 == 0) ++S;                       // neparan, da srednji uzorak padne tacno u centar celije
    const int    R = n * S;
    const double dx = 1.0 / R;
    const double jy = 1.0e-6 * dx, jz = 2.7e-6 * dx;   // mikro-pomak da zrake ne pogode ivice trouglova

    stats.meshVolume = std::abs(mesh.signedVolume());

    // --- trouglovi ---
    std::vector<RayTri> tris;
    tris.reserve(mesh.t.size());
    std::vector<std::uint32_t> triY0, triY1, triZ0, triZ1;   // opseg fine resetke koji trougao pokriva
    for (const auto& t : mesh.t) {
        const MeshPoint &a = mesh.v[t[0]], &b = mesh.v[t[1]], &c = mesh.v[t[2]];
        RayTri r;
        r.y0 = a.y; r.z0 = a.z; r.y1 = b.y; r.z1 = b.z; r.y2 = c.y; r.z2 = c.z; r.x0 = a.x;
        const double ax = b.x - a.x, ay = b.y - a.y, az = b.z - a.z;
        const double bx = c.x - a.x, by = c.y - a.y, bz = c.z - a.z;
        r.den = ay * bz - az * by;
        r.ny = az * bx - ax * bz;
        r.nz = ax * by - ay * bx;
        if (std::abs(r.den) < 1e-18) continue;   // paralelan zraci: nikad je ne presijeca
        const double ymin = std::min({a.y, b.y, c.y}), ymax = std::max({a.y, b.y, c.y});
        const double zmin = std::min({a.z, b.z, c.z}), zmax = std::max({a.z, b.z, c.z});
        auto lo = [&](double v) { return std::clamp(static_cast<int>(std::ceil(v / dx - 0.5)) - 1, 0, R - 1); };
        auto hi = [&](double v) { return std::clamp(static_cast<int>(std::floor(v / dx - 0.5)) + 1, 0, R - 1); };
        if (ymax < 0.0 || ymin > 1.0 || zmax < 0.0 || zmin > 1.0) continue;
        triY0.push_back(lo(ymin)); triY1.push_back(hi(ymax));
        triZ0.push_back(lo(zmin)); triZ1.push_back(hi(zmax));
        tris.push_back(r);
    }

    // --- kofe po kolonama (CSR) ---
    const std::size_t cols = static_cast<std::size_t>(R) * R;
    std::vector<std::uint32_t> start(cols + 1, 0), items;
    for (std::size_t ti = 0; ti < tris.size(); ++ti)
        for (std::uint32_t fk = triZ0[ti]; fk <= triZ1[ti]; ++fk)
            for (std::uint32_t fj = triY0[ti]; fj <= triY1[ti]; ++fj) ++start[fj + static_cast<std::size_t>(R) * fk + 1];
    for (std::size_t c = 0; c < cols; ++c) start[c + 1] += start[c];
    items.resize(start[cols]);
    {
        std::vector<std::uint32_t> fill(start.begin(), start.end() - 1);
        for (std::size_t ti = 0; ti < tris.size(); ++ti)
            for (std::uint32_t fk = triZ0[ti]; fk <= triZ1[ti]; ++fk)
                for (std::uint32_t fj = triY0[ti]; fj <= triY1[ti]; ++fj)
                    items[fill[fj + static_cast<std::size_t>(R) * fk]++] = static_cast<std::uint32_t>(ti);
    }

    // --- akumulatori ---
    std::vector<std::uint8_t> centerIn(g.cellCount(), 0);
    std::vector<float>        coverU, coverV, coverW;
    if (frac) {
        coverU.assign(g.uCount(), 0.0f);
        coverV.assign(g.vCount(), 0.0f);
        coverW.assign(g.wCount(), 0.0f);
    }

    std::vector<std::pair<double, int>> hits;
    std::vector<std::uint8_t>           mask(R);
    std::vector<int>                    xcount(n);
    std::size_t                         insideSamples = 0;

    for (int fk = 0; fk < R; ++fk) {
        const double z = (fk + 0.5) * dx + jz;
        for (int fj = 0; fj < R; ++fj) {
            const std::size_t col = static_cast<std::size_t>(fj) + static_cast<std::size_t>(R) * fk;
            if (start[col] == start[col + 1]) continue;
            const double y = (fj + 0.5) * dx + jy;

            hits.clear();
            for (std::uint32_t q = start[col]; q < start[col + 1]; ++q) {
                const RayTri& r = tris[items[q]];
                const double  py = y - r.y0, pz = z - r.z0;
                const double  l1 = (py * (r.z2 - r.z0) - pz * (r.y2 - r.y0)) / r.den;
                const double  l2 = ((r.y1 - r.y0) * pz - (r.z1 - r.z0) * py) / r.den;
                const double  l0 = 1.0 - l1 - l2;
                if (l0 < 0.0 || l1 < 0.0 || l2 < 0.0) continue;
                const double x = r.x0 - (r.ny * py + r.nz * pz) / r.den;
                hits.emplace_back(x, r.den > 0.0 ? -1 : +1);   // normala prema +x: zraka izlazi iz tijela
            }
            if (hits.empty()) continue;
            std::sort(hits.begin(), hits.end());

            std::fill(mask.begin(), mask.end(), std::uint8_t{0});
            int winding = 0;
            for (std::size_t h = 0; h < hits.size(); ++h) {
                if (winding != 0 && h > 0) {
                    const int a = std::max(0, static_cast<int>(std::ceil(hits[h - 1].first / dx - 0.5)));
                    const int b = std::min(R, static_cast<int>(std::ceil(hits[h].first / dx - 0.5)));
                    for (int f = a; f < b; ++f) mask[f] = 1;
                }
                winding += hits[h].second;
            }
            if (winding != 0) ++stats.unbalancedColumns;
            for (int f = 0; f < R; ++f) insideSamples += mask[f];

            const int j = fj / S, k = fk / S, sj = fj % S, sk = fk % S;
            if (sj == S / 2 && sk == S / 2)
                for (int i = 0; i < n; ++i) centerIn[g.idxC(i, j, k)] = mask[i * S + S / 2];
            if (!frac) continue;

            // stranice okomite na x: izmedju finih celija i*S-1 i i*S
            for (int i = 1; i < n; ++i)
                coverU[g.idxU(i, j, k)] += 0.5f * static_cast<float>(mask[i * S - 1] + mask[i * S]);

            // broj uzoraka po celiji duz x
            for (int i = 0; i < n; ++i) {
                int c = 0;
                for (int s = 0; s < S; ++s) c += mask[i * S + s];
                xcount[i] = c;
            }
            auto addV = [&](int jf) {
                for (int i = 0; i < n; ++i) coverV[g.idxV(i, jf, k)] += 0.5f * static_cast<float>(xcount[i]);
            };
            auto addW = [&](int kf) {
                for (int i = 0; i < n; ++i) coverW[g.idxW(i, j, kf)] += 0.5f * static_cast<float>(xcount[i]);
            };
            if (sj == 0 && j >= 1) addV(j);
            if (sj == S - 1 && j + 1 <= n - 1) addV(j + 1);
            if (sk == 0 && k >= 1) addW(k);
            if (sk == S - 1 && k + 1 <= n - 1) addW(k + 1);
        }
    }
    stats.gridVolume = static_cast<double>(insideSamples) * dx * dx * dx;

    // --- upis u mrezu ---
    if (!frac) {
        g.clearFractions();
        g.solid = centerIn;
        stats.solidCells = g.solidCount();
        return stats;
    }

    g.allocFractions();
    const float norm = 1.0f / static_cast<float>(S * S);
    const float minF = std::max(0.0f, cfg.minFraction);
    auto convert = [&](std::vector<float>& a, const std::vector<float>& cover, int nx, int ny, int nz, int axis) {
        for (int k = 0; k < nz; ++k)
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i) {
                    const int  coord = axis == 0 ? i : (axis == 1 ? j : k);
                    const int  last = axis == 0 ? nx - 1 : (axis == 1 ? ny - 1 : nz - 1);
                    if (coord == 0 || coord == last) continue;   // zidovi kutije ostaju zatvoreni
                    const std::size_t idx = static_cast<std::size_t>(i) + static_cast<std::size_t>(nx) *
                                            (static_cast<std::size_t>(j) + static_cast<std::size_t>(ny) * k);
                    float open = 1.0f - cover[idx] * norm;
                    if (open < minF) open = 0.0f;
                    else if (open > 0.999f) open = 1.0f;
                    a[idx] = open;
                }
    };
    convert(g.au, coverU, n + 1, n, n, 0);
    convert(g.av, coverV, n, n + 1, n, 1);
    convert(g.aw, coverW, n, n, n + 1, 2);

    // Celija je cvrsta kad su joj svih sest stranica zatvorene (unutar tijela ili uz zid/prepreku).
    std::fill(g.solid.begin(), g.solid.end(), std::uint8_t{0});
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const float a[6] = {g.au[g.idxU(i, j, k)], g.au[g.idxU(i + 1, j, k)], g.av[g.idxV(i, j, k)],
                                    g.av[g.idxV(i, j + 1, k)], g.aw[g.idxW(i, j, k)], g.aw[g.idxW(i, j, k + 1)]};
                bool allClosed = true, anyCut = false;
                for (float x : a) {
                    if (x > 0.0f) allClosed = false;
                    if (x > 0.0f && x < 1.0f) anyCut = true;
                }
                if (allClosed) {
                    g.solid[g.idxC(i, j, k)] = 1;
                    ++stats.solidCells;
                } else if (anyCut) {
                    ++stats.cutCells;
                }
            }
    return stats;
}
