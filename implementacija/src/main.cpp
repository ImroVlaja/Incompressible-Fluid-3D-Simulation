#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "Probe.h"
#include "BenchCsv.h"
#include "FieldDump.h"
#include "FluidSolver.h"
#include "Mesh.h"
#include "Parallel.h"
#include "RunInfo.h"
#include "SimConfig.h"
#include "VTKExporter.h"

namespace {

    using Clock = std::chrono::steady_clock;

    // Skripta bench/run_benchmarks.py razlikuje "implementacija ne postoji" (preskoci) od greske.
    constexpr int kExitOk = 0;
    constexpr int kExitError = 1;
    constexpr int kExitInvalidValues = 2;
    constexpr int kExitImplMissing = 3;

    const std::vector<std::string> kKnownImpls = { "serial", "omp", "gpu" };
    // "omp" postoji kad je program preveden sa OpenMP-om (CMake FLUID_WITH_OPENMP, podrazumijevano ON).
    const std::vector<std::string> kBuiltImpls =
        openmpAvailable() ? std::vector<std::string>{ "serial", "omp" } : std::vector<std::string>{ "serial" };

    struct Options {
        std::string impl = "serial";
        std::string scenario;
        int         n = -1;
        int         steps = -1;
        int         jacobiIters = -1;
        std::string threads, schedule, workGroup;
        int         warmupSteps = 0;
        int         repetition = 0;
        std::string csvPath;
        std::set<int> dumpSteps;
        std::string dumpDir = "dumps";
        std::string tag;
        bool        viz = false;
        std::vector<std::pair<std::string, std::string>> vizOverrides;
        bool        tol = false;
        bool        info = false;
        bool        listImpl = false;
        std::string probePath;          // --probe: t,u,v,w u tacki sonde u svakom koraku
        bool        probeAtGiven = false;
        double      probeX = 0.0, probeY = 0.0, probeZ = 0.0;

        // Prepreka zadana trouglastom mrezom (izvan specifikacije; zamjenjuje kuglu u scenariju).
        // --mesh zamjenjuje mrezu scenarija; --mesh-* opcije se pamte kao izmjene i primjenjuju
        // na mrezu scenarija (S6-S9) ili na mrezu zadanu sa --mesh.
        std::string  meshPath;
        std::vector<std::function<void(MeshObstacle&)>> meshEdits;
        bool         meshGiven = false;         // --mesh
        bool         meshOptionsGiven = false;  // bilo koja --mesh-* opcija

        // Crno-crveni Gauss-Seidel/SOR umjesto Jacobija (izvan specifikacije; nije za mjerenja).
        bool         redBlack = false;
        float        omega = 1.0f;
        bool         omegaGiven = false;

        // Bilo koja --export-* opcija ukljucuje izvoz (exportImplied), osim ako je izricito zadano --export off.
        int             exportSwitch = -1;  // -1 = nije zadano, 0 = off, 1 = on
        bool            exportImplied = false;
        int             every = 10;
        bool            everyGiven = false;
        bool            fieldsGiven = false;
        std::string     dir = "output";
        VtiWriteOptions vti;
        bool            ascii = false;
        bool            compress = VTKExporter::zlibAvailable();
        bool            exportOn() const { return exportSwitch == 1 || (exportSwitch == -1 && exportImplied); }
    };

