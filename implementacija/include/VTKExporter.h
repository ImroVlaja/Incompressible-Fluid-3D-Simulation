#pragma once

#include <string>

class Grid3D;

// Izvoz polja u VTK ImageData (.vti) za ParaView 

class VTKExporter {
public:
    // vraca false dok nije implementirano
    static bool writeVTI(const Grid3D& grid, const std::string& path);
};
