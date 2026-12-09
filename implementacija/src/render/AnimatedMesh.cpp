#include "render/AnimatedMesh.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;

void AnimatedMesh::positionsAt(double t, std::vector<float>& out) const
{
    if (frames.empty()) { out.clear(); return; }
    const double x = sampleDt > 0.0 ? t / sampleDt : 0.0;
    const int    last = static_cast<int>(frames.size()) - 1;
    if (x <= 0.0) { out = frames.front(); return; }
    const int s0 = static_cast<int>(std::floor(x));
    if (s0 >= last) { out = frames.back(); return; }
    const float               f = static_cast<float>(x - s0);
    const std::vector<float>& a = frames[static_cast<std::size_t>(s0)];
    const std::vector<float>& b = frames[static_cast<std::size_t>(s0) + 1];
    out.resize(a.size());
    for (std::size_t i = 0; i < a.size(); ++i) out[i] = a[i] + f * (b[i] - a[i]);
}

namespace {

template <class T>
void readRaw(std::ifstream& in, T* dst, std::size_t count, const char* what)
{
    in.read(reinterpret_cast<char*>(dst), static_cast<std::streamsize>(count * sizeof(T)));
    if (!in) throw std::runtime_error(std::string("prikaz.bin: prekratak fajl (") + what + ")");
}

}  // namespace

AnimatedMesh loadAnimatedMesh(const std::string& dirName)
{
    const fs::path dir(dirName);
    AnimatedMesh   m;
    {
        std::ifstream meta(dir / "meta.txt");
        if (!meta) throw std::runtime_error("nema " + (dir / "meta.txt").string());
        std::string line;
        while (std::getline(meta, line)) {
            std::istringstream ss(line);
            std::string        key;
            ss >> key;
            if (key == "uzorak_dt") ss >> m.sampleDt;
        }
        if (!(m.sampleDt > 0.0)) throw std::runtime_error("meta.txt: nema uzorak_dt");
    }

    std::ifstream in(dir / "prikaz.bin", std::ios::binary);
    if (!in) throw std::runtime_error("nema " + (dir / "prikaz.bin").string());
    char magic[8];
    readRaw(in, magic, 8, "zaglavlje");
    if (std::memcmp(magic, "FATALIS1", 8) != 0) throw std::runtime_error("prikaz.bin: nepoznat format");
    std::uint32_t hdr[4];   // tacke, trouglovi, uzorci, materijali
    readRaw(in, hdr, 4, "zaglavlje");
    m.pointCount = hdr[0];
    const std::uint32_t triCount = hdr[1], frameCount = hdr[2], matCount = hdr[3];
    if (m.pointCount == 0 || triCount == 0 || frameCount == 0 || matCount > 255)
        throw std::runtime_error("prikaz.bin: neispravno zaglavlje");
    for (std::uint32_t i = 0; i < matCount; ++i) {
        std::uint32_t len = 0;
        readRaw(in, &len, 1, "ime teksture");
        std::string name(len, '\0');
        if (len) readRaw(in, name.data(), len, "ime teksture");
        const fs::path p = dir / name;
        m.textures.push_back(!name.empty() && fs::exists(p) ? p.string() : std::string());
    }
    m.uv.resize(2u * m.pointCount);
    readRaw(in, m.uv.data(), m.uv.size(), "uv");
    m.tris.resize(3u * triCount);
    readRaw(in, m.tris.data(), m.tris.size(), "trouglovi");
    m.triMaterial.resize(triCount);
    readRaw(in, m.triMaterial.data(), m.triMaterial.size(), "materijali");
    for (std::uint32_t idx : m.tris)
        if (idx >= m.pointCount) throw std::runtime_error("prikaz.bin: indeks tacke van opsega");
    for (std::uint8_t mat : m.triMaterial)
        if (mat >= matCount) throw std::runtime_error("prikaz.bin: materijal van opsega");
    m.frames.resize(frameCount);
    for (auto& f : m.frames) {
        f.resize(3u * m.pointCount);
        readRaw(in, f.data(), f.size(), "polozaji");
    }
    return m;
}