    bool startsWith(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

    bool toInt(const std::string& s, int& out) {
        char* end = nullptr;
        const long v = std::strtol(s.c_str(), &end, 10);
        if (s.empty() || *end != '\0') return false;
        out = static_cast<int>(v);
        return true;
    }

    bool contains(const std::vector<std::string>& list, const std::string& x) {
        return std::find(list.begin(), list.end(), x) != list.end();
    }

    std::string joined(const std::vector<std::string>& list) {
        std::string s;
        for (const auto& x : list) s += (s.empty() ? "" : ", ") + x;
        return s;
    }

    bool parseWorkGroup(const std::string& s) {
        const std::size_t a = s.find('x');
        const std::size_t b = a == std::string::npos ? a : s.find('x', a + 1);
        if (b == std::string::npos) return false;
        int x = 0, y = 0, z = 0;
        return toInt(s.substr(0, a), x) && toInt(s.substr(a + 1, b - a - 1), y) && toInt(s.substr(b + 1), z) &&
            x > 0 && y > 0 && z > 0;
    }

    bool parseStepList(const std::string& s, std::set<int>& out) {
        std::size_t start = 0;
        while (start <= s.size()) {
            std::size_t end = s.find(',', start);
            if (end == std::string::npos) end = s.size();
            int step = 0;
            if (!toInt(s.substr(start, end - start), step) || step < 0) return false;
            out.insert(step);
            start = end + 1;
        }
        return !out.empty();
    }

    // "x,y,z" -> tri broja
    bool parseTriple(const std::string& s, double& a, double& b, double& c) {
        const std::size_t p = s.find(',');
        const std::size_t q = p == std::string::npos ? p : s.find(',', p + 1);
        if (q == std::string::npos) return false;
        char* end = nullptr;
        const std::string sa = s.substr(0, p), sb = s.substr(p + 1, q - p - 1), sc = s.substr(q + 1);
        a = std::strtod(sa.c_str(), &end); if (sa.empty() || *end) return false;
        b = std::strtod(sb.c_str(), &end); if (sb.empty() || *end) return false;
        c = std::strtod(sc.c_str(), &end); if (sc.empty() || *end) return false;
        return true;
    }

    bool toDouble(const std::string& s, double& out) {
        char* end = nullptr;
        out = std::strtod(s.c_str(), &end);
        return !s.empty() && *end == '\0';
    }

    void printUsage() {
        std::fprintf(stderr,
            "Upotreba: fluid_serial [S0..S18] [N] [broj_koraka] [opcije]\n"
            "Scenariji: S0-S4 iz specifikacije; samo za vizualizaciju (rade kao uz --viz):\n"
            "  S5 kap tinte u vodi | S6 dvije prepreke (models/baffles.stl) | S9 hodnik i soba (models/soba)\n"
            "  S7 logorska vatra na vjetru (models/logorska_vatra) | S8 ista vatra tinja: gust, nizak dim\n"
            "  S10 zmaj izdise dim kroz usta (models/zmaj.stl) | S11 cajnik, para iz sipke (models/cajnik.stl)\n"
            "  S12 animirani zmaj, izvor prati usta (models/fatalis_anim, tools/prepare_fatalis.py)\n"
            "  S13 aerotunel: stub u struji zraka, Karmanova vrtlozna staza (uz --probe: Strouhalov broj)\n"
            "  S14 crtanje dimom (prazna kutija; dim se dodaje misem u fluid_app, tipka D)\n"
            "  S15 vulkan: tih dim, pa erupcija i urusavanje oblaka pepela | S16 svijece: pale se jedna po jedna,\n"
            "      vjetar ih ugasi | S17 zmaj (S12) napada dvorac, dvorac se zapali | S18 krv kroz arteriju sa\n"
            "      suzenjem (stenoza), pulsni tok, bez dima\n"
            "Simulacija i mjerenje:\n"
            "  --impl serial|omp|gpu         implementacija (ugradjeno: %s)\n"
            "  --scenario S0..S18 --N N  --steps K   isto sto i pozicioni argumenti\n"
            "  --K iteracije                 broj Jacobijevih iteracija (podrazumijevano 80)\n"
            "  --threads T                   broj niti (samo omp; podrazumijevano sve logicke jezgre)\n"
            "  --schedule static|dynamic     raspored petlji (samo omp; podrazumijevano static)\n"
            "  --wg AxBxC                    radna grupa, npr. 8x8x4 (samo gpu)\n"
            "  --warmup K                    K koraka zagrijavanja prije mjerenja (pa reset na pocetno stanje)\n"
            "  --out fajl.csv                dodaj red sa mjerenjem na kraj CSV-a (nikad ne prepisuje)\n"
            "  --rep R  --tag TEKST          broj ponavljanja i oznaka za CSV\n"
            "  --dump 1,10,200               snimi sirova polja poslije tih koraka (E1)\n"
            "  --dump-dir PUTANJA            folder za dump (podrazumijevano dumps)\n"
            "  --tol                         pritisak do relativnog reziduala 1e-3 umjesto K iteracija\n"
            "  --no-simd                     bez rucnih AVX2 jezgara (poredjenje serial prema serial+SIMD, E7)\n"
            "  --viz                         podesavanja samo za vizualizaciju (ne za mjerenja); 800 koraka ako --steps nije zadan\n"
            "  --set kljuc=vrijednost        uz --viz: promijeni parametar izgleda (npr. vorticityEps=8, sigma=0.05)\n"
            "Prepreka zadana mrezom (zamjenjuje kuglu; radi uz bilo koji scenarij):\n"
            "  --mesh FAJL|builtin:IME       .stl (binarni/ASCII), .obj ili sphere|box|cylinder|cone|tree\n"
            "                                (S6-S9 vec imaju svoj mesh; --mesh ga zamjenjuje, a --mesh-* opcije ga podesavaju)\n"
            "  --mesh-pos x,y,z              centar ogradjujuceg kvadra mreze [m] (podrazumijevano 0.5,0.5,0.5)\n"
            "  --mesh-size S                 najveca dimenzija mreze [m] (podrazumijevano 0.3)\n"
            "  --mesh-rotz STEPENI           rotacija oko ose z (podrazumijevano 0)\n"
            "  --mesh-up y|z                 osa 'gore' u modelu (podrazumijevano z)\n"
            "  --mesh-mode fraction|voxel    djelimicne stranice (podrazumijevano) ili obicna maska celija\n"
            "  --mesh-samples S              uzoraka po celiji po osi za udjele, neparan (podrazumijevano 3)\n"
            "Rjesavac pritiska:\n"
            "  --solver jacobi|rb            Jacobi (v1.1, spec. 2.7, podrazumijevano) ili crveno-crni Gauss-Seidel/SOR (v2)\n"
            "  --omega W                     faktor relaksacije za rb u [1, 2), npr. 1.7 (podrazumijevano 1.7); --K tada\n"
            "                                znaci broj rb iteracija (30 rb ~ 80 Jacobijevih)\n"
            "  --info                        ispisi podatke o masini i buildu i izadji\n"
            "  --list-impl                   ispisi ugradjene implementacije i izadji\n"
            "Izvoz za ParaView:\n"
            "  --export on|off               izvoz (podrazumijevano off)\n"
            "  --export-format vti|vti-ascii binarni (podrazumijevano) ili stari ASCII .vti\n"
            "  --export-compress zlib|none   kompresija binarnog .vti (podrazumijevano %s)\n"
            "  --export-level 1..9           nivo zlib kompresije (podrazumijevano 1)\n"
            "  --export-every N              svaki N-ti korak (podrazumijevano 10; uz --viz 5, S5: 4)\n"
            "  --export-fields c,velocity,solid,theta  izbor polja (podrazumijevano c,velocity,solid;\n"
            "                                uz --viz samo c, theta u S3 i solid u S2)\n"
            "  --export-dir PUTANJA          folder (podrazumijevano output)\n"
            "  tol | vtk | every=K | dir=PUTANJA   (stari oblik opcija)\n"
            "Primjeri:\n"
            "  fluid_serial S2 64 200 --export on --export-every 5 --export-fields c,solid\n"
            "  fluid_serial --impl serial --scenario S1 --N 64 --steps 200 --warmup 10 --out rezultati.csv\n"
            "  fluid_serial S7 64 --impl omp --export on --export-dir output/kamp --set tunnelSpeed=0.6 --set windGust=0\n",
            joined(kBuiltImpls).c_str(), VTKExporter::zlibAvailable() ? "zlib" : "none (zlib nije ugradjen)");
    }

    // Vraca 0 = ok, 1 = greska, 2 = --help.
    int parseArgs(int argc, char** argv, std::vector<std::string>& positional, Options& o) {
        for (int i = 1; i < argc; ++i) {
            std::string a = argv[i];
            if (a == "-h" || a == "--help") return 2;
            if (a == "--viz") { o.viz = true; continue; }
            if (a == "--tol") { o.tol = true; continue; }
            if (a == "--no-simd") { setSimdKernels(false); continue; }
            if (a == "--info") { o.info = true; continue; }
            if (a == "--list-impl") { o.listImpl = true; continue; }
            if (startsWith(a, "--")) {
                std::string key = a, val;
                const std::size_t eq = a.find('=');
                if (eq != std::string::npos) {
                    key = a.substr(0, eq);
                    val = a.substr(eq + 1);
                }
                else if (i + 1 < argc) {
                    val = argv[++i];
                }
                else {
                    std::fprintf(stderr, "Opcija %s trazi vrijednost\n", a.c_str());
                    return 1;
                }
                if (startsWith(key, "--export-")) o.exportImplied = true;

                if (key == "--impl") {
                    if (!contains(kKnownImpls, val)) {
                        std::fprintf(stderr, "--impl: %s (poznate: %s)\n", val.c_str(), joined(kKnownImpls).c_str());
                        return 1;
                    }
                    o.impl = val;
                }
                else if (key == "--scenario") {
                    o.scenario = val;
                }
                else if (key == "--N") {
                    if (!toInt(val, o.n) || o.n < 2) { std::fprintf(stderr, "--N: cijeli broj >= 2\n"); return 1; }
                }
                else if (key == "--steps") {
                    if (!toInt(val, o.steps) || o.steps < 0) { std::fprintf(stderr, "--steps: cijeli broj >= 0\n"); return 1; }
                }
                else if (key == "--K") {
                    if (!toInt(val, o.jacobiIters) || o.jacobiIters < 1) { std::fprintf(stderr, "--K: cijeli broj >= 1\n"); return 1; }
                }
                else if (key == "--threads") {
                    int t = 0;
                    if (!toInt(val, t) || t < 1) { std::fprintf(stderr, "--threads: cijeli broj >= 1\n"); return 1; }
                    o.threads = val;
                }
                else if (key == "--schedule") {
                    if (val != "static" && val != "dynamic") { std::fprintf(stderr, "--schedule: static ili dynamic\n"); return 1; }
                    o.schedule = val;
                }
                else if (key == "--wg") {
                    if (!parseWorkGroup(val)) { std::fprintf(stderr, "--wg: oblik AxBxC, npr. 8x8x4\n"); return 1; }
                    o.workGroup = val;
                }
                else if (key == "--warmup") {
                    if (!toInt(val, o.warmupSteps) || o.warmupSteps < 0) { std::fprintf(stderr, "--warmup: cijeli broj >= 0\n"); return 1; }
                }
                else if (key == "--rep") {
                    if (!toInt(val, o.repetition) || o.repetition < 0) { std::fprintf(stderr, "--rep: cijeli broj >= 0\n"); return 1; }
                }
                else if (key == "--out") {
                    if (val.empty()) { std::fprintf(stderr, "--out: prazna putanja\n"); return 1; }
                    o.csvPath = val;
                }
                else if (key == "--dump") {
                    if (!parseStepList(val, o.dumpSteps)) { std::fprintf(stderr, "--dump: lista koraka, npr. 1,10,200\n"); return 1; }
                }
                else if (key == "--probe") {
                    if (val.empty()) { std::fprintf(stderr, "--probe: prazna putanja\n"); return 1; }
                    o.probePath = val;
                }
                else if (key == "--probe-at") {
                    if (!parseTriple(val, o.probeX, o.probeY, o.probeZ)) { std::fprintf(stderr, "--probe-at: oblik x,y,z\n"); return 1; }
                    o.probeAtGiven = true;
                }
                else if (key == "--dump-dir") {
                    if (val.empty()) { std::fprintf(stderr, "--dump-dir: prazna putanja\n"); return 1; }
                    o.dumpDir = val;
                }
                else if (key == "--tag") {
                    o.tag = val;
                }
                else if (key == "--set") {
                    const std::size_t sep = val.find('=');
                    if (sep == std::string::npos || sep == 0) { std::fprintf(stderr, "--set: oblik kljuc=vrijednost\n"); return 1; }
                    o.vizOverrides.emplace_back(val.substr(0, sep), val.substr(sep + 1));
                }
                else if (key == "--solver") {
                    if (val == "rb" || val == "redblack") o.redBlack = true;
                    else if (val == "jacobi") o.redBlack = false;
                    else { std::fprintf(stderr, "--solver: jacobi ili rb\n"); return 1; }
                }
                else if (key == "--omega") {
                    double w = 0.0;
                    if (!toDouble(val, w) || w < 1.0 || w >= 2.0) { std::fprintf(stderr, "--omega: broj u [1, 2)\n"); return 1; }
                    o.omega = static_cast<float>(w);
                    o.omegaGiven = true;
                }
                else if (key == "--mesh") {
                    if (val.empty()) { std::fprintf(stderr, "--mesh: prazna putanja\n"); return 1; }
                    o.meshPath = val;
                    o.meshGiven = true;
                }
                else if (key == "--mesh-pos") {
                    double px = 0.0, py = 0.0, pz = 0.0;
                    if (!parseTriple(val, px, py, pz)) { std::fprintf(stderr, "--mesh-pos: oblik x,y,z\n"); return 1; }
                    o.meshEdits.push_back([=](MeshObstacle& m) { m.cx = px; m.cy = py; m.cz = pz; });
                    o.meshOptionsGiven = true;
                }
                else if (key == "--mesh-size") {
                    double s = 0.0;
                    if (!toDouble(val, s) || s <= 0.0 || s > 1.0) { std::fprintf(stderr, "--mesh-size: broj u (0, 1]\n"); return 1; }
                    o.meshEdits.push_back([=](MeshObstacle& m) { m.size = s; });
                    o.meshOptionsGiven = true;
                }
                else if (key == "--mesh-rotz") {
                    double r = 0.0;
                    if (!toDouble(val, r)) { std::fprintf(stderr, "--mesh-rotz: ugao u stepenima\n"); return 1; }
                    o.meshEdits.push_back([=](MeshObstacle& m) { m.rotZDeg = r; });
                    o.meshOptionsGiven = true;
                }
                else if (key == "--mesh-up") {
                    bool yUp = false;
                    if (val == "y") yUp = true;
                    else if (val == "z") yUp = false;
                    else { std::fprintf(stderr, "--mesh-up: y ili z\n"); return 1; }
                    o.meshEdits.push_back([=](MeshObstacle& m) { m.yUp = yUp; });
                    o.meshOptionsGiven = true;
                }
                else if (key == "--mesh-mode") {
                    MeshMode md = MeshMode::Fraction;
                    if (val == "fraction") md = MeshMode::Fraction;
                    else if (val == "voxel") md = MeshMode::Voxel;
                    else { std::fprintf(stderr, "--mesh-mode: fraction ili voxel\n"); return 1; }
                    o.meshEdits.push_back([=](MeshObstacle& m) { m.mode = md; });
                    o.meshOptionsGiven = true;
                }
                else if (key == "--mesh-samples") {
                    int sm = 0;
                    if (!toInt(val, sm) || sm < 1 || sm > 9) { std::fprintf(stderr, "--mesh-samples: 1..9\n"); return 1; }
                    o.meshEdits.push_back([=](MeshObstacle& m) { m.samples = sm; });
                    o.meshOptionsGiven = true;
                }
                else if (key == "--export") {
                    if (val == "on" || val == "1") o.exportSwitch = 1;
                    else if (val == "off" || val == "0") o.exportSwitch = 0;
                    else { std::fprintf(stderr, "--export: ocekuje on ili off\n"); return 1; }
                }
                else if (key == "--export-format") {
                    if (val == "vti") o.ascii = false;
                    else if (val == "vti-ascii" || val == "ascii") o.ascii = true;
                    else { std::fprintf(stderr, "--export-format: vti ili vti-ascii\n"); return 1; }
                }
                else if (key == "--export-compress") {
                    if (val == "zlib") {
                        if (!VTKExporter::zlibAvailable()) {
                            std::fprintf(stderr, "zlib nije ugradjen (CMake: -DFLUID_WITH_ZLIB=ON)\n");
                            return 1;
                        }
                        o.compress = true;
                    }
                    else if (val == "none") o.compress = false;
                    else { std::fprintf(stderr, "--export-compress: zlib ili none\n"); return 1; }
                }
                else if (key == "--export-level") {
                    if (!toInt(val, o.vti.zlibLevel) || o.vti.zlibLevel < 1 || o.vti.zlibLevel > 9) {
                        std::fprintf(stderr, "--export-level: 1..9\n");
                        return 1;
                    }
                }
                else if (key == "--export-every") {
                    if (!toInt(val, o.every) || o.every < 1) { std::fprintf(stderr, "--export-every: N >= 1\n"); return 1; }
                    o.everyGiven = true;
                }
                else if (key == "--export-fields") {
                    if (!ExportFields::parse(val, o.vti.fields)) {
                        std::fprintf(stderr, "--export-fields: lista od c, velocity, solid, theta (npr. c,solid)\n");
                        return 1;
                    }
                    o.fieldsGiven = true;
                }
                else if (key == "--export-dir") {
                    if (val.empty()) { std::fprintf(stderr, "--export-dir: prazna putanja\n"); return 1; }
                    o.dir = val;
                }
                else {
                    std::fprintf(stderr, "Nepoznata opcija: %s\n", a.c_str());
                    return 1;
                }
            }
            // stari oblik opcija, bez "--"
            else if (a == "tol") o.tol = true;
            else if (a == "vtk") o.exportSwitch = o.exportSwitch == 0 ? 0 : 1;
            else if (startsWith(a, "every=")) {
                if (!toInt(a.substr(6), o.every) || o.every < 1) return 1;
                o.everyGiven = true;
            }
            else if (startsWith(a, "dir=")) {
                o.dir = a.substr(4);
                if (o.dir.empty()) return 1;
            }
            else if (positional.size() < 3) positional.push_back(a);
            else {
                std::fprintf(stderr, "Nepoznata opcija: %s\n", a.c_str());
                return 1;
            }
        }
        o.vti.encoding = o.ascii ? VtkEncoding::Ascii : (o.compress ? VtkEncoding::Zlib : VtkEncoding::Raw);
        return 0;
    }

    // Parametri koji ne vrijede za izabranu implementaciju su greska, da u CSV ne udje
    // npr. "serial, 8 niti" kao da je mjereno sa 8 niti.
    bool checkImplParameters(Options& o) {
        if (o.impl != "omp" && (!o.threads.empty() && o.threads != "1")) {
            std::fprintf(stderr, "--threads vrijedi samo za --impl omp\n");
            return false;
        }
        if (o.impl != "omp" && !o.schedule.empty()) {
            std::fprintf(stderr, "--schedule vrijedi samo za --impl omp\n");
            return false;
        }
        if (o.impl != "gpu" && !o.workGroup.empty()) {
            std::fprintf(stderr, "--wg vrijedi samo za --impl gpu\n");
            return false;
        }
        if (o.impl == "serial") o.threads = "1";
        if (o.impl == "omp") {
            // Upisuje se stvarni broj niti i raspored, da red u CSV-u ne zavisi od OMP_NUM_THREADS/OMP_SCHEDULE.
            if (o.threads.empty()) o.threads = std::to_string(maxThreadCount());
            if (o.schedule.empty()) o.schedule = "static";
            setThreadCount(std::stoi(o.threads));
            setLoopSchedule(o.schedule);
        }
        if (o.threads.empty()) o.threads = "-";
        if (o.schedule.empty()) o.schedule = "-";
        if (o.workGroup.empty()) o.workGroup = "-";
        return true;
    }

    void printInfo() {
        const MachineInfo m = detectMachine();
        const BuildInfo   b = buildInfo();
        std::printf("masina=%s\ncpu=%s\njezgra_fizicka=%d\njezgra_logicka=%d\nram_gb=%.1f\ngpu=%s\nos=%s\n",
            m.hostname.c_str(), m.cpu.c_str(), m.physicalCores, m.logicalCores, m.ramGiB, m.gpu.c_str(), m.os.c_str());
        std::printf("kompajler=%s\nflagovi=%s\nbuild_tip=%s\ngit_commit=%s\ngit_izmijenjeno=%d\nimplementacije=%s\nomp_niti=%d\n",
            b.compiler.c_str(), b.flags.c_str(), b.buildType.c_str(), b.gitCommit.c_str(), b.gitDirty ? 1 : 0,
            joined(kBuiltImpls).c_str(), maxThreadCount());
    }

    const char* encodingName(VtkEncoding e) {
        switch (e) {
        case VtkEncoding::Ascii: return "vti-ascii";
        case VtkEncoding::Raw: return "vti binarni";
        case VtkEncoding::Zlib: return "vti binarni+zlib";
        }
        return "?";
    }

    void printDiagHeader() {
        std::printf("\n%6s %10s %7s %12s %12s %10s %s\n", "korak", "max|u|", "CFL", "max|div u|", "dim [m^3]", "c u [0,1]",
            "NaN/Inf");
    }

    void printDiagRow(const Diagnostics& d) {
        std::printf("%6d %10.4f %7.3f %12.3e %12.4e %10s %zu%s\n", d.step, d.maxSpeed, d.cfl, d.maxDivergence,
            d.smokeTotal, d.smokeInRange ? "da" : "NE", d.invalidCount,
            d.cflAboveLimit ? "   <-- CFL > 3: smanji dt prije mjerenja" : "");
    }

    // Traka od `width` znakova za udio 0..1 (ASCII, radi u svakoj konzoli).
    std::string bar(double fraction, int width = 24) {
        fraction = std::clamp(fraction, 0.0, 1.0);
        const int full = static_cast<int>(fraction * width + 0.5);
        return "[" + std::string(full, '#') + std::string(width - full, '.') + "]";
    }

    std::string humanBytes(double b) {
        char s[32];
        if (b >= 1024.0 * 1024.0 * 1024.0) std::snprintf(s, sizeof s, "%.2f GB", b / (1024.0 * 1024.0 * 1024.0));
        else if (b >= 1024.0 * 1024.0) std::snprintf(s, sizeof s, "%.1f MB", b / (1024.0 * 1024.0));
        else std::snprintf(s, sizeof s, "%.1f kB", b / 1024.0);
        return s;
    }

}  // namespace

int main(int argc, char** argv) {
    const auto wallStart = Clock::now();
    try {
        Options                  opt;
        std::vector<std::string> pos;
        const int                parsed = parseArgs(argc, argv, pos, opt);
        if (parsed == 2) { printUsage(); return kExitOk; }
        if (parsed != 0) { printUsage(); return kExitError; }
        if (opt.listImpl) {
            for (const auto& impl : kBuiltImpls) std::printf("%s\n", impl.c_str());
            return kExitOk;
        }
        if (opt.info) { printInfo(); return kExitOk; }

        if (!contains(kBuiltImpls, opt.impl)) {
            std::fprintf(stderr, "Implementacija '%s' jos nije ugradjena u ovaj program (ugradjeno: %s).\n",
                opt.impl.c_str(), joined(kBuiltImpls).c_str());
            return kExitImplMissing;
        }
        if (!checkImplParameters(opt)) return kExitError;

        int n = 32, steps = 1;
        if ((pos.size() > 1 && !toInt(pos[1], n)) || (pos.size() > 2 && !toInt(pos[2], steps))) {
            printUsage();
            return kExitError;
        }
        const ScenarioId id = parseScenario(!opt.scenario.empty() ? opt.scenario : (pos.empty() ? "S1" : pos[0]));
        if (opt.n > 0) n = opt.n;
        const bool stepsGiven = opt.steps >= 0 || pos.size() > 2;
        if (opt.steps >= 0) steps = opt.steps;
        if (n < 2 || steps < 0) { printUsage(); return kExitError; }

        SimConfig cfg = makeScenario(id, n);

        // Mreza prepreke: scenariji S6-S9 dolaze sa svojom mrezom (cfg.hasMesh), --mesh je zamjenjuje,
        // a --mesh-* opcije podesavaju ono sto je na kraju izabrano.
        if (opt.meshOptionsGiven && !opt.meshGiven && !cfg.hasMesh) {
            std::fprintf(stderr, "--mesh-* opcije traze --mesh (scenarij %s nema svoju mrezu)\n", cfg.name.c_str());
            return kExitError;
        }
        if (opt.meshGiven || cfg.hasMesh) {
            if (opt.meshGiven) {
                cfg.mesh = MeshObstacle{};          // nova mreza: podrazumijevane vrijednosti
                cfg.mesh.path = opt.meshPath;
            }
            for (const auto& edit : opt.meshEdits) edit(cfg.mesh);
            cfg.hasMesh = true;
            cfg.hasObstacle = false;                // mreza zamjenjuje kuglu (S2)
            const bool builtin = startsWith(cfg.mesh.path, "builtin:");
            if (!builtin && !std::filesystem::exists(cfg.mesh.path)) {
                std::fprintf(stderr,
                    "Greska: mesh '%s' ne postoji (stavi ga u folder models ili zadaj drugi sa --mesh)\n",
                    cfg.mesh.path.c_str());
                return kExitError;
            }
        }
        if (cfg.vizOnly && !opt.viz) {
            opt.viz = true;
            std::printf("Scenarij %s postoji samo za vizualizaciju; radi kao uz --viz.\n", cfg.name.c_str());
        }
        if (!opt.vizOverrides.empty() && !opt.viz) {
            std::fprintf(stderr, "--set mijenja scenarij, pa je dozvoljen samo uz --viz\n");
            return kExitError;
        }
        if (opt.tol) cfg.pressureToTolerance = true;
        if (opt.jacobiIters > 0) cfg.jacobiIters = opt.jacobiIters;
        if (opt.omegaGiven && !opt.redBlack) {
            std::fprintf(stderr, "--omega vrijedi samo uz --solver rb\n");
            return kExitError;
        }
        if (opt.redBlack) {
            cfg.pressureSolver = PressureSolver::RedBlack;
            cfg.sorOmega = opt.omegaGiven ? opt.omega : 1.7f;
        }
        if (opt.viz) {
            applyVizSettings(cfg);
            for (const auto& [key, value] : opt.vizOverrides) {
                std::string err;
                if (!setConfigValue(cfg, key, value, err)) { std::fprintf(stderr, "--set %s\n", err.c_str()); return kExitError; }
            }
            if (!stepsGiven) steps = cfg.steps;
            // Za prikaz dima ParaView treba samo c (i theta u S3, prepreku u S2); brzina bi
            // utrostrucila velicinu fajlova, a gusci frameovi daju glatku animaciju.
            if (!opt.everyGiven) opt.every = cfg.exportEvery;
            if (!opt.fieldsGiven) {
                opt.vti.fields.c = true;
                opt.vti.fields.velocity = false;
                opt.vti.fields.solid = cfg.hasObstacle;
                opt.vti.fields.theta = cfg.useTemperature;
            }
        }
        for (int s : opt.dumpSteps)
            if (s > steps) { std::fprintf(stderr, "--dump: korak %d je veci od broja koraka %d\n", s, steps); return kExitError; }
        FluidSolver solver(cfg);
        solver.setOpenMP(opt.impl == "omp");

        std::printf("FluidSim3D - implementacija: %s%s", opt.impl.c_str(), opt.viz ? " (--viz)" : "");
        if (opt.impl == "omp") std::printf(" | niti: %s | raspored: %s", opt.threads.c_str(), opt.schedule.c_str());
        std::printf("\nSIMD: %s%s\n", simdMode(), avx2KernelsBuilt() && !simdKernels() ? " | AVX2 jezgra iskljucena (--no-simd)" : "");
        std::printf("Scenarij %s | N = %d (h = %.5f m) | dt = %.4f s | rho = %.1f kg/m^3 | K = %d\n", cfg.name.c_str(), n,
            solver.grid().h(), cfg.dt, cfg.rho, cfg.jacobiIters);
        if (cfg.pressureSolver == PressureSolver::RedBlack)
            std::printf("Pritisak: crveno-crni SOR (v2, omega = %.2f), %d iteracija\n", cfg.sorOmega, cfg.jacobiIters);
        else
            std::printf("Pritisak: Jacobi (v1.1), %d iteracija\n", cfg.jacobiIters);
        std::printf("Celije izvora: %zu | cvrste celije: %zu od %zu\n", solver.sourceCellCount(),
            solver.grid().solidCount(), solver.grid().cellCount());
        if (cfg.hasMesh) {
            const TriMesh& m = solver.obstacleMesh();
            const VoxelizeStats& ms = solver.meshStats();
            const MeshBounds     b = m.bounds();
            std::printf("Mreza: %s | %zu trouglova | %s (%d uzorka/celiji) | kutija [%.3f %.3f %.3f] - [%.3f %.3f %.3f]\n",
                cfg.mesh.path.c_str(), m.t.size(),
                cfg.mesh.mode == MeshMode::Fraction ? "djelimicne stranice" : "voxel", cfg.mesh.mode == MeshMode::Fraction ? cfg.mesh.samples : 1,
                b.lo.x, b.lo.y, b.lo.z, b.hi.x, b.hi.y, b.hi.z);
            std::printf("       zapremina mreze %.5f m^3 | uzorkovano %.5f m^3 | cvrste celije %zu | presjecene celije %zu\n",
                ms.meshVolume, ms.gridVolume, ms.solidCells, ms.cutCells);
            const std::size_t openEdges = m.openEdgeCount();
            if (openEdges > 0 || ms.unbalancedColumns > 0)
                std::printf("       UPOZORENJE: mreza nije zatvorena (%zu otvorenih ivica, %zu zraka bez izlaza); unutrasnjost moze biti pogresna\n",
                    openEdges, ms.unbalancedColumns);
            if (b.lo.x < 0.0 || b.lo.y < 0.0 || b.lo.z < 0.0 || b.hi.x > 1.0 || b.hi.y > 1.0 || b.hi.z > 1.0)
                std::printf("       UPOZORENJE: mreza izlazi iz kutije [0,1]^3 (smanji --mesh-size ili pomjeri --mesh-pos)\n");
        }
        if (opt.exportOn())
            std::printf("Izvoz: %s%s | svaki %d. korak | polja %s | %s\n", encodingName(opt.vti.encoding),
                opt.vti.encoding == VtkEncoding::Zlib ? (" (nivo " + std::to_string(opt.vti.zlibLevel) + ")").c_str() : "",
                opt.every, opt.vti.fields.str().c_str(), opt.dir.c_str());
        else
            std::printf("Izvoz: iskljucen (--export on za ParaView)\n");

        // Zagrijavanje (kes, frekvencija procesora, prve alokacije) pa povratak na pocetno stanje,
        // da mjereni dio uvijek krene iz istog stanja kao bez zagrijavanja.
        if (opt.warmupSteps > 0) {
            for (int s = 0; s < opt.warmupSteps; ++s) solver.step();
            solver.reset();
            std::printf("Zagrijavanje: %d koraka (nije u mjerenju)\n", opt.warmupSteps);
        }

        std::unique_ptr<VtiSeriesWriter> series;
        if (opt.exportOn()) {
            series = std::make_unique<VtiSeriesWriter>(opt.dir, cfg.name, n, opt.vti);
            if (!series->open()) {
                std::fprintf(stderr, "Greska: ne mogu napraviti folder %s\n", opt.dir.c_str());
                return kExitError;
            }
        }
        // Mreza se izvozi jednom (ne mijenja se u vremenu), vec postavljena u koordinate simulacije.
        if (series && !solver.obstacleMesh().empty()) {   // mreza ili kugla (S2)
            const std::string stlPath = (std::filesystem::path(opt.dir) / "obstacle.stl").string();
            if (!writeBinaryStl(solver.obstacleMesh(), stlPath)) {
                std::fprintf(stderr, "Greska: ne mogu upisati %s\n", stlPath.c_str());
                return kExitError;
            }
            std::printf("Mreza prepreke: %s\n", std::filesystem::absolute(stlPath).string().c_str());
        }
        auto writeFrame = [&]() -> bool {
            const int s = solver.stepCount();
            if (!series->writeFrame(solver.grid(), s, static_cast<double>(s) * cfg.dt)) {
                std::fprintf(stderr, "Greska: ne mogu upisati %s\n",
                    VTKExporter::framePath(opt.dir, cfg.name, n, s).c_str());
                return false;
            }
            return true;
            };
        auto writeDumpIfRequested = [&]() -> bool {
            const int s = solver.stepCount();
            if (opt.dumpSteps.count(s) == 0) return true;
            const std::string path = fieldDumpPath(opt.dumpDir, opt.impl, opt.threads, cfg.name, n, s);
            if (writeFieldDump(path, solver.grid(), s)) return true;
            std::fprintf(stderr, "Greska: ne mogu upisati %s\n", path.c_str());
            return false;
            };

        printDiagHeader();
        Diagnostics d0 = solver.computeDiagnostics();
        printDiagRow(d0);
        if (series && !writeFrame()) return kExitError;
        if (!writeDumpIfRequested()) return kExitError;

        int  printedCount = 0;
        int  lastPrintedStep = 0;
        bool invalid = !d0.ok();
        // Sonda (--probe): brzina u jednoj tacki u svakom koraku.
        std::ofstream       probeFile;
        std::vector<double> probeT, probeV;
        const Vec3 probePoint = opt.probeAtGiven
            ? Vec3{ static_cast<float>(opt.probeX), static_cast<float>(opt.probeY), static_cast<float>(opt.probeZ) }
            : Vec3{ static_cast<float>(cfg.tunnel.probeX), static_cast<float>(cfg.tunnel.probeY),
                    static_cast<float>(cfg.tunnel.probeZ) };
        if (!opt.probePath.empty()) {
            probeFile.open(opt.probePath);
            if (!probeFile) {
                std::fprintf(stderr, "Greska: ne mogu otvoriti %s\n", opt.probePath.c_str());
                return kExitError;
            }
            probeFile << "t,u,v,w\n";
        }
        for (int s = 0; s < steps && !invalid; ++s) {
            solver.step();
            if (probeFile.is_open()) {
                const Vec3   pv = solver.velocityAt(probePoint);
                const double tt = solver.stepCount() * static_cast<double>(cfg.dt);
                char line[96];
                std::snprintf(line, sizeof line, "%.4f,%.6f,%.6f,%.6f\n", tt, pv.x, pv.y, pv.z);
                probeFile << line;
                probeT.push_back(tt);
                probeV.push_back(pv.y);
            }
            if (solver.diagnosticsCount() > printedCount) {
                printedCount = solver.diagnosticsCount();
                printDiagRow(solver.lastDiagnostics());
                lastPrintedStep = solver.lastDiagnostics().step;
                if (!solver.lastDiagnostics().ok()) invalid = true;   // NaN/Inf ili c van [0,1]: dalji koraci nemaju smisla
            }
            if (series && solver.stepCount() % opt.every == 0 && !writeFrame()) return kExitError;
            if (!writeDumpIfRequested()) return kExitError;
        }

        if (probeFile.is_open()) {
            probeFile.close();
            // Prva polovina (najvise 2 s) je prelazni period: vrtlozna staza se tek formira.
            const double tEnd = probeT.empty() ? 0.0 : probeT.back();
            const FrequencyEstimate fe = estimateFrequency(probeT, probeV, std::min(2.0, 0.5 * tEnd));
            std::printf("Sonda (%.3f, %.3f, %.3f) -> %s: frekvencija v = %.3f Hz (%d prolazaka, amplituda %.3f m/s)\n",
                probePoint.x, probePoint.y, probePoint.z, opt.probePath.c_str(), fe.frequency, fe.crossings, fe.amplitude);
            if (cfg.tunnel.enabled && cfg.hasMesh && fe.frequency > 0.0) {
                const double D = cfg.mesh.size, U = cfg.tunnel.speed;
                std::printf("Strouhal: St = f D / U = %.3f * %.3f / %.3f = %.3f (eksperiment za stub: ~0.2)\n",
                    fe.frequency, D, U, fe.frequency * D / U);
            }
        }

        // Zadnji korak ne mora biti visekratnik diagnosticsEvery, pa se stanje na kraju mjeri posebno.
        const Diagnostics fin = solver.computeDiagnostics();
        if (fin.step != lastPrintedStep) printDiagRow(fin);
        if (!fin.ok()) invalid = true;
        if (series && series->lastStep() != solver.stepCount() && !writeFrame()) return kExitError;
        if (series && !series->finish()) {
            std::fprintf(stderr, "Greska: ne mogu upisati %s\n", series->pvdPath().c_str());
            return kExitError;
        }

        const double peakCfl = std::max(solver.peakCfl(), fin.cfl);
        std::printf("\nKoraka: %d | max |div u| = %.3e | %s\n", solver.stepCount(), fin.maxDivergence,
            fin.ok() ? "sve vrijednosti su valjane"
            : "UPOZORENJE: nevazece vrijednosti (NaN/Inf) ili c van [0,1] - simulacija je zaustavljena");
        std::printf("Pritisak: %d iteracija u zadnjem koraku", solver.lastPressureIters());
        if (cfg.pressureToTolerance) std::printf(" | relativni rezidual = %.3e", solver.lastRelativeResidual());
        std::printf("\nNajveci CFL: %.3f\n", peakCfl);

        const PhaseTimes& t = solver.phaseTimes();
        const int         done = solver.stepCount();
        const double      stepSeconds = t.stepTotal();
        std::printf("\nVrijeme po fazama (faze 0-6: %.4f s, %.3f ms po koraku; dijagnostika se ne ubraja):\n",
            stepSeconds, done > 0 ? 1000.0 * stepSeconds / done : 0.0);
        for (std::size_t i = 0; i < kPhaseCount; ++i) {
            const bool   isDiag = i == static_cast<std::size_t>(Phase::Diagnostics);
            const double frac = !isDiag && stepSeconds > 0.0 ? t.seconds[i] / stepSeconds : 0.0;
            if (isDiag)
                std::printf("  %d %-13s %9.4f s\n", static_cast<int>(i), phaseName(static_cast<Phase>(i)), t.seconds[i]);
            else
                std::printf("  %d %-13s %9.4f s  %5.1f %%  %s\n", static_cast<int>(i), phaseName(static_cast<Phase>(i)),
                    t.seconds[i], 100.0 * frac, bar(frac, 20).c_str());
        }

        const double wall = std::chrono::duration<double>(Clock::now() - wallStart).count();
        const double exportS = series ? series->seconds() : 0.0;
        const double other = std::max(0.0, wall - t.total() - exportS);
        std::printf("\n== Sazetak izvrsavanja ===============================================\n");
        std::printf("  Ukupno (wall)   %9.3f s\n", wall);
        std::printf("  Simulacija      %9.3f s  %5.1f %%  %s\n", t.total(), wall > 0 ? 100.0 * t.total() / wall : 0.0,
            bar(wall > 0 ? t.total() / wall : 0.0).c_str());
        std::printf("  Izvoz           %9.3f s  %5.1f %%  %s\n", exportS, wall > 0 ? 100.0 * exportS / wall : 0.0,
            bar(wall > 0 ? exportS / wall : 0.0).c_str());
        std::printf("  Ostalo          %9.3f s  %5.1f %%  %s\n", other, wall > 0 ? 100.0 * other / wall : 0.0,
            bar(wall > 0 ? other / wall : 0.0).c_str());
        std::printf("  Brzina          %9.3f ms/korak | %.2f koraka/s | %.2f Mcelija*korak/s\n",
            done > 0 ? 1000.0 * stepSeconds / done : 0.0, stepSeconds > 0 ? done / stepSeconds : 0.0,
            stepSeconds > 0 ? static_cast<double>(solver.grid().cellCount()) * done / stepSeconds / 1e6 : 0.0);
        if (series) {
            const int    fr = series->frames();
            const double b = static_cast<double>(series->bytes());
            std::printf("  Izvoz           %d frame(ova) + .pvd | %s ukupno, %s/frame | %.1f ms/frame | %.0f MB/s\n", fr,
                humanBytes(b).c_str(), humanBytes(fr > 0 ? b / fr : 0.0).c_str(), fr > 0 ? 1000.0 * exportS / fr : 0.0,
                exportS > 0 ? b / (1024.0 * 1024.0) / exportS : 0.0);
            std::printf("  ParaView        %s\n", std::filesystem::absolute(series->pvdPath()).string().c_str());
        }
        std::printf("======================================================================\n");

        if (!opt.csvPath.empty()) {
            RunRecord r = makeRunRecord(t, done, n);
            r.timestamp = localTimestamp();
            r.machine = detectMachine();
            r.build = buildInfo();
            r.impl = opt.impl;
            r.scenario = cfg.name;
            r.jacobiIters = cfg.pressureToTolerance ? 0 : cfg.jacobiIters;
            r.solver = cfg.pressureSolver == PressureSolver::RedBlack ? "rb" : "jacobi";
            r.omega = cfg.pressureSolver == PressureSolver::RedBlack ? cfg.sorOmega : 0.0;
            r.threads = opt.threads;
            r.schedule = opt.schedule;
            r.workGroup = opt.workGroup;
            r.warmupSteps = opt.warmupSteps;
            r.repetition = opt.repetition;
            r.tag = opt.tag;
            r.viz = opt.viz;
            r.maxCfl = peakCfl;
            r.maxDivergence = fin.maxDivergence;
            r.valid = !invalid;
            std::string err;
            if (!appendCsvRow(opt.csvPath, r, err)) {
                std::fprintf(stderr, "Greska: %s\n", err.c_str());
                return kExitError;
            }
            std::printf("CSV: dodan red u %s\n", opt.csvPath.c_str());
        }
        return invalid ? kExitInvalidValues : kExitOk;
    }
    catch (const std::exception& e) {
        std::fprintf(stderr, "Greska: %s\n", e.what());
        return kExitError;
    }
}