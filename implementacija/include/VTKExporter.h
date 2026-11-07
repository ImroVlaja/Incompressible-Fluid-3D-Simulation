#pragma once

#include <cstdint>
#include <string>
#include <vector>

class Grid3D;

// Izvoz polja u VTK ImageData (.vti) za ParaView.
// Zapisuju se (po celijama): c (dim), velocity (brzina usrednjena u centar celije) i solid (maska).
//
// Dva nacina zapisa:
//  - ASCII (writeVTI, stari format): citljiv tekstom, ali spor za pisanje i citanje
//    (ParaView parsira svaki broj) i zaokruzuje float na 6 znacajnih cifara;
//  - binarni "appended raw" (VTKExporter::write): tacni float32 bitovi, opciono zlib kompresija
//    (vtkZLibDataCompressor, isti format koji pise VTK). Citanje je ~100x brze od ASCII.

enum class VtkEncoding { Ascii, Raw, Zlib };

// Koja polja se izvoze (smanjuje velicinu i vrijeme kad npr. brzina nije potrebna za prikaz).
struct ExportFields {
    bool c = true;
    bool velocity = true;
    bool solid = true;

    bool any() const { return c || velocity || solid; }
    // "c,velocity,solid" (bilo koji podskup, bilo kojim redom; "all" = sva). false za nepoznato ime.
    static bool parse(const std::string& list, ExportFields& out);
    std::string str() const;
};

struct VtiWriteOptions {
    VtkEncoding  encoding = VtkEncoding::Raw;
    int          zlibLevel = 1;   // 1 = najbrza kompresija (vidi benchmark u EXPORT.md)
    ExportFields fields;
};

class VTKExporter {
public:
    // Stari ASCII izvoz (sva polja). Ponasanje nepromijenjeno.
    // Vraca false ako se fajl ne moze napraviti ili upisati. NaN/Inf se upisuju kao 0.
    static bool writeVTI(const Grid3D& grid, const std::string& path);

    // Izvoz sa izborom kodiranja i polja. Pomocni baferi su clanovi objekta i ponovo se koriste
    // izmedju frameova (nema alokacije po frameu). Ne pravi foldere (to radi VtiSeriesWriter jednom).
    // NaN/Inf se upisuju kao 0 (isto kao ASCII). Vraca false pri gresci.
    bool write(const Grid3D& grid, const std::string& path, const VtiWriteOptions& opt);
    std::uint64_t lastFileBytes() const { return lastBytes_; }

    // Da li je program preveden sa zlib podrskom (CMake opcija FLUID_WITH_ZLIB).
    static bool zlibAvailable();

    // Putanja slike jednog koraka: <dir>/fluid_<scenarij>_N<n>_<korak 6 cifara>.vti
    // ParaView takve fajlove sam grupise u vremensku seriju.
    static std::string framePath(const std::string& dir, const std::string& scenario, int n, int step);

    // Brzina u centru svake celije: srednja vrijednost dvije stranice po osi.
    // out ima 3 * N^3 vrijednosti, poredak (vx, vy, vz) po celiji, i najbrze (x), pa y, pa z.
    static void cellCenterVelocity(const Grid3D& grid, std::vector<float>& out);

private:
    bool writeAscii(const Grid3D& grid, const std::string& path, const ExportFields& f);
    bool writeBinary(const Grid3D& grid, const std::string& path, const VtiWriteOptions& opt);

    std::vector<float>              velocity_;   // brzina u centrima celija
    std::vector<float>              cleanC_;     // kopija c samo ako ima NaN/Inf
    std::vector<std::vector<std::uint8_t>> packed_;  // kodirani blokovi po nizu (zaglavlje + podaci)
    std::uint64_t                   lastBytes_ = 0;
};

// Serija frameova jednog pokretanja: folder se pravi jednom, na kraju se upisuje .pvd kolekcija
// (fizicko vrijeme svakog frame-a; ParaView je otvara kao jedan vremenski skup), a usput se
// mjeri vrijeme i velicina izvoza.
class VtiSeriesWriter {
public:
    VtiSeriesWriter(std::string dir, std::string scenario, int n, VtiWriteOptions opt);
    ~VtiSeriesWriter() { finish(); }
    VtiSeriesWriter(const VtiSeriesWriter&) = delete;
    VtiSeriesWriter& operator=(const VtiSeriesWriter&) = delete;

    bool open();                                              // napravi folder (jednom)
    bool writeFrame(const Grid3D& grid, int step, double time);
    bool finish();                                            // upisi .pvd (samo prvi put)

    int                frames() const { return static_cast<int>(entries_.size()); }
    std::uint64_t      bytes() const { return bytes_; }
    double             seconds() const { return seconds_; }   // vrijeme pisanja frameova + .pvd
    int                lastStep() const { return entries_.empty() ? -1 : entries_.back().step; }
    const std::string& firstPath() const { return first_; }
    const std::string& lastPath() const { return last_; }
    std::string        pvdPath() const;
    const VtiWriteOptions& options() const { return opt_; }

private:
    struct Entry { int step; double time; std::string file; };
    std::string        dir_, scenario_;
    int                n_;
    VtiWriteOptions    opt_;
    VTKExporter        exporter_;
    std::vector<Entry> entries_;
    std::string        first_, last_;
    std::uint64_t      bytes_ = 0;
    double             seconds_ = 0.0;
    bool               opened_ = false, finished_ = false;
};
