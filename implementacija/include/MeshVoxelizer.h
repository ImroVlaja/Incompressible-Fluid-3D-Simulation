#pragma once

#include <cstddef>

#include "Grid3D.h"
#include "Mesh.h"
#include "SimConfig.h"

struct VoxelizeStats {
    std::size_t solidCells = 0;        // celije koje rjesavac tretira kao cvrste
    std::size_t cutCells = 0;          // fluidne celije kroz koje prolazi povrs (barem jedna djelimicna stranica)
    std::size_t unbalancedColumns = 0; // zrake koje ne zavrse izvan tijela: mreza nije zatvorena
    double      meshVolume = 0.0;      // |zapremina| mreze [m^3]
    double      gridVolume = 0.0;      // zapremina koju rjesavac vidi kao prepreku [m^3] (procjena)
};

// Postavlja grid.solid i, za MeshMode::Fraction, grid.au/av/aw. Mreza mora biti vec postavljena u kutiju
// [0,1]^3 (buildPlacedMesh). Unutrasnjost se odredjuje brojem namotaja (zrake duz x), pa radi i za
// mreze sa preklopljenim dijelovima ili obrnutim normalama; ne radi za otvorene povrsi.
VoxelizeStats voxelizeMesh(const TriMesh& mesh, Grid3D& grid, const MeshObstacle& cfg);
