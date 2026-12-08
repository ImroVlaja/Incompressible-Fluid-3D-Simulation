#pragma once
// Prikaz u fluid_app (VTK): model prepreke, dim (i vatra) kao volumen, okvir, tekst, slider i tasteri.
// Pipeline je isti kao u viz/render_zmaj_cajnik.py: CellData -> vtkCellDataToPointData -> vtkGPUVolumeRayCastMapper.
// VTK zaglavlja su samo u Viewer.cpp; ostatak programa vidi ovaj interfejs.

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Mesh.h"
#include "render/SceneStyle.h"

struct ViewerOptions {
    int         width = 1100;
    int         height = 900;
    bool        offscreen = false;   // bez prozora (PNG)
    bool        box = false;         // tanak okvir kutije simulacije
    bool        gray = false;        // siva mreza prepreke umjesto obojenog modela
    std::string modelsDir;           // folder sa *_boja.vtp
    FireParams  fire;
};

class Viewer {
public:
    // mesh: prepreka vec postavljena u koordinate simulacije (FluidSolver::obstacleMesh() ili obstacle.stl);
    // prazna mreza = bez modela.
    Viewer(const SceneStyle& style, int n, const TriMesh& mesh, const ViewerOptions& opt);
    ~Viewer();
    Viewer(const Viewer&) = delete;
    Viewer& operator=(const Viewer&) = delete;

    // Polja u centrima celija (N^3, raspored kao Grid3D: i najbrze); theta moze biti prazan.
    void showFrame(const std::vector<float>& c, const std::vector<float>& theta);
    void setStatus(const std::string& text);
    // Slider: count frameova, current = trenutni (prije prvog frame-a count = 0).
    void setSlider(int count, int current);
    void render();
    bool savePng(const std::string& path);
    void resetCamera();

    // Interaktivna petlja (blokira dok se prozor ne zatvori). onTick se zove ~60 puta u sekundi,
    // onKey dobija KeySym ("space", "Left", "plus", "s"...), onSlider indeks frame-a koji je korisnik izabrao.
    struct Callbacks {
        std::function<void()>                   onTick;
        std::function<void(const std::string&)> onKey;
        std::function<void(int)>                onSlider;
    };
    void run(const Callbacks& cb);
    void quit();

private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};
