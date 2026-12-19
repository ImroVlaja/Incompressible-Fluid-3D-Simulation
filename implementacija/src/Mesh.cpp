#include "Mesh.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace {

constexpr double kPi = 3.14159265358979323846;

MeshPoint cross(const MeshPoint& a, const MeshPoint& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
MeshPoint sub(const MeshPoint& a, const MeshPoint& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
double    dot(const MeshPoint& a, const MeshPoint& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool endsWith(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::vector<char> readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("ne mogu otvoriti mrezu: " + path);
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    in.seekg(0, std::ios::beg);
    std::vector<char> data(static_cast<std::size_t>(size));
    if (size > 0) in.read(data.data(), size);
    return data;
}

TriMesh loadStl(const std::string& path) {
    const std::vector<char> data = readFile(path);
    TriMesh mesh;

    // Binarni STL: 80 B zaglavlje + uint32 broj trouglova + 50 B po trouglu. ASCII fajl moze takodje
    // poceti sa "solid", pa je velicina pouzdaniji kriterij od zaglavlja.
    bool binary = false;
    if (data.size() >= 84) {
        std::uint32_t count = 0;
        std::memcpy(&count, data.data() + 80, 4);
        binary = data.size() == 84 + static_cast<std::size_t>(count) * 50;
    }

    if (binary) {
        std::uint32_t count = 0;
        std::memcpy(&count, data.data() + 80, 4);
        mesh.v.reserve(static_cast<std::size_t>(count) * 3);
        mesh.t.reserve(count);
        const char* p = data.data() + 84;
        for (std::uint32_t i = 0; i < count; ++i, p += 50) {
            float f[12];
            std::memcpy(f, p, 48);   // normala (3) + tri vrha (9); normala se ne koristi
            const uint32_t base = static_cast<uint32_t>(mesh.v.size());
            for (int k = 0; k < 3; ++k) mesh.v.push_back({f[3 + 3 * k], f[4 + 3 * k], f[5 + 3 * k]});
            mesh.t.push_back({base, base + 1, base + 2});
        }
    } else {
        std::istringstream in(std::string(data.begin(), data.end()));
        std::string word;
        std::vector<MeshPoint> facet;
        while (in >> word) {
            if (lower(word) != "vertex") continue;
            MeshPoint q;
            if (!(in >> q.x >> q.y >> q.z)) throw std::runtime_error("neispravan ASCII STL: " + path);
            facet.push_back(q);
            if (facet.size() == 3) {
                const uint32_t base = static_cast<uint32_t>(mesh.v.size());
                for (const MeshPoint& f : facet) mesh.v.push_back(f);
                mesh.t.push_back({base, base + 1, base + 2});
                facet.clear();
            }
        }
    }
    if (mesh.t.empty()) throw std::runtime_error("STL nema trouglova: " + path);
    return mesh;
}

TriMesh loadObj(const std::string& path) {
    const std::vector<char> data = readFile(path);
    std::istringstream in(std::string(data.begin(), data.end()));
    TriMesh     mesh;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string        tag;
        ls >> tag;
        if (tag == "v") {
            MeshPoint q;
            ls >> q.x >> q.y >> q.z;
            mesh.v.push_back(q);
        } else if (tag == "f") {
            std::vector<long> idx;
            std::string       tok;
            while (ls >> tok) {
                // "a", "a/b", "a//c", "a/b/c"; negativni indeksi se broje od kraja liste
                const long raw = std::strtol(tok.c_str(), nullptr, 10);
                const long i = raw > 0 ? raw - 1 : static_cast<long>(mesh.v.size()) + raw;
                if (raw == 0 || i < 0 || i >= static_cast<long>(mesh.v.size()))
                    throw std::runtime_error("OBJ: neispravan indeks vrha u " + path);
                idx.push_back(i);
            }
            for (std::size_t k = 2; k < idx.size(); ++k)   // poligon -> lepeza trouglova
                mesh.t.push_back({static_cast<uint32_t>(idx[0]), static_cast<uint32_t>(idx[k - 1]),
                                  static_cast<uint32_t>(idx[k])});
        }
    }
    if (mesh.t.empty()) throw std::runtime_error("OBJ nema povrsina: " + path);
    return mesh;
}

// Dodaje primitiv skaliran i pomaknut (za sastavljanje stabla).
void appendTransformed(TriMesh& dst, const TriMesh& src, double sx, double sy, double sz, double tx, double ty,
                       double tz) {
    TriMesh m = src;
    for (MeshPoint& p : m.v) p = {p.x * sx + tx, p.y * sy + ty, p.z * sz + tz};
    dst.append(m);
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// TriMesh

double MeshBounds::maxExtent() const { return std::max({extentX(), extentY(), extentZ()}); }

MeshBounds TriMesh::bounds() const {
    MeshBounds b;
    if (v.empty()) return b;
    b.lo = b.hi = v[0];
    for (const MeshPoint& p : v) {
        b.lo = {std::min(b.lo.x, p.x), std::min(b.lo.y, p.y), std::min(b.lo.z, p.z)};
        b.hi = {std::max(b.hi.x, p.x), std::max(b.hi.y, p.y), std::max(b.hi.z, p.z)};
    }
    return b;
}

double TriMesh::signedVolume() const {
    double vol = 0.0;
    for (const auto& tri : t) vol += dot(v[tri[0]], cross(v[tri[1]], v[tri[2]]));
    return vol / 6.0;
}

std::size_t TriMesh::openEdgeCount() const {
    std::map<std::pair<uint32_t, uint32_t>, int> edges;
    for (const auto& tri : t)
        for (int e = 0; e < 3; ++e) {
            uint32_t a = tri[e], b = tri[(e + 1) % 3];
            if (a > b) std::swap(a, b);
            ++edges[{a, b}];
        }
    std::size_t open = 0;
    for (const auto& kv : edges)
        if (kv.second != 2) ++open;
    return open;
}

void TriMesh::weld(double tolerance) {
    const double inv = 1.0 / tolerance;
    struct Key {
        long long x, y, z;
        bool operator==(const Key& o) const { return x == o.x && y == o.y && z == o.z; }
    };
    struct KeyHash {
        std::size_t operator()(const Key& k) const {
            return static_cast<std::size_t>(k.x * 73856093LL) ^ static_cast<std::size_t>(k.y * 19349663LL) ^
                   static_cast<std::size_t>(k.z * 83492791LL);
        }
    };
    std::unordered_map<Key, uint32_t, KeyHash> seen;
    std::vector<uint32_t>                      remap(v.size());
    std::vector<MeshPoint>                     out;
    for (std::size_t i = 0; i < v.size(); ++i) {
        const Key k{std::llround(v[i].x * inv), std::llround(v[i].y * inv), std::llround(v[i].z * inv)};
        auto      it = seen.find(k);
        if (it == seen.end()) {
            it = seen.emplace(k, static_cast<uint32_t>(out.size())).first;
            out.push_back(v[i]);
        }
        remap[i] = it->second;
    }
    std::vector<std::array<uint32_t, 3>> tris;
    tris.reserve(t.size());
    for (const auto& tri : t) {
        const std::array<uint32_t, 3> m{remap[tri[0]], remap[tri[1]], remap[tri[2]]};
        if (m[0] != m[1] && m[1] != m[2] && m[0] != m[2]) tris.push_back(m);
    }
    v = std::move(out);
    t = std::move(tris);
}

void TriMesh::append(const TriMesh& other) {
    const uint32_t base = static_cast<uint32_t>(v.size());
    v.insert(v.end(), other.v.begin(), other.v.end());
    for (const auto& tri : other.t) t.push_back({tri[0] + base, tri[1] + base, tri[2] + base});
}

// ---------------------------------------------------------------------------------------------
// Primitivi

TriMesh makeSphere(int rings, int segments) {
    rings = std::max(rings, 3);
    segments = std::max(segments, 3);
    TriMesh m;
    m.v.push_back({0.0, 0.0, 0.5});   // sjeverni pol
    for (int i = 1; i < rings; ++i) {
        const double theta = kPi * i / rings;
        for (int j = 0; j < segments; ++j) {
            const double phi = 2.0 * kPi * j / segments;
            m.v.push_back({0.5 * std::sin(theta) * std::cos(phi), 0.5 * std::sin(theta) * std::sin(phi),
                           0.5 * std::cos(theta)});
        }
    }
    m.v.push_back({0.0, 0.0, -0.5});  // juzni pol
    const uint32_t north = 0, south = static_cast<uint32_t>(m.v.size() - 1);
    auto ring = [&](int i, int j) -> uint32_t {   // prsten i = 1..rings-1
        return static_cast<uint32_t>(1 + (i - 1) * segments + (j % segments));
    };
    for (int j = 0; j < segments; ++j) {
        m.t.push_back({north, ring(1, j), ring(1, j + 1)});
        for (int i = 1; i < rings - 1; ++i) {
            const uint32_t a = ring(i, j), b = ring(i, j + 1), c = ring(i + 1, j + 1), d = ring(i + 1, j);
            m.t.push_back({a, d, c});
            m.t.push_back({a, c, b});
        }
        m.t.push_back({south, ring(rings - 1, j + 1), ring(rings - 1, j)});
    }
    return m;
}

TriMesh makeBox() {
    TriMesh m;
    for (int k = 0; k < 2; ++k)
        for (int j = 0; j < 2; ++j)
            for (int i = 0; i < 2; ++i) m.v.push_back({i - 0.5, j - 0.5, k - 0.5});
    auto id = [](int i, int j, int k) { return static_cast<uint32_t>(i + 2 * j + 4 * k); };
    auto quad = [&](uint32_t a, uint32_t b, uint32_t c, uint32_t d) {   // a b c d suprotno kazaljci gledano izvana
        m.t.push_back({a, c, b});
        m.t.push_back({a, d, c});
    };
    quad(id(0, 0, 0), id(0, 1, 0), id(0, 1, 1), id(0, 0, 1));   // -x
    quad(id(1, 0, 0), id(1, 0, 1), id(1, 1, 1), id(1, 1, 0));   // +x
    quad(id(0, 0, 0), id(0, 0, 1), id(1, 0, 1), id(1, 0, 0));   // -y
    quad(id(0, 1, 0), id(1, 1, 0), id(1, 1, 1), id(0, 1, 1));   // +y
    quad(id(0, 0, 0), id(1, 0, 0), id(1, 1, 0), id(0, 1, 0));   // -z
    quad(id(0, 0, 1), id(0, 1, 1), id(1, 1, 1), id(1, 0, 1));   // +z
    return m;
}

TriMesh makeCylinder(int segments) {
    segments = std::max(segments, 3);
    TriMesh m;
    for (int i = 0; i < segments; ++i) {
        const double a = 2.0 * kPi * i / segments;
        m.v.push_back({0.5 * std::cos(a), 0.5 * std::sin(a), -0.5});   // donji prsten
    }
    for (int i = 0; i < segments; ++i) {
        const double a = 2.0 * kPi * i / segments;
        m.v.push_back({0.5 * std::cos(a), 0.5 * std::sin(a), 0.5});    // gornji prsten
    }
    m.v.push_back({0.0, 0.0, -0.5});
    m.v.push_back({0.0, 0.0, 0.5});
    const uint32_t cb = static_cast<uint32_t>(2 * segments), ct = cb + 1;
    for (int i = 0; i < segments; ++i) {
        const uint32_t b0 = i, b1 = (i + 1) % segments, t0 = segments + i, t1 = segments + (i + 1) % segments;
        m.t.push_back({b0, b1, t1});
        m.t.push_back({b0, t1, t0});
        m.t.push_back({cb, b1, b0});
        m.t.push_back({ct, t0, t1});
    }
    return m;
}

TriMesh makeCone(int segments) {
    segments = std::max(segments, 3);
    TriMesh m;
    for (int i = 0; i < segments; ++i) {
        const double a = 2.0 * kPi * i / segments;
        m.v.push_back({0.5 * std::cos(a), 0.5 * std::sin(a), -0.5});
    }
    m.v.push_back({0.0, 0.0, 0.5});    // vrh
    m.v.push_back({0.0, 0.0, -0.5});   // centar baze
    const uint32_t apex = static_cast<uint32_t>(segments), cb = apex + 1;
    for (int i = 0; i < segments; ++i) {
        const uint32_t b0 = i, b1 = (i + 1) % segments;
        m.t.push_back({b0, b1, apex});
        m.t.push_back({cb, b1, b0});
    }
    return m;
}

// Cetinar za test: stablo i tri konusa koji se preklapaju (preklapanje ne smeta, vidi MeshVoxelizer).
TriMesh makeTree() {
    TriMesh tree;
    const TriMesh cyl = makeCylinder(24), cone = makeCone(40);
    appendTransformed(tree, cyl, 0.14, 0.14, 0.60, 0.0, 0.0, 0.30);    // stablo z 0 .. 0.6
    appendTransformed(tree, cone, 1.00, 1.00, 0.55, 0.0, 0.0, 0.575);  // donji konus, baza z = 0.30
    appendTransformed(tree, cone, 0.76, 0.76, 0.50, 0.0, 0.0, 0.80);   // srednji, baza z = 0.55
    appendTransformed(tree, cone, 0.48, 0.48, 0.45, 0.0, 0.0, 1.025);  // gornji, baza z = 0.80
    return tree;
}

namespace {

// Mreza mora imati normale prema van (signedVolume > 0, kao primitivi); ako je sagradjena obrnuto, okrene se.
void orientOutward(TriMesh& m) {
    if (m.signedVolume() >= 0.0) return;
    for (auto& tri : m.t) std::swap(tri[1], tri[2]);
}

}  // namespace

double volcanoSlopeRadius(double z, double a) {
    const double H = kVolcanoHeight, rim = kVolcanoRimRadius;
    z = std::clamp(z, 0.0, H);
    const double r = rim + (0.5 - rim) * std::pow(1.0 - z / H, 1.6);
    const double bump = 0.045 * std::sin(5.0 * a + 1.3 + 7.0 * z) + 0.025 * std::sin(11.0 * a + 0.5 - 4.0 * z) +
                        0.015 * std::sin(19.0 * a + 2.0 + 13.0 * z);
    return r * (1.0 + bump * std::min(1.0, 4.0 * z / H));     // pri dnu glatko (osnova ostaje krug)
}

double volcanoGroundHeight(double r) {
    const double H = kVolcanoHeight, rim = kVolcanoRimRadius;
    r = std::abs(r);
    if (r >= 0.5) return 0.0;
    if (r <= kVolcanoCraterRadius) return H - kVolcanoCraterDepth;
    if (r <= rim) {   // zid kratera: linearno od dna do ruba
        const double t = (r - kVolcanoCraterRadius) / (rim - kVolcanoCraterRadius);
        return H - kVolcanoCraterDepth * (1.0 - t);
    }
    return H * (1.0 - std::pow((r - rim) / (0.5 - rim), 1.0 / 1.6));
}

// Profil (r, z) od centra osnove, preko ruba osnove, uz padinu do ruba kratera, niz zid kratera do centra dna, pa
// rotacija oko z. Padina je konkavna (strma pri vrhu, blaga pri dnu); neravnine su zbir sinusa po uglu i visini
// (svaki prsten ima svoje tacke, pa mreza ostaje zatvorena).
TriMesh makeVolcano(int segments) {
    segments = std::max(segments, 8);
    struct P { double r, z; bool rough; };
    std::vector<P> prof;
    prof.push_back({0.0, 0.0, false});
    prof.push_back({0.5, 0.0, false});
    constexpr int kSlope = 22;
    const double H = kVolcanoHeight, rim = kVolcanoRimRadius;
    for (int i = 1; i <= kSlope; ++i) {
        const double s = static_cast<double>(i) / kSlope;            // 0 pri dnu, 1 na rubu
        const double z = H * (1.0 - std::pow(1.0 - s, 1.7));         // gusce tacke pri vrhu
        const double r = rim + (0.5 - rim) * std::pow(1.0 - z / H, 1.6);
        prof.push_back({r, z, i < kSlope});
    }
    // rub kratera i zid kratera (blago lijevak), pa dno
    const double floorZ = H - kVolcanoCraterDepth;
    prof.push_back({rim - 0.012, H - 0.004, false});
    prof.push_back({0.5 * (rim + kVolcanoCraterRadius), 0.5 * (H + floorZ), false});
    prof.push_back({kVolcanoCraterRadius, floorZ, false});
    prof.push_back({0.0, floorZ, false});

    TriMesh m;
    const int rings = static_cast<int>(prof.size()) - 2;   // bez dva pola (centar osnove i centar dna kratera)
    m.v.push_back({0.0, 0.0, prof.front().z});
    for (int i = 1; i <= rings; ++i) {
        const P& p = prof[static_cast<std::size_t>(i)];
        for (int j = 0; j < segments; ++j) {
            const double a = 2.0 * kPi * j / segments;
            const double r = p.rough ? volcanoSlopeRadius(p.z, a) : p.r;
            m.v.push_back({r * std::cos(a), r * std::sin(a), p.z});
        }
    }
    m.v.push_back({0.0, 0.0, prof.back().z});
    const uint32_t south = 0, north = static_cast<uint32_t>(m.v.size() - 1);
    auto ring = [&](int i, int j) { return static_cast<uint32_t>(1 + (i - 1) * segments + (j % segments)); };
    for (int j = 0; j < segments; ++j) {
        m.t.push_back({south, ring(1, j + 1), ring(1, j)});
        for (int i = 1; i < rings; ++i) {
            const uint32_t a = ring(i, j), b = ring(i, j + 1), c = ring(i + 1, j + 1), d = ring(i + 1, j);
            m.t.push_back({a, b, c});
            m.t.push_back({a, c, d});
        }
        m.t.push_back({ring(rings, j), ring(rings, j + 1), north});
    }
    orientOutward(m);
    return m;
}

double vesselRadius(double x, double theta) {
    const double g = std::exp(-std::pow((x - kVesselStenosisX) / kVesselStenosisWidth, 2.0));
    // ekscentricno: plak je najdeblji odozdo (sin(theta) = -1), a gore ga skoro nema
    const double side = 0.5 * (1.0 - std::sin(theta));        // 1 dolje, 0 gore
    const double ecc = 0.12 + 0.88 * side * side;
    return kVesselRadius * (1.0 - kVesselStenosisDepth * g * ecc);
}

TriMesh makeVessel(int rings, int segments) {
    rings = std::max(rings, 2);
    segments = std::max(8, (segments + 7) / 8 * 8);   // djeljivo sa 8: uglovi kvadrata su tacke prstena
    constexpr double x0 = -0.02, x1 = 1.02, half = 0.52;
    TriMesh m;
    // unutrasnja povrs: (rings + 1) prstenova po segments tacaka
    for (int r = 0; r <= rings; ++r) {
        const double x = x0 + (x1 - x0) * r / rings;
        for (int j = 0; j < segments; ++j) {
            const double a = 2.0 * kPi * j / segments;
            const double rad = vesselRadius(x, a);
            m.v.push_back({x, 0.5 + rad * std::cos(a), 0.5 + rad * std::sin(a)});
        }
    }
    // spoljasnji kvadrat na oba kraja (tacka kvadrata u istom pravcu kao tacka kruga)
    const uint32_t outer0 = static_cast<uint32_t>(m.v.size());
    for (double x : {x0, x1})
        for (int j = 0; j < segments; ++j) {
            const double a = 2.0 * kPi * j / segments;
            const double c = std::cos(a), s = std::sin(a), k = half / std::max(std::abs(c), std::abs(s));
            m.v.push_back({x, 0.5 + k * c, 0.5 + k * s});
        }
    auto in = [&](int r, int j) { return static_cast<uint32_t>(r * segments + (j % segments)); };
    auto out = [&](int end, int j) { return static_cast<uint32_t>(outer0 + end * segments + (j % segments)); };
    for (int j = 0; j < segments; ++j) {
        for (int r = 0; r < rings; ++r) {   // unutrasnja povrs, normala prema osi (u fluid)
            const uint32_t a = in(r, j), b = in(r, j + 1), c = in(r + 1, j + 1), d = in(r + 1, j);
            m.t.push_back({a, c, b});
            m.t.push_back({a, d, c});
        }
        // spoljasnja povrs (kvadratna prizma), normala od ose
        m.t.push_back({out(0, j), out(0, j + 1), out(1, j + 1)});
        m.t.push_back({out(0, j), out(1, j + 1), out(1, j)});
        // poklopci na krajevima (prsten izmedju kruga i kvadrata)
        m.t.push_back({in(0, j), in(0, j + 1), out(0, j + 1)});
        m.t.push_back({in(0, j), out(0, j + 1), out(0, j)});
        m.t.push_back({in(rings, j), out(1, j + 1), in(rings, j + 1)});
        m.t.push_back({in(rings, j), out(1, j), out(1, j + 1)});
    }
    orientOutward(m);
    return m;
}

// ---------------------------------------------------------------------------------------------

TriMesh loadMesh(const std::string& spec) {
    TriMesh mesh;
    if (spec.rfind("builtin:", 0) == 0) {
        const std::string name = lower(spec.substr(8));
        if (name == "sphere") mesh = makeSphere();
        else if (name == "box") mesh = makeBox();
        else if (name == "cylinder") mesh = makeCylinder();
        else if (name == "cone") mesh = makeCone();
        else if (name == "tree") mesh = makeTree();
        else if (name == "volcano") mesh = makeVolcano();
        else if (name == "vessel") mesh = makeVessel();
        else throw std::runtime_error("nepoznata ugradjena mreza '" + name +
                                      "' (sphere, box, cylinder, cone, tree, volcano, vessel)");
        return mesh;
    }
    const std::string l = lower(spec);
    if (endsWith(l, ".stl")) mesh = loadStl(spec);
    else if (endsWith(l, ".obj")) mesh = loadObj(spec);
    else throw std::runtime_error("nepoznat format mreze (podrzano: .stl, .obj, builtin:ime): " + spec);

    // Vrhovi se spajaju relativno prema velicini modela
    const double ext = mesh.bounds().maxExtent();
    mesh.weld(std::max(ext, 1e-12) * 1e-6);
    if (mesh.empty()) throw std::runtime_error("mreza nema valjanih trouglova: " + spec);
    return mesh;
}

TriMesh buildPlacedMesh(const MeshObstacle& cfg) {
    TriMesh mesh = loadMesh(cfg.path);
    if (cfg.placed) return mesh;

    const double rot = cfg.rotZDeg * kPi / 180.0;
    const double cr = std::cos(rot), sr = std::sin(rot);
    for (MeshPoint& p : mesh.v) {
        if (cfg.yUp) p = {p.x, -p.z, p.y};            // y gore -> z gore (rotacija oko x za +90 stepeni)
        p = {cr * p.x - sr * p.y, sr * p.x + cr * p.y, p.z};
    }

    const MeshBounds b = mesh.bounds();
    const double     ext = b.maxExtent();
    if (!(ext > 0.0)) throw std::runtime_error("mreza ima nulte dimenzije");
    const double     scale = cfg.size / ext;
    const MeshPoint  c = b.center();
    for (MeshPoint& p : mesh.v)
        p = {(p.x - c.x) * scale * cfg.stretchX + cfg.cx, (p.y - c.y) * scale * cfg.stretchY + cfg.cy,
             (p.z - c.z) * scale * cfg.stretchZ + cfg.cz};
    return mesh;
}

bool writeBinaryStl(const TriMesh& mesh, const std::string& path) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    char header[80] = {};
    std::snprintf(header, sizeof header, "FluidSim3D obstacle mesh");
    out.write(header, 80);
    const std::uint32_t count = static_cast<std::uint32_t>(mesh.t.size());
    out.write(reinterpret_cast<const char*>(&count), 4);
    for (const auto& tri : mesh.t) {
        const MeshPoint& a = mesh.v[tri[0]];
        const MeshPoint& b = mesh.v[tri[1]];
        const MeshPoint& c = mesh.v[tri[2]];
        MeshPoint        n = cross(sub(b, a), sub(c, a));
        const double     len = std::sqrt(dot(n, n));
        if (len > 0.0) n = {n.x / len, n.y / len, n.z / len};
        const float f[12] = {float(n.x), float(n.y), float(n.z), float(a.x), float(a.y), float(a.z),
                             float(b.x), float(b.y), float(b.z), float(c.x), float(c.y), float(c.z)};
        out.write(reinterpret_cast<const char*>(f), 48);
        const std::uint16_t attr = 0;
        out.write(reinterpret_cast<const char*>(&attr), 2);
    }
    return static_cast<bool>(out);
}
