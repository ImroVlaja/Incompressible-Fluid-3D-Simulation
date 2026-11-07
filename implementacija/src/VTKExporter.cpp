#include "VTKExporter.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>

#include "Grid3D.h"

namespace {

    // Upisivac teksta sa baferom (fprintf po svakom broju bio bi spor za milione vrijednosti).
    class TextBuffer {
    public:
        explicit TextBuffer(std::FILE* f) : f_(f) { buf_.reserve(kFlushAt + 256); }
        ~TextBuffer() { flush(); }

        void text(const char* s) { buf_ += s; maybeFlush(); }
        void number(float x) {  // %.6g je dovoljno za float; nevazece vrijednosti -> 0
            char tmp[32];
            std::snprintf(tmp, sizeof tmp, "%.6g", std::isfinite(x) ? static_cast<double>(x) : 0.0);
            buf_ += tmp;
        }
        void integer(unsigned v) {
            char tmp[16];
            std::snprintf(tmp, sizeof tmp, "%u", v);
            buf_ += tmp;
        }
        void maybeFlush() { if (buf_.size() >= kFlushAt) flush(); }
        void flush() {
            if (!buf_.empty()) {
                if (std::fwrite(buf_.data(), 1, buf_.size(), f_) != buf_.size()) ok_ = false;
                buf_.clear();
            }
        }
        bool ok() const { return ok_; }

    private:
        static constexpr std::size_t kFlushAt = 1u << 16;
        std::FILE* f_;
        std::string buf_;
        bool        ok_ = true;
    };

    constexpr int kPerLine = 12;  // vrijednosti u jednom redu (citljivost fajla)

    void writeFloatArray(TextBuffer& out, const char* name, int components, const std::vector<float>& data) {
        char head[160];
        std::snprintf(head, sizeof head,
            "        <DataArray type=\"Float32\" Name=\"%s\" NumberOfComponents=\"%d\" format=\"ascii\">\n",
            name, components);
        out.text(head);
        for (std::size_t i = 0; i < data.size(); ++i) {
            out.number(data[i]);
            out.text((i + 1) % kPerLine == 0 || i + 1 == data.size() ? "\n" : " ");
            out.maybeFlush();
        }
        out.text("        </DataArray>\n");
    }

    void writeByteArray(TextBuffer& out, const char* name, const std::vector<std::uint8_t>& data) {
        char head[160];
        std::snprintf(head, sizeof head,
            "        <DataArray type=\"UInt8\" Name=\"%s\" NumberOfComponents=\"1\" format=\"ascii\">\n", name);
        out.text(head);
        for (std::size_t i = 0; i < data.size(); ++i) {
            out.integer(data[i] ? 1u : 0u);
            out.text((i + 1) % (2 * kPerLine) == 0 || i + 1 == data.size() ? "\n" : " ");
            out.maybeFlush();
        }
        out.text("        </DataArray>\n");
    }

}  // namespace

void VTKExporter::cellCenterVelocity(const Grid3D& g, std::vector<float>& out) {
    const int n = g.n();
    out.assign(3 * g.cellCount(), 0.0f);
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t base = 3 * g.idxC(i, j, k);
                out[base + 0] = 0.5f * (g.u[g.idxU(i, j, k)] + g.u[g.idxU(i + 1, j, k)]);
                out[base + 1] = 0.5f * (g.v[g.idxV(i, j, k)] + g.v[g.idxV(i, j + 1, k)]);
                out[base + 2] = 0.5f * (g.w[g.idxW(i, j, k)] + g.w[g.idxW(i, j, k + 1)]);
            }
}

std::string VTKExporter::framePath(const std::string& dir, const std::string& scenario, int n, int step) {
    char name[96];
    std::snprintf(name, sizeof name, "fluid_%s_N%d_%06d.vti", scenario.c_str(), n, step);
    return (std::filesystem::path(dir) / name).string();
}

bool VTKExporter::writeVTI(const Grid3D& grid, const std::string& path) {
    if (path.empty()) return false;

    const std::filesystem::path p(path);
    if (p.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
        if (ec) return false;
    }

    std::FILE* f = std::fopen(path.c_str(), "w");
    if (!f) return false;

    const int n = grid.n();
    std::vector<float> velocity;
    cellCenterVelocity(grid, velocity);

    bool ok = true;
    {
        TextBuffer out(f);
        char line[256];

        out.text("<?xml version=\"1.0\"?>\n");
        out.text("<VTKFile type=\"ImageData\" version=\"0.1\" byte_order=\"LittleEndian\">\n");
        // N celija po osi = N + 1 tacaka mreze: extent 0..N; razmak izmedju tacaka je h
        const double h = static_cast<double>(grid.h());
        std::snprintf(line, sizeof line,
            "  <ImageData WholeExtent=\"0 %d 0 %d 0 %d\" Origin=\"0 0 0\" Spacing=\"%.9g %.9g %.9g\">\n", n, n,
            n, h, h, h);
        out.text(line);
        std::snprintf(line, sizeof line, "    <Piece Extent=\"0 %d 0 %d 0 %d\">\n", n, n, n);
        out.text(line);
        out.text("      <CellData Scalars=\"c\" Vectors=\"velocity\">\n");

        writeFloatArray(out, "c", 1, grid.c);
        writeFloatArray(out, "velocity", 3, velocity);
        writeByteArray(out, "solid", grid.solid);

        out.text("      </CellData>\n");
        out.text("    </Piece>\n");
        out.text("  </ImageData>\n");
        out.text("</VTKFile>\n");
        out.flush();
        ok = out.ok();
    }
    if (std::fclose(f) != 0) ok = false;
    return ok;
}