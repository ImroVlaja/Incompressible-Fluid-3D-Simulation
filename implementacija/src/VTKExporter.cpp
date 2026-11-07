#include "VTKExporter.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

#if FLUID_HAVE_ZLIB
#include <zlib.h>
#endif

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

    bool makeParentDirs(const std::string& path) {
        const std::filesystem::path p(path);
        if (!p.has_parent_path()) return true;
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
        return !ec;
    }

    // Zaglavlje <VTKFile><ImageData><Piece><CellData ...> zajednicko za oba kodiranja.
    std::string imageHeader(const Grid3D& grid, const ExportFields& f, const char* fileAttrs) {
        const int    n = grid.n();
        const double h = static_cast<double>(grid.h());
        char line[320];
        std::string s = "<?xml version=\"1.0\"?>\n";
        std::snprintf(line, sizeof line, "<VTKFile type=\"ImageData\" %s>\n", fileAttrs);
        s += line;
        // N celija po osi = N + 1 tacaka mreze: extent 0..N; razmak izmedju tacaka je h
        std::snprintf(line, sizeof line,
            "  <ImageData WholeExtent=\"0 %d 0 %d 0 %d\" Origin=\"0 0 0\" Spacing=\"%.9g %.9g %.9g\">\n", n, n, n, h,
            h, h);
        s += line;
        std::snprintf(line, sizeof line, "    <Piece Extent=\"0 %d 0 %d 0 %d\">\n", n, n, n);
        s += line;
        s += "      <CellData";
        if (f.c) s += " Scalars=\"c\"";
        if (f.velocity) s += " Vectors=\"velocity\"";
        s += ">\n";
        return s;
    }

    constexpr const char* kImageFooter = "      </CellData>\n    </Piece>\n  </ImageData>\n";

    bool littleEndian() {
        const std::uint16_t one = 1;
        std::uint8_t first;
        std::memcpy(&first, &one, 1);
        return first == 1;
    }

    // Zamijeni NaN/Inf nulom (u mjestu).
    void sanitize(std::vector<float>& v) {
        for (float& x : v)
            if (!std::isfinite(x)) x = 0.0f;
    }

    bool allFinite(const std::vector<float>& v) {
        for (float x : v)
            if (!std::isfinite(x)) return false;
        return true;
    }

    constexpr std::size_t kZlibBlock = 32768;  // isto kao podrazumijevani BlockSize u vtkXMLWriter

}  // namespace

// ---------------------------------------------------------------------------
// ExportFields
// ---------------------------------------------------------------------------

bool ExportFields::parse(const std::string& list, ExportFields& out) {
    ExportFields f;
    f.c = f.velocity = f.solid = false;
    std::size_t start = 0;
    while (start <= list.size()) {
        std::size_t end = list.find(',', start);
        if (end == std::string::npos) end = list.size();
        const std::string item = list.substr(start, end - start);
        if (item == "c") f.c = true;
        else if (item == "velocity" || item == "v") f.velocity = true;
        else if (item == "solid") f.solid = true;
        else if (item == "all") f.c = f.velocity = f.solid = true;
        else return false;
        start = end + 1;
    }
    if (!f.any()) return false;
    out = f;
    return true;
}

std::string ExportFields::str() const {
    std::string s;
    auto add = [&](bool on, const char* name) {
        if (!on) return;
        if (!s.empty()) s += ',';
        s += name;
    };
    add(c, "c");
    add(velocity, "velocity");
    add(solid, "solid");
    return s;
}

// ---------------------------------------------------------------------------
// VTKExporter
// ---------------------------------------------------------------------------

bool VTKExporter::zlibAvailable() {
#if FLUID_HAVE_ZLIB
    return true;
#else
    return false;
#endif
}

void VTKExporter::cellCenterVelocity(const Grid3D& g, std::vector<float>& out) {
    const int n = g.n();
    out.resize(3 * g.cellCount());  // bez ponovne alokacije kad je bafer vec dovoljno velik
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
    if (path.empty() || !makeParentDirs(path)) return false;
    VTKExporter e;
    return e.writeAscii(grid, path, ExportFields{});
}

bool VTKExporter::write(const Grid3D& grid, const std::string& path, const VtiWriteOptions& opt) {
    lastBytes_ = 0;
    if (path.empty() || !opt.fields.any()) return false;
    if (opt.encoding == VtkEncoding::Ascii) return writeAscii(grid, path, opt.fields);
    return writeBinary(grid, path, opt);
}

