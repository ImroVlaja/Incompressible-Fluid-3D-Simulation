#pragma once
// Prikaz u fluid_app (VTK): model prepreke, dim (i vatra) kao volumen, pod sa mrezom, okvir, HUD, slider i tasteri.
// Pipeline je isti kao u viz/render_zmaj_cajnik.py: CellData -> vtkCellDataToPointData -> vtkGPUVolumeRayCastMapper.
// VTK zaglavlja su samo u Viewer.cpp; ostatak programa vidi ovaj interfejs.

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Mesh.h"
#include "render/SceneStyle.h"

struct ViewerOptions {
    int         width = 1100;
    int         height = 900;
    bool        offscreen = false;   // bez prozora (PNG, video, GIF)
    bool        box = false;         // tanak okvir kutije simulacije
    bool        floor = true;        // tamni pod sa mrezom (z = 0)
    bool        hud = true;          // naslov i informacije na slici
    bool        gray = false;        // siva mreza prepreke umjesto obojenog modela
    std::string modelsDir;           // folder sa *_boja.vtp i animiranim modelima
    FireParams  fire;
};

// Stanje prikazano u znacki gore desno.
enum class PlayBadge { None, Live, Play, Pause, Rec };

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
    // Vrijeme prikazanog frame-a [s] za animirani model (SceneStyle::animatedDir); bez animacije ne radi nista.
    void setModelTime(double t);
    bool hasAnimatedModel() const;

    // --- HUD ---
    void setTitle(const std::string& title);           // veliki naslov gore lijevo
    void setStatus(const std::string& text);           // red(ovi) ispod naslova
    void setBadge(PlayBadge badge, const std::string& text);
    void setToast(const std::string& text);            // kratka poruka dolje (prazno = sakrij)
    void toggleHelp();
    void setHudVisible(bool on);                       // sve osim scene (za "ciste" slike)
    bool hudVisible() const;
    // Slider: count frameova, current = trenutni (prije prvog frame-a count = 0).
    void setSlider(int count, int current);
    // Za snimanje: sakrij slider, pomoc, poruke i znacku (naslov i status ostaju ako je HUD ukljucen).
    void setRecording(bool on);

    // --- scena ---
    bool   toggleBox();
    bool   toggleFloor();
    bool   toggleModel();
    bool   toggleFire();          // sloj "vatra" (samo scene sa vatrom); vraca novo stanje
    void   setDensity(double d);  // mnozi prozirnost svih slojeva (1 = kao u stilu)
    double density() const;
    void   cameraPreset(int i);   // 1 = kao stil, 2/3 = sa strane, 4 = odozgo
    void   orbit(double degrees); // okret kamere oko fokusa (oko z)
    void   resetCamera();

    // --- crtanje misem (fluid_app, tipka D) ---
    // U nacinu crtanja lijevo dugme ne okrece kameru, nego salje onPaint sa tackom u prostoru: presjek zrake kroz
    // kursor sa ravni kroz fokus kamere okomitom na pravac gledanja (kamera odredjuje "dubinu" crtanja).
    void setPaintMode(bool on);
    bool paintMode() const;
    bool displayToWorld(int x, int y, double out[3]) const;
    // Prozirna kugla oko tacke crtanja (vidi se gdje ide dim).
    void setBrushMarker(bool visible, const double pos[3], double radius);

    void render();
    bool savePng(const std::string& path);
    // Trenutna slika prozora: RGB, redovi odozgo nadolje.
    bool grabRgb(std::vector<std::uint8_t>& rgb, int& width, int& height);
    bool grabJpeg(std::vector<std::uint8_t>& jpeg, int quality = 92);

    // Interaktivna petlja (blokira dok se prozor ne zatvori). onTick se zove ~60 puta u sekundi,
    // onKey dobija KeySym ("space", "Left", "plus", "s"...), onSlider indeks frame-a koji je korisnik izabrao.
    struct Callbacks {
        std::function<void()>                   onTick;
        std::function<void(const std::string&)> onKey;
        std::function<void(int)>                onSlider;
        // Crtanje: phase 0 = pritisak, 1 = pomjeranje sa pritisnutim dugmetom, 2 = pustanje; (x, y, z) u metrima.
        std::function<void(int, double, double, double)> onPaint;
    };
    void run(const Callbacks& cb);
    void quit();

private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};
