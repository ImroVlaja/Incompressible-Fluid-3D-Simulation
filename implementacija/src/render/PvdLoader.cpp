#include "render/PvdLoader.h"

#include <vtkCellData.h>
#include <vtkDataArray.h>
#include <vtkImageData.h>
#include <vtkNew.h>
#include <vtkXMLImageDataReader.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace {

std::string attribute(const std::string& tag, const char* name)
{
    const std::regex re(std::string("\\b") + name + "\\s*=\\s*\"([^\"]*)\"");
    std::smatch m;
    return std::regex_search(tag, m, re) ? m[1].str() : std::string();
}

void copyArray(vtkDataArray* a, std::vector<float>& out)
{
    out.clear();
    if (!a) return;
    const vtkIdType n = a->GetNumberOfTuples();
    out.resize(static_cast<std::size_t>(n));
    for (vtkIdType i = 0; i < n; ++i) out[static_cast<std::size_t>(i)] = static_cast<float>(a->GetComponent(i, 0));
}

}  // namespace

PvdSeries loadPvd(const std::string& path, FrameStore& store, const std::function<void(int, int)>& progress)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("ne mogu otvoriti " + path);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string xml = ss.str();

    struct Entry { double time; int step; std::string file; };
    std::vector<Entry> entries;
    const std::regex tagRe("<DataSet\\b[^>]*>");
    const std::regex stepRe("_(\\d+)\\.vti$");
    for (auto it = std::sregex_iterator(xml.begin(), xml.end(), tagRe); it != std::sregex_iterator(); ++it) {
        const std::string tag = it->str();
        Entry e;
        e.file = attribute(tag, "file");
        e.time = std::atof(attribute(tag, "timestep").c_str());
        std::smatch m;
        e.step = std::regex_search(e.file, m, stepRe) ? std::atoi(m[1].str().c_str()) : static_cast<int>(entries.size());
        if (!e.file.empty()) entries.push_back(e);
    }
    if (entries.empty()) throw std::runtime_error("nema frameova u " + path);

    PvdSeries s;
    const std::filesystem::path p(path);
    s.dir = p.parent_path().string();
    std::smatch m;
    const std::string stem = p.filename().string();
    const std::regex nameRe("fluid_(S\\d+)_N(\\d+)");
    if (std::regex_search(stem, m, nameRe)) s.scenario = m[1].str();

    std::vector<float> c, theta;
    vtkNew<vtkXMLImageDataReader> reader;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const std::string file = (p.parent_path() / entries[i].file).string();
        if (!std::filesystem::exists(file)) throw std::runtime_error("nema fajla " + file);
        reader->SetFileName(file.c_str());
        reader->Update();
        vtkImageData* img = reader->GetOutput();
        int dims[3];
        img->GetDimensions(dims);
        const int n = dims[0] - 1;
        if (n < 2 || dims[1] - 1 != n || dims[2] - 1 != n) throw std::runtime_error("ocekujem kocku N^3 celija u " + file);
        if (s.n == 0) s.n = n;
        if (n != s.n) throw std::runtime_error("frameovi imaju razlicito N (" + file + ")");
        vtkDataArray* ca = img->GetCellData()->GetArray("c");
        if (!ca) throw std::runtime_error("nema polja c u " + file + " (izvoz sa --export-fields c)");
        copyArray(ca, c);
        copyArray(img->GetCellData()->GetArray("theta"), theta);
        store.add(entries[i].step, entries[i].time, c, theta);
        if (progress) progress(static_cast<int>(i + 1), static_cast<int>(entries.size()));
    }
    s.frames = static_cast<int>(entries.size());
    return s;
}
