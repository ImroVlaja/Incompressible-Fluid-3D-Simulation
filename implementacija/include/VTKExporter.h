#pragma once

#include <string>
#include <vector>

class Grid3D;

// Izvoz polja u VTK ImageData (.vti) za ParaView.
// Zapisuju se (po celijama): c (dim), velocity (brzina usrednjena u centar celije) i solid (maska).
// Format je XML sa ASCII podacima: spor za velike N, ali se moze otvoriti u bilo kojem alatu
// i procitati i tekstualnim editorom.

class VTKExporter {
public:
    // Upisuje trenutno stanje mreze u .vti fajl. Napravi i nedostajuce foldere.
    // Vraca false ako se fajl ne moze napraviti ili upisati. NaN/Inf se upisuju kao 0
    // (ParaView ih ne cita; za njihovo otkrivanje sluzi dijagnostika).
    static bool writeVTI(const Grid3D& grid, const std::string& path);

    // Putanja slike jednog koraka: <dir>/fluid_<scenarij>_N<n>_<korak 6 cifara>.vti
    // ParaView takve fajlove sam grupise u vremensku seriju.
    static std::string framePath(const std::string& dir, const std::string& scenario, int n, int step);

    // Brzina u centru svake celije: srednja vrijednost dvije stranice po osi.
    // out ima 3 * N^3 vrijednosti, poredak (vx, vy, vz) po celiji, i najbrze (x), pa y, pa z.
    static void cellCenterVelocity(const Grid3D& grid, std::vector<float>& out);
};