bool VTKExporter::writeAscii(const Grid3D& grid, const std::string& path, const ExportFields& f) {
    std::FILE* fp = std::fopen(path.c_str(), "w");
    if (!fp) return false;

    bool ok = true;
    {
        TextBuffer out(fp);
        out.text(imageHeader(grid, f, "version=\"0.1\" byte_order=\"LittleEndian\"").c_str());
        if (f.c) writeFloatArray(out, "c", 1, grid.c);
        if (f.velocity) {
            cellCenterVelocity(grid, velocity_);
            writeFloatArray(out, "velocity", 3, velocity_);
        }
        if (f.solid) writeByteArray(out, "solid", grid.solid);
        out.text(kImageFooter);
        out.text("</VTKFile>\n");
        out.flush();
        ok = out.ok();
    }
    if (std::fclose(fp) != 0) ok = false;
    if (ok) {
        std::error_code ec;
        const auto sz = std::filesystem::file_size(path, ec);
        lastBytes_ = ec ? 0 : static_cast<std::uint64_t>(sz);
    }
    return ok;
}

bool VTKExporter::writeBinary(const Grid3D& grid, const std::string& path, const VtiWriteOptions& opt) {
    if (!littleEndian()) return false;  // zaglavlje kaze LittleEndian; mreza na big-endian nije podrzana
#if !FLUID_HAVE_ZLIB
    if (opt.encoding == VtkEncoding::Zlib) return false;
#endif
    const ExportFields& f = opt.fields;

    // --- nizovi za upis (pokazivaci na postojece podatke; kopija samo kad mora) ---------
    struct Array { const char* name; const char* type; int comps; const void* data; std::size_t bytes; };
    Array arrays[3];
    int   count = 0;
    if (f.c) {
        const std::vector<float>* src = &grid.c;
        if (!allFinite(grid.c)) {  // rijedak slucaj: kopija samo tada
            cleanC_ = grid.c;
            sanitize(cleanC_);
            src = &cleanC_;
        }
        arrays[count++] = {"c", "Float32", 1, src->data(), src->size() * sizeof(float)};
    }
    if (f.velocity) {
        cellCenterVelocity(grid, velocity_);
        sanitize(velocity_);
        arrays[count++] = {"velocity", "Float32", 3, velocity_.data(), velocity_.size() * sizeof(float)};
    }
    if (f.solid)  // maska je vec 0/1 (setSolid)
        arrays[count++] = {"solid", "UInt8", 1, grid.solid.data(), grid.solid.size()};

    // --- kompresija (vtkZLibDataCompressor format): [nblok, velBloka, zadnjiBlok, c_1..c_n] + blokovi
    const bool zlib = opt.encoding == VtkEncoding::Zlib;
    if (packed_.size() < 3) packed_.resize(3);
#if FLUID_HAVE_ZLIB
    if (zlib) {
        const int level = opt.zlibLevel < 1 ? 1 : (opt.zlibLevel > 9 ? 9 : opt.zlibLevel);
        for (int a = 0; a < count; ++a) {
            const auto*       src = static_cast<const Bytef*>(arrays[a].data);
            const std::size_t total = arrays[a].bytes;
            const std::size_t nblocks = (total + kZlibBlock - 1) / kZlibBlock;
            const std::size_t headBytes = (3 + nblocks) * sizeof(std::uint64_t);
            std::vector<std::uint8_t>& buf = packed_[a];
            buf.resize(headBytes + nblocks * compressBound(static_cast<uLong>(kZlibBlock)));
            std::vector<std::uint64_t> head(3 + nblocks);
            head[0] = nblocks;
            head[1] = kZlibBlock;
            head[2] = total % kZlibBlock;  // 0 = zadnji blok je pun
            std::size_t pos = headBytes;
            for (std::size_t b = 0; b < nblocks; ++b) {
                const std::size_t len = b + 1 < nblocks || total % kZlibBlock == 0 ? kZlibBlock : total % kZlibBlock;
                uLongf outLen = static_cast<uLongf>(buf.size() - pos);
                if (compress2(buf.data() + pos, &outLen, src + b * kZlibBlock, static_cast<uLong>(len), level) != Z_OK)
                    return false;
                head[3 + b] = outLen;
                pos += outLen;
            }
            std::memcpy(buf.data(), head.data(), headBytes);
            buf.resize(pos);
        }
    }
#endif

    // --- XML zaglavlje sa offsetima u appended dijelu ---------------------------------
    std::string xml = imageHeader(grid, f,
        zlib ? "version=\"1.0\" byte_order=\"LittleEndian\" header_type=\"UInt64\" compressor=\"vtkZLibDataCompressor\""
             : "version=\"1.0\" byte_order=\"LittleEndian\" header_type=\"UInt64\"");
    std::uint64_t offset = 0;
    for (int a = 0; a < count; ++a) {
        char line[200];
        std::snprintf(line, sizeof line,
            "        <DataArray type=\"%s\" Name=\"%s\" NumberOfComponents=\"%d\" format=\"appended\" offset=\"%llu\"/>\n",
            arrays[a].type, arrays[a].name, arrays[a].comps, static_cast<unsigned long long>(offset));
        xml += line;
        offset += zlib ? packed_[a].size() : sizeof(std::uint64_t) + arrays[a].bytes;
    }
    xml += kImageFooter;
    xml += "  <AppendedData encoding=\"raw\">\n   _";

    // --- upis: zaglavlje, pa nizovi direktno iz memorije (bez medjukopije) --------------
    std::FILE* fp = std::fopen(path.c_str(), "wb");
    if (!fp) return false;
    bool ok = std::fwrite(xml.data(), 1, xml.size(), fp) == xml.size();
    for (int a = 0; a < count && ok; ++a) {
        if (zlib) {
            ok = std::fwrite(packed_[a].data(), 1, packed_[a].size(), fp) == packed_[a].size();
        } else {
            const std::uint64_t nbytes = arrays[a].bytes;
            ok = std::fwrite(&nbytes, sizeof nbytes, 1, fp) == 1 &&
                 std::fwrite(arrays[a].data, 1, arrays[a].bytes, fp) == arrays[a].bytes;
        }
    }
    static const char kTail[] = "\n  </AppendedData>\n</VTKFile>\n";
    if (ok) ok = std::fwrite(kTail, 1, sizeof kTail - 1, fp) == sizeof kTail - 1;
    if (std::fclose(fp) != 0) ok = false;
    if (ok) lastBytes_ = xml.size() + offset + (sizeof kTail - 1);
    return ok;
}

