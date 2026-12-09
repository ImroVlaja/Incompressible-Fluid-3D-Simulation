#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "render/MovieWriter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>

namespace {

void put16(std::FILE* f, unsigned v)
{
    const std::uint8_t b[2] = {static_cast<std::uint8_t>(v & 0xFF), static_cast<std::uint8_t>((v >> 8) & 0xFF)};
    std::fwrite(b, 1, 2, f);
}

void put32(std::FILE* f, std::uint32_t v)
{
    const std::uint8_t b[4] = {static_cast<std::uint8_t>(v), static_cast<std::uint8_t>(v >> 8),
                               static_cast<std::uint8_t>(v >> 16), static_cast<std::uint8_t>(v >> 24)};
    std::fwrite(b, 1, 4, f);
}

void putTag(std::FILE* f, const char* tag) { std::fwrite(tag, 1, 4, f); }

// ---------------------------------------------------------------------------------------------------------------
// Paleta: histogram boja sa 5 bita po kanalu (32768 kutija), pa median cut na 256 kutija (dijeli se kutija sa
// najvise piksela po najduzoj osi). Svaka boja histograma dobije indeks najblize boje palete.
struct Box {
    int lo[3], hi[3];
    std::uint64_t count = 0;
};

constexpr int kBins = 32;
inline int binIndex(int r, int g, int b) { return (r * kBins + g) * kBins + b; }

void shrink(Box& bx, const std::vector<std::uint32_t>& hist)
{
    int lo[3] = {kBins, kBins, kBins}, hi[3] = {-1, -1, -1};
    std::uint64_t cnt = 0;
    for (int r = bx.lo[0]; r <= bx.hi[0]; ++r)
        for (int g = bx.lo[1]; g <= bx.hi[1]; ++g)
            for (int b = bx.lo[2]; b <= bx.hi[2]; ++b) {
                const std::uint32_t c = hist[binIndex(r, g, b)];
                if (!c) continue;
                cnt += c;
                const int v[3] = {r, g, b};
                for (int k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], v[k]); hi[k] = std::max(hi[k], v[k]); }
            }
    bx.count = cnt;
    if (cnt) for (int k = 0; k < 3; ++k) { bx.lo[k] = lo[k]; bx.hi[k] = hi[k]; }
}

