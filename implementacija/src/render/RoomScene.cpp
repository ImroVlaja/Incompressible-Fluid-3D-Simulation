#include "render/RoomScene.h"

#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <stdexcept>

// scene.json pise tools/prepare_room.py (json.dump), pa je format poznat: "parts" je niz objekata bez ugnijezdenih
// objekata ({"file": ..., "color": [r, g, b], "texture": "tex_00.jpg" | null, "specular": ..., "opacity": ...}).
// Citaju se svi objekti bez ugnijezdenih zagrada koji imaju kljuc "file"; ostali (camera, door, merged...) nemaju.
std::vector<RoomPart> loadRoomScene(const std::string& dir)
{
    const std::filesystem::path path = std::filesystem::path(dir) / "scene.json";
    std::ifstream in(path);
    if (!in) throw std::runtime_error("nema " + path.string());
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string js = ss.str();

    static const std::regex reFile("\"file\"\\s*:\\s*\"([^\"]+)\"");
    static const std::regex reColor("\"color\"\\s*:\\s*\\[\\s*([-+0-9.eE]+)\\s*,\\s*([-+0-9.eE]+)\\s*,\\s*([-+0-9.eE]+)\\s*\\]");
    static const std::regex reTexture("\"texture\"\\s*:\\s*\"([^\"]+)\"");
    static const std::regex reSpecular("\"specular\"\\s*:\\s*([-+0-9.eE]+)");
    static const std::regex reOpacity("\"opacity\"\\s*:\\s*([-+0-9.eE]+)");

    std::vector<RoomPart> parts;
    std::size_t pos = 0;
    while ((pos = js.find('{', pos)) != std::string::npos) {
        const std::size_t end = js.find('}', pos);
        if (end == std::string::npos) break;
        const std::string obj = js.substr(pos, end - pos + 1);
        ++pos;
        if (obj.find('{', 1) != std::string::npos) continue;   // ima ugnijezden objekat: nije dio sobe
        std::smatch m;
        if (!std::regex_search(obj, m, reFile)) continue;
        RoomPart part;
        part.file = m[1];
        if (std::regex_search(obj, m, reColor))
            for (int i = 0; i < 3; ++i) part.color[i] = std::stod(m[i + 1]);
        if (std::regex_search(obj, m, reTexture)) part.texture = m[1];
        if (std::regex_search(obj, m, reSpecular)) part.specular = std::stod(m[1]);
        if (std::regex_search(obj, m, reOpacity)) part.opacity = std::stod(m[1]);
        parts.push_back(part);
    }
    if (parts.empty()) throw std::runtime_error(path.string() + ": nema dijelova sobe");
    return parts;
}
