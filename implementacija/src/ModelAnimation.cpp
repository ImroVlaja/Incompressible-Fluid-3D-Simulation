#include "ModelAnimation.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;

int ModelAnimation::sampleAt(double t) const {
    if (mouth.empty() || !(sampleDt > 0.0)) return 0;
    const int s = static_cast<int>(std::floor(t / sampleDt + 0.5));
    return std::clamp(s, 0, sampleCount() - 1);
}

MouthState ModelAnimation::mouthAt(double t) const {
    if (mouth.empty()) return {};
    const double x = sampleDt > 0.0 ? t / sampleDt : 0.0;
    if (x <= 0.0) return mouth.front();
    const int s0 = static_cast<int>(std::floor(x));
    if (s0 >= sampleCount() - 1) return mouth.back();
    const double     f = x - s0;
    const MouthState &a = mouth[static_cast<std::size_t>(s0)], &b = mouth[static_cast<std::size_t>(s0) + 1];
    auto lerp = [f](double p, double q) { return p + f * (q - p); };
    MouthState m;
    m.x = lerp(a.x, b.x);
    m.y = lerp(a.y, b.y);
    m.z = lerp(a.z, b.z);
    m.dx = lerp(a.dx, b.dx);
    m.dy = lerp(a.dy, b.dy);
    m.dz = lerp(a.dz, b.dz);
    const double len = std::sqrt(m.dx * m.dx + m.dy * m.dy + m.dz * m.dz);
    if (len > 1e-12) { m.dx /= len; m.dy /= len; m.dz /= len; }
    else { m.dx = a.dx; m.dy = a.dy; m.dz = a.dz; }
    m.open = lerp(a.open, b.open);
    return m;
}

ModelAnimation loadModelAnimation(const std::string& firstMeshPath) {
    const fs::path dir = fs::path(firstMeshPath).parent_path();
    ModelAnimation anim;

    // meta.txt: "kljuc vrijednost" po redu; treba samo uzorak_dt.
    {
        std::ifstream in(dir / "meta.txt");
        if (!in) throw std::runtime_error("nema " + (dir / "meta.txt").string());
        std::string line;
        while (std::getline(in, line)) {
            std::istringstream ss(line);
            std::string key;
            ss >> key;
            if (key == "uzorak_dt") ss >> anim.sampleDt;
        }
        if (!(anim.sampleDt > 0.0)) throw std::runtime_error("meta.txt: nema uzorak_dt");
    }

    // usta.csv: uzorak,t,x,y,z,dx,dy,dz,otvorenost,... (prvi red je zaglavlje)
    {
        std::ifstream in(dir / "usta.csv");
        if (!in) throw std::runtime_error("nema " + (dir / "usta.csv").string());
        std::string line;
        std::getline(in, line);
        while (std::getline(in, line)) {
            if (line.empty()) continue;
            std::replace(line.begin(), line.end(), ',', ' ');
            std::istringstream ss(line);
            int        s = 0;
            double     t = 0.0;
            MouthState m;
            if (!(ss >> s >> t >> m.x >> m.y >> m.z >> m.dx >> m.dy >> m.dz >> m.open))
                throw std::runtime_error("usta.csv: neispravan red: " + line);
            if (s != anim.sampleCount()) throw std::runtime_error("usta.csv: uzorci nisu redom");
            anim.mouth.push_back(m);
        }
        if (anim.mouth.empty()) throw std::runtime_error("usta.csv je prazan");
    }

    for (int s = 0; s < anim.sampleCount(); ++s) {
        char name[32];
        std::snprintf(name, sizeof name, "kolizija_%04d.stl", s);
        const fs::path p = dir / name;
        if (!fs::exists(p)) throw std::runtime_error("nema " + p.string());
        anim.meshPaths.push_back(p.string());
    }
    return anim;
}