// ---------------------------------------------------------------------------
// VtiSeriesWriter
// ---------------------------------------------------------------------------

VtiSeriesWriter::VtiSeriesWriter(std::string dir, std::string scenario, int n, VtiWriteOptions opt)
    : dir_(std::move(dir)), scenario_(std::move(scenario)), n_(n), opt_(opt) {}

std::string VtiSeriesWriter::pvdPath() const {
    char name[96];
    std::snprintf(name, sizeof name, "fluid_%s_N%d.pvd", scenario_.c_str(), n_);
    return (std::filesystem::path(dir_) / name).string();
}

bool VtiSeriesWriter::open() {
    if (opened_) return true;
    if (dir_.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(dir_, ec);
    opened_ = !ec && std::filesystem::is_directory(dir_, ec);
    return opened_;
}

bool VtiSeriesWriter::writeFrame(const Grid3D& grid, int step, double time) {
    if (!open()) return false;
    const auto        t0 = std::chrono::steady_clock::now();
    const std::string path = VTKExporter::framePath(dir_, scenario_, n_, step);
    const bool        ok = exporter_.write(grid, path, opt_);
    seconds_ += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (!ok) return false;
    bytes_ += exporter_.lastFileBytes();
    if (entries_.empty()) first_ = path;
    last_ = path;
    entries_.push_back({step, time, std::filesystem::path(path).filename().string()});
    return true;
}

bool VtiSeriesWriter::finish() {
    if (finished_ || entries_.empty()) return true;
    finished_ = true;
    const auto t0 = std::chrono::steady_clock::now();
    std::string s = "<?xml version=\"1.0\"?>\n"
                    "<VTKFile type=\"Collection\" version=\"0.1\" byte_order=\"LittleEndian\">\n  <Collection>\n";
    for (const Entry& e : entries_) {
        char line[256];
        // %.7g: vrijeme je korak * float dt (float ima ~7 znacajnih cifara); 0.05 umjesto 0.0499999989
        std::snprintf(line, sizeof line, "    <DataSet timestep=\"%.7g\" group=\"\" part=\"0\" file=\"%s\"/>\n", e.time,
            e.file.c_str());
        s += line;
    }
    s += "  </Collection>\n</VTKFile>\n";
    std::FILE* fp = std::fopen(pvdPath().c_str(), "wb");
    bool       ok = fp && std::fwrite(s.data(), 1, s.size(), fp) == s.size();
    if (fp && std::fclose(fp) != 0) ok = false;
    if (ok) bytes_ += s.size();
    seconds_ += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return ok;
}
