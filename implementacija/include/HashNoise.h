#pragma once

#include <cstdint>

// Deterministicki sum za --viz: ista vrijednost za isto (i, j, k, korak, seed) u svakoj
// implementaciji i na svakom broju niti, bez stanja koje bi se dijelilo medju nitima.
// Koriste se samo 32-bitne operacije nad uint (mnozenje po modulu 2^32, xor, pomaci) i
// pretvaranje 24-bitnog cijelog broja u float, sto je tacno i u GLSL-u (uint, uintBitsToFloat
// nije potreban), pa GPU verzija moze dati bit-identican sum:
//   uint hashMix(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }
// hashMix je "lowbias32" (C. Wellons, https://nullprogram.com/blog/2018/07/31/).
inline std::uint32_t hashMix(std::uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

inline std::uint32_t hashCell(int i, int j, int k, int step, std::uint32_t seed) {
    std::uint32_t h = hashMix(seed);
    h = hashMix(h ^ static_cast<std::uint32_t>(step));
    h = hashMix(h ^ static_cast<std::uint32_t>(k));
    h = hashMix(h ^ static_cast<std::uint32_t>(j));
    return hashMix(h ^ static_cast<std::uint32_t>(i));
}

// Ravnomjerno u [-1, 1); gornja 24 bita stanu tacno u mantisu float-a.
inline float hashSigned(int i, int j, int k, int step, std::uint32_t seed) {
    const float unit = static_cast<float>(hashCell(i, j, k, step, seed) >> 8) * (1.0f / 16777216.0f);
    return 2.0f * unit - 1.0f;
}
