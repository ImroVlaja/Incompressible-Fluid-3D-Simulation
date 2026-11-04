#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// Stranica u(i,j,k) razdvaja celije (i-1,j,k) i (i,j,k); analogno za v i w.

struct Vec3 {
    float x, y, z;
};

class Grid3D {
public:
    explicit Grid3D(int n);

    int   n() const { return n_; }
    float h() const { return h_; }

    // --- broj uzoraka ------
    std::size_t cellCount() const { return std::size_t(n_) * n_ * n_; }
    std::size_t uCount() const { return std::size_t(n_ + 1) * n_ * n_; }
    std::size_t vCount() const { return std::size_t(n_) * (n_ + 1) * n_; }
    std::size_t wCount() const { return std::size_t(n_) * n_ * (n_ + 1); }

    // indeksiranje (bez provjere granica, zbog brzine)
    std::size_t idxC(int i, int j, int k) const {  // i, j, k in [0, N)
        return std::size_t(i) + std::size_t(n_) * (std::size_t(j) + std::size_t(n_) * k);
    }
    std::size_t idxU(int i, int j, int k) const {  // i in [0, N], j, k in [0, N)
        return std::size_t(i) + std::size_t(n_ + 1) * (std::size_t(j) + std::size_t(n_) * k);
    }
    std::size_t idxV(int i, int j, int k) const {  // j in [0, N], i, k in [0, N)
        return std::size_t(i) + std::size_t(n_) * (std::size_t(j) + std::size_t(n_ + 1) * k);
    }
    std::size_t idxW(int i, int j, int k) const {  // k in [0, N], i, j in [0, N)
        return std::size_t(i) + std::size_t(n_) * (std::size_t(j) + std::size_t(n_) * k);
    }

    bool inBounds(int i, int j, int k) const {
        return i >= 0 && i < n_ && j >= 0 && j < n_ && k >= 0 && k < n_;
    }
    // celija izvan kutije je zid. jedno pravilo  i za zidove kutije i prepreku
    bool isSolid(int i, int j, int k) const {
        return !inBounds(i, j, k) || solid[idxC(i, j, k)] != 0;
    }
    bool isFluid(int i, int j, int k) const { return !isSolid(i, j, k); }
    void setSolid(int i, int j, int k, bool s) { solid[idxC(i, j, k)] = s ? 1 : 0; }
    std::size_t solidCount() const;

    // pozicije uzoraka u prostoru [m] treba za advekciju i to 
    Vec3 cellCenter(int i, int j, int k) const {
        return {(i + 0.5f) * h_, (j + 0.5f) * h_, (k + 0.5f) * h_};
    }
    Vec3 uPos(int i, int j, int k) const { return {i * h_, (j + 0.5f) * h_, (k + 0.5f) * h_}; }
    Vec3 vPos(int i, int j, int k) const { return {(i + 0.5f) * h_, j * h_, (k + 0.5f) * h_}; }
    Vec3 wPos(int i, int j, int k) const { return {(i + 0.5f) * h_, (j + 0.5f) * h_, k * h_}; }

    // sva fiz polja = 0 
    void clearFields();

    // --- polja 
    std::vector<float> u, v, w;   // brzina na stranicama
    std::vector<float> p;      // pritisak
    std::vector<float> c;     // konc dima 
    std::vector<float> theta;    // temp
    std::vector<std::uint8_t> solid;  // 1 = cvrsta celija

private:
    int   n_;
    float h_;
};
