#pragma once
// Animirana mreza za prikaz (models/fatalis_anim/prikaz.bin, tools/prepare_fatalis.py): ista topologija u svim
// uzorcima, polozaji tacaka za svaki uzorak (vec u koordinatama simulacije), uv i materijal (tekstura) po trouglu.
// Bez VTK-a; Viewer od ovoga pravi aktere.

#include <cstdint>
#include <string>
#include <vector>

struct AnimatedMesh {
    std::uint32_t              pointCount = 0;
    std::vector<std::string>   textures;    // putanje tekstura (apsolutne ili prazno), indeks = materijal
    std::vector<float>         uv;          // 2 po tacki
    std::vector<std::uint32_t> tris;        // 3 po trouglu
    std::vector<std::uint8_t>  triMaterial; // 1 po trouglu
    std::vector<std::vector<float>> frames; // po uzorku: 3 po tacki
    double                     sampleDt = 0.0;   // [s] vrijeme simulacije izmedju uzoraka (meta.txt)

    bool empty() const { return frames.empty(); }
    // Polozaji tacaka za vrijeme t: linearna interpolacija izmedju susjednih uzoraka; prije prvog / poslije
    // zadnjeg uzorka model stoji u prvom / zadnjem polozaju (kao prepreka u simulaciji).
    void positionsAt(double t, std::vector<float>& out) const;
};

// dir: folder sa prikaz.bin i meta.txt. Baca std::runtime_error.
AnimatedMesh loadAnimatedMesh(const std::string& dir);