void buildPalette(const std::uint8_t* rgb, std::size_t pixels, std::array<std::uint8_t, 768>& pal,
                  std::vector<std::uint8_t>& lut)
{
    std::vector<std::uint32_t> hist(kBins * kBins * kBins, 0);
    for (std::size_t i = 0; i < pixels; ++i)
        ++hist[binIndex(rgb[3 * i] >> 3, rgb[3 * i + 1] >> 3, rgb[3 * i + 2] >> 3)];

    std::vector<Box> boxes;
    Box all{{0, 0, 0}, {kBins - 1, kBins - 1, kBins - 1}, 0};
    shrink(all, hist);
    boxes.push_back(all);
    while (boxes.size() < 256) {
        int best = -1;
        std::uint64_t bestScore = 0;
        for (std::size_t i = 0; i < boxes.size(); ++i) {
            const Box& b = boxes[i];
            const int  ext = std::max({b.hi[0] - b.lo[0], b.hi[1] - b.lo[1], b.hi[2] - b.lo[2]});
            if (ext == 0) continue;
            // Velicina kutije puta broj piksela (koren): i rijetke, ali razlicite boje (vatra) dobiju mjesto.
            const std::uint64_t score = static_cast<std::uint64_t>(ext) * static_cast<std::uint64_t>(std::sqrt(double(b.count)) + 1);
            if (score > bestScore) { bestScore = score; best = static_cast<int>(i); }
        }
        if (best < 0) break;
        Box&      b = boxes[static_cast<std::size_t>(best)];
        int       axis = 0;
        for (int k = 1; k < 3; ++k)
            if (b.hi[k] - b.lo[k] > b.hi[axis] - b.lo[axis]) axis = k;
        // medijana po osi
        std::vector<std::uint64_t> slab(kBins, 0);
        for (int r = b.lo[0]; r <= b.hi[0]; ++r)
            for (int g = b.lo[1]; g <= b.hi[1]; ++g)
                for (int bb = b.lo[2]; bb <= b.hi[2]; ++bb) {
                    const int v[3] = {r, g, bb};
                    slab[v[axis]] += hist[binIndex(r, g, bb)];
                }
        std::uint64_t acc = 0;
        int           cut = b.lo[axis];
        for (int v = b.lo[axis]; v < b.hi[axis]; ++v) {
            acc += slab[v];
            cut = v;
            if (acc * 2 >= b.count) break;
        }
        Box a = b, c = b;
        a.hi[axis] = cut;
        c.lo[axis] = cut + 1;
        shrink(a, hist);
        shrink(c, hist);
        b = a;
        if (c.count) boxes.push_back(c);
        if (!a.count) { b = c; boxes.pop_back(); }
    }

    pal.fill(0);
    std::vector<std::array<int, 3>> colors;
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        const Box& b = boxes[i];
        double s[3] = {0, 0, 0}, n = 0;
        for (int r = b.lo[0]; r <= b.hi[0]; ++r)
            for (int g = b.lo[1]; g <= b.hi[1]; ++g)
                for (int bb = b.lo[2]; bb <= b.hi[2]; ++bb) {
                    const double c = hist[binIndex(r, g, bb)];
                    s[0] += c * (r * 8 + 4); s[1] += c * (g * 8 + 4); s[2] += c * (bb * 8 + 4); n += c;
                }
        std::array<int, 3> col{0, 0, 0};
        if (n > 0) for (int k = 0; k < 3; ++k) col[k] = std::clamp(static_cast<int>(std::lround(s[k] / n)), 0, 255);
        colors.push_back(col);
        for (int k = 0; k < 3; ++k) pal[3 * i + k] = static_cast<std::uint8_t>(col[k]);
    }
    lut.assign(hist.size(), 0);
    for (int r = 0; r < kBins; ++r)
        for (int g = 0; g < kBins; ++g)
            for (int b = 0; b < kBins; ++b) {
                const int bin = binIndex(r, g, b);
                if (!hist[bin]) continue;
                const int cr = r * 8 + 4, cg = g * 8 + 4, cb = b * 8 + 4;
                int bestI = 0, bestD = 1 << 30;
                for (std::size_t i = 0; i < colors.size(); ++i) {
                    const int dr = cr - colors[i][0], dg = cg - colors[i][1], db = cb - colors[i][2];
                    const int d = 2 * dr * dr + 4 * dg * dg + 3 * db * db;
                    if (d < bestD) { bestD = d; bestI = static_cast<int>(i); }
                }
                lut[bin] = static_cast<std::uint8_t>(bestI);
            }
}

// LZW za GIF (najmanja duzina koda 8), kodovi se pakuju od najnizeg bita i pisu u blokove do 255 bajtova.
class LzwOut {
public:
    explicit LzwOut(std::FILE* f) : f_(f) {}
    void code(int c, int bits)
    {
        acc_ |= static_cast<std::uint32_t>(c) << nbits_;
        nbits_ += bits;
        while (nbits_ >= 8) { byte(static_cast<std::uint8_t>(acc_ & 0xFF)); acc_ >>= 8; nbits_ -= 8; }
    }
    void finish()
    {
        if (nbits_ > 0) byte(static_cast<std::uint8_t>(acc_ & 0xFF));
        flush();
        std::fputc(0, f_);   // kraj podataka slike
    }

private:
    void byte(std::uint8_t b) { buf_[len_++] = b; if (len_ == 255) flush(); }
    void flush()
    {
        if (!len_) return;
        std::fputc(len_, f_);
        std::fwrite(buf_, 1, len_, f_);
        len_ = 0;
    }
    std::FILE*    f_;
    std::uint32_t acc_ = 0;
    int           nbits_ = 0;
    std::uint8_t  buf_[255];
    int           len_ = 0;
};

