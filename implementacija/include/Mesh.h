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
// ime: sphere, box, cylinder, cone, tree, volcano, vessel. Baca std::runtime_error.
TriMesh loadMesh(const std::string& spec);

// Primitivi (jedinicne velicine, centar u ishodistu, osa z je "gore"); normale gledaju prema van.
TriMesh makeSphere(int rings = 24, int segments = 48);
TriMesh makeBox();
TriMesh makeCylinder(int segments = 40);   // r = 0.5, z u [-0.5, 0.5]
TriMesh makeCone(int segments = 40);       // r = 0.5 pri dnu (z = -0.5), vrh u z = 0.5
TriMesh makeTree();                         // stablo + tri konusa, z u [0, 1.25] prije skaliranja

// Vulkan (S15): rotaciona povrs sa udubljenim krateram i neravnim padinama. Precnik osnove 1, osnova na z = 0,
// vrh ruba na z = kVolcanoHeight; dno kratera je kVolcanoCraterDepth ispod vrha (ravan disk poluprecnika
// kVolcanoCraterRadius). Zatvorena mreza, normale prema van.
constexpr double kVolcanoHeight = 0.42;
constexpr double kVolcanoRimRadius = 0.13;
constexpr double kVolcanoCraterDepth = 0.075;
constexpr double kVolcanoCraterRadius = 0.09;
TriMesh makeVolcano(int segments = 96);
// Poluprecnik spoljne padine vulkana na visini z (0..kVolcanoHeight) i uglu a, u jedinicama modela (osnova
// precnika 1 sa centrom u (0, 0, 0)), sa istim neravninama kao mreza. Za lavu koja tece niz padinu (renderer).
double volcanoSlopeRadius(double z, double a);
// Visina tla vulkana (bez neravnina) na udaljenosti r od ose: dno kratera, padina ili 0 izvan osnove.
double volcanoGroundHeight(double r);

// Krvni sud sa suzenjem (S18), vec u koordinatama simulacije (MeshObstacle::placed): cvrsto je sve u kutiji osim
// cijevi duz x kroz (y, z) = (0.5, 0.5). Poluprecnik cijevi je vesselRadius(x, theta) (theta: ugao u ravni y-z,
// y = 0.5 + r cos(theta), z = 0.5 + r sin(theta)); naslage (plak) suzavaju cijev oko x = kVesselStenosisX, jace
// odozdo (theta = -90 stepeni), pa je otvor pomaknut nagore, kao kod prave ekscentricne stenoze. Mreza ide malo
// izvan kutije (x u [-0.02, 1.02], spoljasnji kvadrat 0.52 od ose), pa je sve oko cijevi cvrsto.
constexpr double kVesselRadius = 0.27;
constexpr double kVesselStenosisX = 0.38;
constexpr double kVesselStenosisWidth = 0.075;   // sirina Gaussovog suzenja po x [m]
constexpr double kVesselStenosisDepth = 0.62;    // najvece suzenje (odozdo), udio poluprecnika
double  vesselRadius(double x, double theta);
TriMesh makeVessel(int rings = 132, int segments = 64);

// Postavljanje u kutiju [0,1]^3 (redoslijed: osa "gore" -> rotacija oko z -> skaliranje -> pomak):
// najveca dimenzija ogradjujuceg kvadra postaje cfg.size, a centar kvadra ide u (cx, cy, cz).
TriMesh buildPlacedMesh(const MeshObstacle& cfg);

bool writeBinaryStl(const TriMesh& mesh, const std::string& path);
