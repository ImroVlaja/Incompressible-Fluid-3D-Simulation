#pragma once

#include <string>
#include <utility>
#include <vector>

#include "Grid3D.h"

// Sirova polja jednog koraka za poredjenje implementacija (E1).
// Format (little-endian): "FLDUMP01", int32 N, int32 korak, int32 broj polja, pa za svako polje
// ime (8 bajtova, dopunjeno nulama), uint64 broj vrijednosti i float32 vrijednosti u rasporedu
// iz Grid3D. Polja: u, v, w, p, c, theta. Cita ga i analysis/analyze.py.
struct FieldDump {
    int n = 0;
    int step = 0;
    std::vector<std::pair<std::string, std::vector<float>>> fields;
};

bool writeFieldDump(const std::string& path, const Grid3D& grid, int step);
bool readFieldDump(const std::string& path, FieldDump& out);

// <dir>/dump_<impl>_t<niti>_<scenarij>_N<n>_s<korak sa 6 cifara>.bin
std::string fieldDumpPath(const std::string& dir, const std::string& impl, const std::string& threads,
                          const std::string& scenario, int n, int step);
