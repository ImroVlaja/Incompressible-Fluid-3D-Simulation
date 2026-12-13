#pragma once
// Obojena soba za prikaz S9 (models/soba/visual/scene.json, pravi je tools/prepare_room.py): spisak dijelova sa bojom,
// teksturom, odsjajem i providnoscu, isto sto cita viz/render_room.py. Bez VTK-a; Viewer od ovoga pravi aktere.

#include <string>
#include <vector>

struct RoomPart {
    std::string file;               // .vtp u folderu sobe
    double      color[3] = {1.0, 1.0, 1.0};
    std::string texture;            // prazno: bez teksture
    double      specular = 0.1;
    double      opacity = 1.0;
};

// dir: folder sa scene.json. Baca std::runtime_error ako fajla nema ili nema nijednog dijela.
std::vector<RoomPart> loadRoomScene(const std::string& dir);
