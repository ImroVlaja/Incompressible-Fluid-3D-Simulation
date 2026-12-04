#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

struct Vec3 {
    float x, y, z;
};

// MAC mreza (spec. 2.1): p, c i theta u centrima celija, svaka komponenta brzine na stranicama
// okomitim na svoju osu. Stranica u(i,j,k) lezi na x = i*h i razdvaja celije (i-1,j,k) i (i,j,k),
// pa po x ima N+1 uzoraka; analogno v po y i w po z.
// Raspored u memoriji: i najbrze, pa j, pa k.
class Grid3D {
public:
    explicit Grid3D(int n);

    int   n() const { return n_; }
    float h() const { return h_; }

    std::size_t cellCount() const { return std::size_t(n_) * n_ * n_; }
    std::size_t uCount() const { return std::size_t(n_ + 1) * n_ * n_; }
    std::size_t vCount() const { return std::size_t(n_) * (n_ + 1) * n_; }
    std::size_t wCount() const { return std::size_t(n_) * n_ * (n_ + 1); }

    // Bez provjere granica: pozivaju se u najunutrasnjijim petljama.
    std::size_t idxC(int i, int j, int k) const {  // i, j, k u [0, N)
        return std::size_t(i) + std::size_t(n_) * (std::size_t(j) + std::size_t(n_) * k);
    }
    std::size_t idxU(int i, int j, int k) const {  // i u [0, N]
        return std::size_t(i) + std::size_t(n_ + 1) * (std::size_t(j) + std::size_t(n_) * k);
    }
    std::size_t idxV(int i, int j, int k) const {  // j u [0, N]
        return std::size_t(i) + std::size_t(n_) * (std::size_t(j) + std::size_t(n_ + 1) * k);
    }
    std::size_t idxW(int i, int j, int k) const {  // k u [0, N]
        return std::size_t(i) + std::size_t(n_) * (std::size_t(j) + std::size_t(n_) * k);
    }

    bool inBounds(int i, int j, int k) const {
        return i >= 0 && i < n_ && j >= 0 && j < n_ && k >= 0 && k < n_;
    }
    // Celija izvan kutije se tretira kao cvrsta, pa zidovi kutije i prepreka imaju isto pravilo.
    bool isSolid(int i, int j, int k) const {
        return !inBounds(i, j, k) || solid[idxC(i, j, k)] != 0;
    }
    bool isFluid(int i, int j, int k) const { return !isSolid(i, j, k); }
    void setSolid(int i, int j, int k, bool s) { solid[idxC(i, j, k)] = s ? 1 : 0; }
    std::size_t solidCount() const;

    // Udio otvorene povrsine stranice u [0, 1] (djelimicne stranice za prepreke zadane mrezom).
    // Prazni nizovi = obicna maska (voksel): stranica je otvorena ako nijedna susjedna celija nije cvrsta.
    // Kad su alocirani, a == 0 znaci zatvorenu stranicu (zid kutije, prepreka), a u (0, 1] otvorenu.
    // FluidSolver ih uvijek alocira (fractionsFromMask za kuglu i voxel mrezu), pa pritisak ima jednu putanju.
    // Nikad nije 0 < a < minFraction; stranice uz cvrste celije su 0.
    bool hasFractions() const { return !au.empty(); }
    void allocFractions();   // sve unutrasnje stranice 1, zidovi kutije 0
    void fractionsFromMask();   // udjeli iz maske solid: 0 uz zid kutije ili cvrstu celiju, inace 1
    void clearFractions();
    bool blockedU(int i, int j, int k) const {   // i u [0, N]
        return au.empty() ? (isSolid(i - 1, j, k) || isSolid(i, j, k)) : au[idxU(i, j, k)] <= 0.0f;
    }
    bool blockedV(int i, int j, int k) const {
        return av.empty() ? (isSolid(i, j - 1, k) || isSolid(i, j, k)) : av[idxV(i, j, k)] <= 0.0f;
    }
    bool blockedW(int i, int j, int k) const {
        return aw.empty() ? (isSolid(i, j, k - 1) || isSolid(i, j, k)) : aw[idxW(i, j, k)] <= 0.0f;
    }

    // Polozaji uzoraka [m].
    Vec3 cellCenter(int i, int j, int k) const {
        return { (i + 0.5f) * h_, (j + 0.5f) * h_, (k + 0.5f) * h_ };
    }
    Vec3 uPos(int i, int j, int k) const { return { i * h_, (j + 0.5f) * h_, (k + 0.5f) * h_ }; }
    Vec3 vPos(int i, int j, int k) const { return { (i + 0.5f) * h_, j * h_, (k + 0.5f) * h_ }; }
    Vec3 wPos(int i, int j, int k) const { return { (i + 0.5f) * h_, (j + 0.5f) * h_, k * h_ }; }

    // Brise fizicka polja; maska prepreke ostaje.
    void clearFields();

    std::vector<float> u, v, w;
    std::vector<float> p;
    std::vector<float> c;       // koncentracija dima/boje, [0, 1]
    std::vector<float> theta;   // temperatura relativno prema okolini, 1 u izvoru (S3)
    std::vector<std::uint8_t> solid;
    std::vector<float> au, av, aw;   // udjeli otvorenosti stranica (vidi hasFractions)

private:
    int   n_;
    float h_;
};
