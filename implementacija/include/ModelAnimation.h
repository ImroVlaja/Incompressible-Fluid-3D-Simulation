#pragma once

#include <string>
#include <vector>

#include "Mesh.h"

// Podaci animiranog modela (tools/prepare_fatalis.py): prepreka za svaki uzorak i trag usta.
// Uzorak s vazi za vrijeme simulacije t = s * sampleDt; poslije zadnjeg uzorka model ostaje u zadnjem polozaju.

struct MouthState {
    double x = 0.0, y = 0.0, z = 0.0;      // izvor (izlaz iz usta) [m]
    double dx = 1.0, dy = 0.0, dz = 0.0;   // jedinicni smjer usta
    double open = 0.0;                     // otvorenost usta, 0 (zatvorena) .. 1 (najvise u animaciji)
};

struct ModelAnimation {
    double                  sampleDt = 0.0;   // [s] vrijeme simulacije izmedju dva uzorka
    std::vector<MouthState> mouth;            // jedan red za svaki uzorak
    std::vector<std::string> meshPaths;       // kolizija_NNNN.stl, isti broj kao mouth

    int sampleCount() const { return static_cast<int>(mouth.size()); }
    // Uzorak prepreke za vrijeme t: najblizi (zaokruzeno), ogranicen na [0, sampleCount - 1].
    int sampleAt(double t) const;
    // Usta za vrijeme t: linearna interpolacija izmedju susjednih uzoraka (smjer se ponovo normira).
    MouthState mouthAt(double t) const;
};

// `firstMeshPath` je putanja prvog uzorka (.../kolizija_0000.stl); ostali fajlovi su u istom folderu.
// Baca std::runtime_error ako nesto nedostaje.
ModelAnimation loadModelAnimation(const std::string& firstMeshPath);
