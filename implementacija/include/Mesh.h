#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "SimConfig.h"

// Trouglasta mreza (povrs prepreke). Geometrija je u double, jer se samo jednom pretvara u
// masku/frakcije na pocetku simulacije; rjesavac je dalje ne vidi.
struct MeshPoint {
    double x = 0.0, y = 0.0, z = 0.0;
};

struct MeshBounds {
    MeshPoint lo, hi;
    double extentX() const { return hi.x - lo.x; }
    double extentY() const { return hi.y - lo.y; }
    double extentZ() const { return hi.z - lo.z; }
    double maxExtent() const;
    MeshPoint center() const { return {0.5 * (lo.x + hi.x), 0.5 * (lo.y + hi.y), 0.5 * (lo.z + hi.z)}; }
};

struct TriMesh {
    std::vector<MeshPoint>                v;
    std::vector<std::array<uint32_t, 3>>  t;

    bool        empty() const { return t.empty(); }
    MeshBounds  bounds() const;
    // Zapremina iz predznacenih tetraedara; > 0 kad su normale okrenute prema van.
    double      signedVolume() const;
    // Svaka ivica mora pripadati tacno dvama trouglovima (zatvorena, mnogostruka povrs).
    // Vraca broj "otvorenih" ivica (0 = zatvorena mreza).
    std::size_t openEdgeCount() const;
    // Spaja vrhove koji se poklapaju (STL ih ponavlja za svaki trougao) i izbacuje degenerisane trouglove.
    void        weld(double tolerance);
    void        append(const TriMesh& other);
};

// Ucitavanje. `spec` je ili putanja do .stl (binarni ili ASCII) / .obj, ili "builtin:<ime>" gdje je
// ime: sphere, box, cylinder, cone, tree. Baca std::runtime_error.
TriMesh loadMesh(const std::string& spec);

// Primitivi (jedinicne velicine, centar u ishodistu, osa z je "gore"); normale gledaju prema van.
TriMesh makeSphere(int rings = 24, int segments = 48);
TriMesh makeBox();
TriMesh makeCylinder(int segments = 40);   // r = 0.5, z u [-0.5, 0.5]
TriMesh makeCone(int segments = 40);       // r = 0.5 pri dnu (z = -0.5), vrh u z = 0.5
TriMesh makeTree();                         // stablo + tri konusa, z u [0, 1.25] prije skaliranja

// Postavljanje u kutiju [0,1]^3 (redoslijed: osa "gore" -> rotacija oko z -> skaliranje -> pomak):
// najveca dimenzija ogradjujuceg kvadra postaje cfg.size, a centar kvadra ide u (cx, cy, cz).
TriMesh buildPlacedMesh(const MeshObstacle& cfg);

bool writeBinaryStl(const TriMesh& mesh, const std::string& path);