void lzwEncode(std::FILE* f, const std::vector<std::uint8_t>& idx)
{
    constexpr int kMin = 8, kClear = 256, kEnd = 257;
    std::fputc(kMin, f);
    LzwOut out(f);
    // Rjecnik: (prefiks kod, sljedeci bajt) -> kod; tabela sa direktnim indeksom 4096 x 256.
    std::vector<std::int16_t> dict(4096 * 256, -1);
    int bits = kMin + 1, next = kEnd + 1;
    out.code(kClear, bits);
    if (idx.empty()) { out.code(kEnd, bits); out.finish(); return; }
    int cur = idx[0];
    for (std::size_t i = 1; i < idx.size(); ++i) {
        const int k = idx[i];
        const std::int16_t found = dict[static_cast<std::size_t>(cur) * 256 + k];
        if (found >= 0) { cur = found; continue; }
        out.code(cur, bits);
        if (next < 4096) {
            dict[static_cast<std::size_t>(cur) * 256 + k] = static_cast<std::int16_t>(next);
            if (next == (1 << bits) && bits < 12) ++bits;
            ++next;
        } else {
            out.code(kClear, bits);
            std::fill(dict.begin(), dict.end(), static_cast<std::int16_t>(-1));
            bits = kMin + 1;
            next = kEnd + 1;
        }
        cur = k;
    }
    out.code(cur, bits);
    out.code(kEnd, bits);
    out.finish();
}

}  // namespace

// --- GIF -------------------------------------------------------------------------------------------------------
GifWriter::~GifWriter() { close(); }

bool GifWriter::open(const std::string& path, int width, int height, double fps)
{
    close();
    f_ = std::fopen(path.c_str(), "wb");
    if (!f_) return false;
    w_ = width;
    h_ = height;
    delay_ = std::max(2, static_cast<int>(std::lround(100.0 / std::max(1.0, fps))));
    frames_ = 0;
    std::fwrite("GIF89a", 1, 6, f_);
    put16(f_, w_);
    put16(f_, h_);
    std::fputc(0x00, f_);   // bez globalne palete (svaki frame ima svoju)
    std::fputc(0, f_);
    std::fputc(0, f_);
    // NETSCAPE2.0: beskonacna petlja
    const std::uint8_t loop[] = {0x21, 0xFF, 0x0B, 'N', 'E', 'T', 'S', 'C', 'A', 'P', 'E', '2', '.', '0', 0x03, 0x01, 0x00, 0x00, 0x00};
    std::fwrite(loop, 1, sizeof loop, f_);
    return true;
}

bool GifWriter::addFrame(const std::uint8_t* rgb)
{
    if (!f_) return false;
    const std::size_t        n = static_cast<std::size_t>(w_) * h_;
    std::array<std::uint8_t, 768> pal;
    std::vector<std::uint8_t> lut;
    buildPalette(rgb, n, pal, lut);
    idx_.resize(n);
    for (std::size_t i = 0; i < n; ++i)
        idx_[i] = lut[binIndex(rgb[3 * i] >> 3, rgb[3 * i + 1] >> 3, rgb[3 * i + 2] >> 3)];

    const std::uint8_t gce[] = {0x21, 0xF9, 0x04, 0x04, static_cast<std::uint8_t>(delay_ & 0xFF),
                                static_cast<std::uint8_t>(delay_ >> 8), 0x00, 0x00};
    std::fwrite(gce, 1, sizeof gce, f_);
    std::fputc(0x2C, f_);
    put16(f_, 0);
    put16(f_, 0);
    put16(f_, w_);
    put16(f_, h_);
    std::fputc(0x80 | 0x07, f_);   // lokalna paleta, 256 boja
    std::fwrite(pal.data(), 1, pal.size(), f_);
    lzwEncode(f_, idx_);
    ++frames_;
    return std::ferror(f_) == 0;
}

bool GifWriter::close()
{
    if (!f_) return true;
    std::fputc(0x3B, f_);
    const bool ok = std::ferror(f_) == 0;
    std::fclose(f_);
    f_ = nullptr;
    return ok;
}

