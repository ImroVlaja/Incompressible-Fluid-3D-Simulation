#include "FieldDump.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace {
constexpr char kMagic[8] = {'F', 'L', 'D', 'U', 'M', 'P', '0', '1'};
constexpr std::size_t kNameBytes = 8;
}  // namespace

bool writeFieldDump(const std::string& path, const Grid3D& g, int step) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path p(path);
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);

    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    const std::pair<const char*, const std::vector<float>*> fields[] = {
        {"u", &g.u}, {"v", &g.v}, {"w", &g.w}, {"p", &g.p}, {"c", &g.c}, {"theta", &g.theta},
    };
    const std::int32_t head[3] = {g.n(), step, static_cast<std::int32_t>(std::size(fields))};
    out.write(kMagic, sizeof kMagic);
    out.write(reinterpret_cast<const char*>(head), sizeof head);
    for (const auto& [name, data] : fields) {
        char padded[kNameBytes] = {};
        std::strncpy(padded, name, kNameBytes);
        const std::uint64_t count = data->size();
        out.write(padded, kNameBytes);
        out.write(reinterpret_cast<const char*>(&count), sizeof count);
        out.write(reinterpret_cast<const char*>(data->data()), static_cast<std::streamsize>(count * sizeof(float)));
    }
    return static_cast<bool>(out);
}

bool readFieldDump(const std::string& path, FieldDump& out) {
    std::ifstream in(path, std::ios::binary);
    char magic[sizeof kMagic];
    std::int32_t head[3];
    if (!in.read(magic, sizeof magic) || std::memcmp(magic, kMagic, sizeof kMagic) != 0) return false;
    if (!in.read(reinterpret_cast<char*>(head), sizeof head) || head[2] < 0) return false;
    FieldDump d;
    d.n = head[0];
    d.step = head[1];
    for (int f = 0; f < head[2]; ++f) {
        char name[kNameBytes + 1] = {};
        std::uint64_t count = 0;
        if (!in.read(name, kNameBytes) || !in.read(reinterpret_cast<char*>(&count), sizeof count)) return false;
        std::vector<float> data(static_cast<std::size_t>(count));
        if (!in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(count * sizeof(float))))
            return false;
        d.fields.emplace_back(name, std::move(data));
    }
    out = std::move(d);
    return true;
}

std::string fieldDumpPath(const std::string& dir, const std::string& impl, const std::string& threads,
                          const std::string& scenario, int n, int step) {
    char name[160];
    std::snprintf(name, sizeof name, "dump_%s_t%s_%s_N%d_s%06d.bin", impl.c_str(), threads.c_str(),
                  scenario.c_str(), n, step);
    return (std::filesystem::path(dir) / name).string();
}
