#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include "BenchCsv.h"
#include "VTKExporter.h"
#include "FieldDump.h"
#include "FluidSolver.h"
#include "RunInfo.h"
#include "SimConfig.h"

namespace {
    namespace fs = std::filesystem;

    struct TempDir {
        fs::path path;
        explicit TempDir(const char* name) : path(fs::temp_directory_path() / name) {
            std::error_code ec;
            fs::remove_all(path, ec);
            fs::create_directories(path);
        }
        ~TempDir() {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    };

    std::string readAll(const fs::path& p) {
        std::ifstream in(p, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    }

    int countLines(const std::string& s) {
        int n = 0;
        for (char ch : s) n += ch == '\n';
        return n;
    }

    // Broj kolona u CSV redu, uz postovanje navodnika.
    int countColumns(const std::string& line) {
        int cols = 1;
        bool inQuotes = false;
        for (char ch : line) {
            if (ch == '"') inQuotes = !inQuotes;
            else if (ch == ',' && !inQuotes) ++cols;
        }
        return cols;
    }

    RunRecord sampleRecord() {
        PhaseTimes t;
        for (std::size_t i = 0; i < kPhaseCount; ++i) t.seconds[i] = 0.01 * static_cast<double>(i + 1);
        RunRecord r = makeRunRecord(t, 10, 32);
        r.timestamp = "2026-11-10T12:00:00";
        r.machine.hostname = "test";
        r.machine.cpu = "CPU, sa zarezom i \"navodnicima\"";
        r.impl = "serial";
        r.scenario = "S1";
        r.threads = "1";
        r.schedule = r.workGroup = "-";
        return r;
    }
}  // namespace

TEST(PhaseTiming, StepTotalExcludesDiagnostics) {
    PhaseTimes t;
    for (std::size_t i = 0; i < kPhaseCount; ++i) t.seconds[i] = 1.0;
    t.seconds[static_cast<std::size_t>(Phase::Diagnostics)] = 100.0;
    EXPECT_DOUBLE_EQ(t.stepTotal(), 7.0);
    EXPECT_DOUBLE_EQ(t.total(), 107.0);
}

// Zagrijavanje pa reset() mora dati isto stanje kao svjez solver, inace mjereno pokretanje
// ne bi racunalo isto sto i pokretanje bez zagrijavanja.
TEST(Warmup, ResetAfterStepsGivesBitIdenticalRun) {
    SimConfig cfg = makeScenario(ScenarioId::S2, 12);
    cfg.useTemperature = true;
    cfg.alpha = 0.3f;
    cfg.beta = 3.0f;
    cfg.coolingK = 0.5f;
    FluidSolver warmed(cfg), fresh(cfg);
    for (int s = 0; s < 7; ++s) warmed.step();
    warmed.reset();
    for (int s = 0; s < 15; ++s) {
        warmed.step();
        fresh.step();
    }
    EXPECT_EQ(warmed.grid().u, fresh.grid().u);
    EXPECT_EQ(warmed.grid().v, fresh.grid().v);
    EXPECT_EQ(warmed.grid().w, fresh.grid().w);
    EXPECT_EQ(warmed.grid().p, fresh.grid().p);
    EXPECT_EQ(warmed.grid().c, fresh.grid().c);
    EXPECT_EQ(warmed.grid().theta, fresh.grid().theta);
}

TEST(VizSettings, OnlyS3CoolingChanges) {
    for (ScenarioId id : {ScenarioId::S0, ScenarioId::S1, ScenarioId::S2, ScenarioId::S4}) {
        SimConfig cfg = makeScenario(id, 16);
        const SimConfig before = cfg;
        applyVizSettings(cfg);
        EXPECT_EQ(cfg.coolingK, before.coolingK);
        EXPECT_EQ(cfg.buoyancyB, before.buoyancyB);
    }
    SimConfig s3 = makeScenario(ScenarioId::S3, 16);
    EXPECT_FLOAT_EQ(s3.coolingK, 0.5f);
    applyVizSettings(s3);
    EXPECT_FLOAT_EQ(s3.coolingK, 2.5f);
}

TEST(BenchCsv, RecordConvertsSecondsToMsPerStep) {
    PhaseTimes t;
    t.seconds[static_cast<std::size_t>(Phase::Pressure)] = 2.0;
    t.seconds[static_cast<std::size_t>(Phase::Advection)] = 1.0;
    t.seconds[static_cast<std::size_t>(Phase::Diagnostics)] = 5.0;
    const RunRecord r = makeRunRecord(t, 100, 10);
    EXPECT_DOUBLE_EQ(r.msPerStep[static_cast<std::size_t>(Phase::Pressure)], 20.0);
    EXPECT_DOUBLE_EQ(r.msPerStep[static_cast<std::size_t>(Phase::Diagnostics)], 50.0);
    EXPECT_DOUBLE_EQ(r.msPerStepTotal, 30.0);
    EXPECT_DOUBLE_EQ(r.mcellsPerSecond, 1000.0 * 100 / 3.0 / 1e6);
}

TEST(BenchCsv, LineHasOneValuePerColumnAndQuotesSpecialCharacters) {
    const RunRecord r = sampleRecord();
    const std::string line = csvLine(r);
    EXPECT_EQ(countColumns(line), static_cast<int>(csvColumns().size()));
    EXPECT_EQ(countColumns(csvHeaderLine()), static_cast<int>(csvColumns().size()));
    EXPECT_NE(line.find("\"CPU, sa zarezom i \"\"navodnicima\"\"\""), std::string::npos);
}

TEST(BenchCsv, AppendWritesHeaderOnceAndNeverOverwrites) {
    TempDir dir("fluid_test_csv");
    const std::string path = (dir.path / "sub" / "r.csv").string();
    std::string err;
    RunRecord r = sampleRecord();
    ASSERT_TRUE(appendCsvRow(path, r, err)) << err;
    r.repetition = 1;
    ASSERT_TRUE(appendCsvRow(path, r, err)) << err;
    const std::string text = readAll(path);
    EXPECT_EQ(countLines(text), 3);
    EXPECT_EQ(text.find(csvHeaderLine()), 0u);
    EXPECT_EQ(text.find(csvHeaderLine(), 1), std::string::npos);
}

TEST(BenchCsv, RefusesFileWithDifferentHeader) {
    TempDir dir("fluid_test_csv_header");
    const fs::path path = dir.path / "stari.csv";
    {
        std::ofstream out(path, std::ios::binary);
        out << "datum,nesto_drugo\n1,2\n";
    }
    const std::string before = readAll(path);
    std::string err;
    EXPECT_FALSE(appendCsvRow(path.string(), sampleRecord(), err));
    EXPECT_FALSE(err.empty());
    EXPECT_EQ(readAll(path), before);
}

TEST(FieldDump, RoundTripIsBitExact) {
    TempDir dir("fluid_test_dump");
    FluidSolver s(makeScenario(ScenarioId::S2, 10));
    for (int i = 0; i < 5; ++i) s.step();
    const std::string path = fieldDumpPath(dir.path.string(), "serial", "1", "S2", 10, 5);
    EXPECT_EQ(fs::path(path).filename().string(), "dump_serial_t1_S2_N10_s000005.bin");
    ASSERT_TRUE(writeFieldDump(path, s.grid(), 5));

    FieldDump d;
    ASSERT_TRUE(readFieldDump(path, d));
    EXPECT_EQ(d.n, 10);
    EXPECT_EQ(d.step, 5);
    ASSERT_EQ(d.fields.size(), 6u);
    const Grid3D& g = s.grid();
    const std::vector<float>* expected[] = {&g.u, &g.v, &g.w, &g.p, &g.c, &g.theta};
    const char* names[] = {"u", "v", "w", "p", "c", "theta"};
    for (std::size_t f = 0; f < 6; ++f) {
        EXPECT_EQ(d.fields[f].first, names[f]);
        EXPECT_EQ(d.fields[f].second, *expected[f]);
    }
}

TEST(FieldDump, RejectsFileWithoutMagic) {
    TempDir dir("fluid_test_dump_bad");
    const fs::path path = dir.path / "los.bin";
    {
        std::ofstream out(path, std::ios::binary);
        out << "nije dump";
    }
    FieldDump d;
    EXPECT_FALSE(readFieldDump(path.string(), d));
    EXPECT_FALSE(readFieldDump((dir.path / "ne_postoji.bin").string(), d));
}

TEST(RunInfo, DescribesMachineAndBuild) {
    const MachineInfo m = detectMachine();
    EXPECT_GT(m.logicalCores, 0);
    EXPECT_FALSE(m.hostname.empty());
    EXPECT_FALSE(m.cpu.empty());
    const BuildInfo b = buildInfo();
    EXPECT_FALSE(b.compiler.empty());
    EXPECT_FALSE(b.gitCommit.empty());
    EXPECT_EQ(localTimestamp().size(), 19u);
}

TEST(VTKTheta, ThetaIsExportedOnlyWhenRequested) {
    TempDir dir("fluid_test_theta");
    FluidSolver s(makeScenario(ScenarioId::S3, 8));
    for (int i = 0; i < 3; ++i) s.step();

    ExportFields f;
    ASSERT_TRUE(ExportFields::parse("all", f));
    EXPECT_FALSE(f.theta);
    ASSERT_TRUE(ExportFields::parse("c,theta", f));
    EXPECT_TRUE(f.theta);
    EXPECT_FALSE(f.velocity);
    EXPECT_EQ(f.str(), "c,theta");
    ASSERT_TRUE(ExportFields::parse("theta", f));
    EXPECT_TRUE(f.any());

    for (VtkEncoding enc : {VtkEncoding::Ascii, VtkEncoding::Raw}) {
        VtiWriteOptions o;
        o.encoding = enc;
        ASSERT_TRUE(ExportFields::parse("c,theta", o.fields));
        VTKExporter e;
        const fs::path p = dir.path / (enc == VtkEncoding::Ascii ? "a.vti" : "b.vti");
        ASSERT_TRUE(e.write(s.grid(), p.string(), o));
        const std::string text = readAll(p);
        EXPECT_NE(text.find("Name=\"theta\""), std::string::npos);
        EXPECT_EQ(text.find("Name=\"velocity\""), std::string::npos);
    }

    // Raw: theta je zadnji niz, pa njegovi bajtovi stoje tik prije zavrsnog taga.
    VtiWriteOptions o;
    ASSERT_TRUE(ExportFields::parse("theta", o.fields));
    VTKExporter e;
    const fs::path p = dir.path / "t.vti";
    ASSERT_TRUE(e.write(s.grid(), p.string(), o));
    const std::string text = readAll(p);
    const std::string tail = "\n  </AppendedData>\n</VTKFile>\n";
    const std::size_t bytes = s.grid().theta.size() * sizeof(float);
    ASSERT_GT(text.size(), bytes + tail.size());
    std::vector<float> back(s.grid().theta.size());
    std::memcpy(back.data(), text.data() + text.size() - tail.size() - bytes, bytes);
    EXPECT_EQ(back, s.grid().theta);
}