// --- AVI (Motion-JPEG) -----------------------------------------------------------------------------------------
// RIFF 'AVI ' { LIST 'hdrl' { avih, LIST 'strl' { strh, strf } }, LIST 'movi' { '00dc' ... }, idx1 }.
// Velicine i broj frameova se upisu na kraju (close), kad su poznati.
namespace {
constexpr long kAvihFrames = 48;     // polozaj dwTotalFrames u fajlu
constexpr long kAvihBuffer = 60;     // dwSuggestedBufferSize
constexpr long kStrhLength = 140;    // strh.dwLength
constexpr long kStrhBuffer = 144;    // strh.dwSuggestedBufferSize
}  // namespace

MjpegAviWriter::~MjpegAviWriter() { close(); }

bool MjpegAviWriter::open(const std::string& path, int width, int height, double fps)
{
    close();
    f_ = std::fopen(path.c_str(), "wb");
    if (!f_) return false;
    w_ = width;
    h_ = height;
    fps_ = fps > 0 ? fps : 30.0;
    offsets_.clear();
    sizes_.clear();
    maxSize_ = 0;

    putTag(f_, "RIFF"); put32(f_, 0); putTag(f_, "AVI ");
    putTag(f_, "LIST"); put32(f_, 4 + 8 + 56 + 8 + 4 + 8 + 56 + 8 + 40); putTag(f_, "hdrl");
    putTag(f_, "avih"); put32(f_, 56);
    put32(f_, static_cast<std::uint32_t>(std::lround(1e6 / fps_)));   // mikrosekundi po frameu
    put32(f_, 0);              // max bajtova/s
    put32(f_, 0);              // padding
    put32(f_, 0x10);           // AVIF_HASINDEX
    put32(f_, 0);              // broj frameova (close)
    put32(f_, 0);              // pocetni frameovi
    put32(f_, 1);              // broj tokova
    put32(f_, 0);              // predlozeni bafer (close)
    put32(f_, w_); put32(f_, h_);
    put32(f_, 0); put32(f_, 0); put32(f_, 0); put32(f_, 0);
    putTag(f_, "LIST"); put32(f_, 4 + 8 + 56 + 8 + 40); putTag(f_, "strl");
    putTag(f_, "strh"); put32(f_, 56);
    putTag(f_, "vids"); putTag(f_, "MJPG");
    put32(f_, 0);              // zastavice
    put16(f_, 0); put16(f_, 0);   // prioritet, jezik
    put32(f_, 0);              // pocetni frameovi
    put32(f_, 1000);           // skala
    put32(f_, static_cast<std::uint32_t>(std::lround(fps_ * 1000.0)));   // brzina: fps = brzina / skala
    put32(f_, 0);              // pocetak
    put32(f_, 0);              // duzina (close)
    put32(f_, 0);              // predlozeni bafer (close)
    put32(f_, 0xFFFFFFFFu);    // kvalitet
    put32(f_, 0);              // velicina uzorka
    put16(f_, 0); put16(f_, 0); put16(f_, w_); put16(f_, h_);
    putTag(f_, "strf"); put32(f_, 40);
    put32(f_, 40); put32(f_, w_); put32(f_, h_);
    put16(f_, 1); put16(f_, 24);
    putTag(f_, "MJPG");
    put32(f_, static_cast<std::uint32_t>(w_) * h_ * 3);
    put32(f_, 0); put32(f_, 0); put32(f_, 0); put32(f_, 0);
    putTag(f_, "LIST"); put32(f_, 0);
    moviStart_ = std::ftell(f_);
    putTag(f_, "movi");
    return std::ferror(f_) == 0;
}

bool MjpegAviWriter::addJpeg(const std::uint8_t* data, std::size_t size)
{
    if (!f_) return false;
    const long pos = std::ftell(f_);
    putTag(f_, "00dc");
    put32(f_, static_cast<std::uint32_t>(size));
    std::fwrite(data, 1, size, f_);
    if (size & 1) std::fputc(0, f_);
    offsets_.push_back(static_cast<std::uint32_t>(pos - moviStart_));
    sizes_.push_back(static_cast<std::uint32_t>(size));
    maxSize_ = std::max(maxSize_, static_cast<std::uint32_t>(size));
    return std::ferror(f_) == 0;
}

bool MjpegAviWriter::close()
{
    if (!f_) return true;
    const long moviEnd = std::ftell(f_);
    putTag(f_, "idx1");
    put32(f_, static_cast<std::uint32_t>(16 * sizes_.size()));
    for (std::size_t i = 0; i < sizes_.size(); ++i) {
        putTag(f_, "00dc");
        put32(f_, 0x10);   // AVIIF_KEYFRAME
        put32(f_, offsets_[i]);
        put32(f_, sizes_[i]);
    }
    const long end = std::ftell(f_);
    const std::uint32_t n = static_cast<std::uint32_t>(sizes_.size());
    std::fseek(f_, 4, SEEK_SET); put32(f_, static_cast<std::uint32_t>(end - 8));
    std::fseek(f_, kAvihFrames, SEEK_SET); put32(f_, n);
    std::fseek(f_, kAvihBuffer, SEEK_SET); put32(f_, maxSize_ + 8);
    std::fseek(f_, kStrhLength, SEEK_SET); put32(f_, n);
    std::fseek(f_, kStrhBuffer, SEEK_SET); put32(f_, maxSize_ + 8);
    std::fseek(f_, moviStart_ - 4, SEEK_SET); put32(f_, static_cast<std::uint32_t>(moviEnd - moviStart_));
    const bool ok = std::ferror(f_) == 0;
    std::fclose(f_);
    f_ = nullptr;
    return ok;
}

void downscaleRgb(const std::vector<std::uint8_t>& in, int w, int h, double scale, std::vector<std::uint8_t>& out,
                  int& ow, int& oh)
{
    scale = std::clamp(scale, 0.05, 1.0);
    ow = std::max(1, static_cast<int>(std::lround(w * scale)));
    oh = std::max(1, static_cast<int>(std::lround(h * scale)));
    // GIF koderi i playeri vole parne dimenzije
    ow &= ~1; oh &= ~1;
    ow = std::max(ow, 2); oh = std::max(oh, 2);
    out.assign(static_cast<std::size_t>(ow) * oh * 3, 0);
    for (int y = 0; y < oh; ++y) {
        const int y0 = y * h / oh, y1 = std::max(y0 + 1, (y + 1) * h / oh);
        for (int x = 0; x < ow; ++x) {
            const int x0 = x * w / ow, x1 = std::max(x0 + 1, (x + 1) * w / ow);
            unsigned s[3] = {0, 0, 0}, n = 0;
            for (int yy = y0; yy < y1; ++yy)
                for (int xx = x0; xx < x1; ++xx) {
                    const std::uint8_t* p = &in[(static_cast<std::size_t>(yy) * w + xx) * 3];
                    s[0] += p[0]; s[1] += p[1]; s[2] += p[2]; ++n;
                }
            std::uint8_t* q = &out[(static_cast<std::size_t>(y) * ow + x) * 3];
            for (int k = 0; k < 3; ++k) q[k] = static_cast<std::uint8_t>(s[k] / n);
        }
    }
}

std::string findFfmpeg()
{
    const char* path = std::getenv("PATH");
    if (!path) return {};
    std::string p = path;
#ifdef _WIN32
    const char sep = ';';
    const char* exe = "ffmpeg.exe";
#else
    const char sep = ':';
    const char* exe = "ffmpeg";
#endif
    std::size_t start = 0;
    while (start <= p.size()) {
        const std::size_t end = p.find(sep, start);
        const std::string dir = p.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!dir.empty()) {
            const std::filesystem::path cand = std::filesystem::path(dir) / exe;
            std::error_code ec;
            if (std::filesystem::exists(cand, ec)) return cand.string();
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return {};
}
