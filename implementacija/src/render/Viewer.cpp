#include "render/Viewer.h"
#include "render/RoomScene.h"

#include <vtkActor.h>
#include <vtkActor2D.h>
#include <vtkCallbackCommand.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkCellDataToPointData.h>
#include <vtkColorTransferFunction.h>
#include <vtkCubeSource.h>
#include <vtkCommand.h>
#include <vtkCoordinate.h>
#include <vtkFloatArray.h>
#include <vtkGPUVolumeRayCastMapper.h>
#include <vtkImageData.h>
#include <vtkImageReader2.h>
#include <vtkInteractorStyleTrackballCamera.h>
#include <vtkJPEGReader.h>
#include <vtkJPEGWriter.h>
#include <vtkLight.h>
#include <vtkNew.h>
#include <vtkObjectFactory.h>
#include <vtkOutlineSource.h>
#include <vtkPNGReader.h>
#include <vtkPNGWriter.h>
#include <vtkPiecewiseFunction.h>
#include <vtkPlaneSource.h>
#include <vtkPointData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkPolyDataNormals.h>
#include <vtkProperty.h>
#include <vtkProperty2D.h>
#include <vtkRenderWindow.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkRenderer.h>
#include <vtkSliderRepresentation2D.h>
#include <vtkSliderWidget.h>
#include <vtkSmartPointer.h>
#include <vtkSphereSource.h>
#include <vtkTextActor.h>
#include <vtkTextProperty.h>
#include <vtkTexture.h>
#include <vtkTransform.h>
#include <vtkTransformFilter.h>
#include <vtkUnsignedCharArray.h>
#include <vtkVolume.h>
#include <vtkVolumeProperty.h>
#include <vtkWindowToImageFilter.h>
#include <vtkXMLPolyDataReader.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <vector>

#include "render/AnimatedMesh.h"

namespace {

// Trackball kamera kao u ParaView-u; tasteri idu programu umjesto VTK precica (w = wireframe, s = surface...).
class AppStyle : public vtkInteractorStyleTrackballCamera {
public:
    static AppStyle* New();
    vtkTypeMacro(AppStyle, vtkInteractorStyleTrackballCamera);
    std::function<void(const std::string&)> onKey;
    // Nacin crtanja: lijevo dugme crta (onPaintPx sa pikselom prozora) umjesto okretanja kamere.
    std::function<void(int, int, int)> onPaintPx;
    bool paint = false, painting = false;
    void OnKeyPress() override
    {
        const char* sym = this->Interactor ? this->Interactor->GetKeySym() : nullptr;
        if (onKey && sym) onKey(sym);
    }
    void OnChar() override {}
    void OnLeftButtonDown() override
    {
        if (paint && onPaintPx && this->Interactor) {
            painting = true;
            const int* p = this->Interactor->GetEventPosition();
            onPaintPx(0, p[0], p[1]);
            return;
        }
        vtkInteractorStyleTrackballCamera::OnLeftButtonDown();
    }
    void OnMouseMove() override
    {
        if (painting && onPaintPx && this->Interactor) {
            const int* p = this->Interactor->GetEventPosition();
            onPaintPx(1, p[0], p[1]);
            return;
        }
        vtkInteractorStyleTrackballCamera::OnMouseMove();
    }
    void OnLeftButtonUp() override
    {
        if (painting) {
            painting = false;
            const int* p = this->Interactor->GetEventPosition();
            if (onPaintPx) onPaintPx(2, p[0], p[1]);
            return;
        }
        vtkInteractorStyleTrackballCamera::OnLeftButtonUp();
    }
};
vtkStandardNewMacro(AppStyle);

double maxExtent(const double b[6])
{
    return std::max({b[1] - b[0], b[3] - b[2], b[5] - b[4]});
}

// Boje HUD-a (tamna tema, narandzasti akcent kao vatra).
constexpr double kText[3] = {0.93, 0.94, 0.97};
constexpr double kDim[3] = {0.62, 0.66, 0.76};
constexpr double kAccent[3] = {1.00, 0.62, 0.22};
constexpr double kPanel[3] = {0.06, 0.07, 0.10};
constexpr double kTextOnLight[3] = {0.10, 0.11, 0.16};   // svijetla pozadina (SceneStyle::lightBackground)
constexpr double kDimOnLight[3] = {0.32, 0.34, 0.42};

void styleText(vtkTextProperty* p, int size, const double* color, bool bold = false)
{
    p->SetFontFamilyToArial();
    p->SetFontSize(size);
    p->SetColor(color[0], color[1], color[2]);
    p->SetBold(bold ? 1 : 0);
    p->SetShadow(0);
}

const char* kHelpText =
    "  KONTROLE\n"
    "\n"
    "  Space        play / pauza\n"
    "  <- ->        frame nazad / naprijed\n"
    "  Home  End    pocetak / uzivo (zadnji)\n"
    "  +  -         brzina pustanja\n"
    "  L            ponavljanje (petlja)\n"
    "\n"
    "  1 2 3 4      kamera: glavna / lijevo / desno / odozgo\n"
    "  R            vrati kameru     O  okretanje oko scene\n"
    "  Mis          rotacija, tocak zum, Shift pomjeranje\n"
    "  D            crtanje dimom: lijevi klik + vuci (dok racuna)\n"
    "\n"
    "  F  vatra     M  model     P  pod     B  okvir\n"
    "  [  ]         gustina dima\n"
    "  C            sakrij HUD (cista slika)\n"
    "\n"
    "  S  slika (PNG)    V  video (AVI)    G  GIF\n"
    "  H  ova pomoc      Q / Esc  izlaz\n";

}  // namespace

struct Viewer::Impl {
    SceneStyle    style;
    ViewerOptions opt;
    int           n = 0;
    double        h = 0.0;

    vtkNew<vtkRenderer>     ren;
    vtkNew<vtkRenderWindow> win;
    vtkSmartPointer<vtkRenderWindowInteractor> iren;
    vtkSmartPointer<vtkSliderWidget>          slider;
    vtkSmartPointer<vtkSliderRepresentation2D> sliderRep;
    bool sliderDragging = false;
    int  sliderCount = 0;

    vtkNew<vtkImageData>           cells;     // CellData c, theta (kao .vti iz VTKExporter-a)
    vtkNew<vtkFloatArray>          cArr, thetaArr;
    vtkNew<vtkCellDataToPointData> c2p;
    vtkNew<vtkFloatArray>          fireArr, smokeArr;   // "vatra", "dim"

    struct Layer {
        std::string                          array;
        std::vector<OpacityPoint>            baseOpacity;
        vtkSmartPointer<vtkPiecewiseFunction> opacity;
        vtkSmartPointer<vtkImageData>        image;
        vtkSmartPointer<vtkGPUVolumeRayCastMapper> mapper;
        vtkSmartPointer<vtkVolume>           volume;
    };
    std::vector<Layer> layers;
    bool               volumesAdded = false;
    double             densityMul = 1.0;
    bool               fireOn = true;

    std::vector<vtkSmartPointer<vtkActor>> modelActors, floorActors;
    vtkSmartPointer<vtkActor>              boxActor;
    vtkSmartPointer<vtkActor>              brushActor;
    vtkSmartPointer<vtkSphereSource>       brushSphere;
    AppStyle*                              appStyle = nullptr;   // drzi ga interaktor (run)
    bool                                   paint = false;

    vtkNew<vtkTextActor> title, status, badge, toast, hint, helpPanel;
    bool                 hudOn = true, helpOn = false, recording = false;
    Callbacks            cb;

    // Animirani model: jedne tacke (mijenjaju se po vremenu), po jedan akter za svaki materijal (teksturu).
    AnimatedMesh               anim;
    vtkSmartPointer<vtkPoints> animPts;
    std::vector<float>         animBuf;
    double                     animTime = -1.0;
    // Svjetlo vatre (SceneStyle::fireLight): jacina prati kolicinu vatre; firePeak je izgladjen maksimum.
    vtkSmartPointer<vtkLight>  fireLight;
    double                     firePeak = 0.0;

    void buildModel(const TriMesh& mesh);
    bool buildAnimatedModel(const std::string& dir);
    bool buildRoom(const std::string& dir);
    void buildWater();
    void buildVolumes();
    void buildLights();
    void buildFloor();
    void buildBox();
    void buildText();
    void buildSlider();
    void applyOpacity();
    void updateHudVisibility();
    static void onTimer(vtkObject*, unsigned long, void* self, void*);
    static void onSliderMoved(vtkObject*, unsigned long event, void* self, void*);
};

Viewer::Viewer(const SceneStyle& style, int n, const TriMesh& mesh, const ViewerOptions& opt)
    : d_(std::make_unique<Impl>())
{
    vtkObject::GlobalWarningDisplayOff();
    d_->style = style;
    d_->opt = opt;
    d_->n = n;
    d_->h = 1.0 / n;
    d_->hudOn = opt.hud;

    // Blagi gradijent: tamnoplavo gore, skoro crno dolje (kao studijska pozadina).
    const double* bg = style.background;
    if (style.solidBackground) {
        // jednobojna pozadina: noc (S7/S8, iste tame kao tlo u daljini, pa nema linije horizonta), crna (S1-S3),
        // bijela (tinta, S4/S5)
        d_->ren->GradientBackgroundOff();
        d_->ren->SetBackground(bg[0], bg[1], bg[2]);
    } else if (style.lightBackground) {
        // svijetla studijska pozadina (S4/S5, posuda sa vodom): bijelo gore, malo tamnije dolje
        d_->ren->GradientBackgroundOn();
        d_->ren->SetBackground(bg[0] * 0.80, bg[1] * 0.80, bg[2] * 0.81);
        d_->ren->SetBackground2(bg[0], bg[1], bg[2]);
    } else {
        d_->ren->GradientBackgroundOn();
        d_->ren->SetBackground(bg[0] * 0.45, bg[1] * 0.45, bg[2] * 0.45);
        d_->ren->SetBackground2(std::min(1.0, bg[0] * 1.9 + 0.03), std::min(1.0, bg[1] * 1.9 + 0.04),
                                std::min(1.0, bg[2] * 1.9 + 0.07));
    }
    d_->ren->UseDepthPeelingOn();
    d_->ren->UseFXAAOn();
    d_->win->AddRenderer(d_->ren);
    d_->win->SetSize(opt.width, opt.height);
    d_->win->SetMultiSamples(8);
    d_->win->SetAlphaBitPlanes(1);
    d_->win->SetWindowName(("fluid_app - " + style.title).c_str());
    if (opt.offscreen) d_->win->SetOffScreenRendering(1);

    const std::string animDir =
        style.animatedDir.empty() ? std::string() : (std::filesystem::path(opt.modelsDir) / style.animatedDir).string();
    const std::string roomDir =
        style.roomDir.empty() ? std::string() : (std::filesystem::path(opt.modelsDir) / style.roomDir).string();
    bool modelDone = !animDir.empty() && d_->buildAnimatedModel(animDir);
    if (!modelDone && !roomDir.empty() && !opt.gray) modelDone = d_->buildRoom(roomDir);
    if (!modelDone) d_->buildModel(mesh);
    d_->buildWater();
    d_->buildFloor();
    d_->buildBox();
    d_->buildVolumes();
    d_->buildLights();
    d_->buildText();
    setTitle(style.title);
    resetCamera();
}

Viewer::~Viewer() = default;

void Viewer::Impl::buildModel(const TriMesh& mesh)
{
    if (mesh.empty()) return;
    const MeshBounds mb = mesh.bounds();
    vtkNew<vtkPolyDataMapper> mapper;
    vtkNew<vtkActor>          actor;
    vtkProperty*              prop = actor->GetProperty();

    const std::string vtpPath =
        style.modelVtp.empty() ? std::string() : (std::filesystem::path(opt.modelsDir) / style.modelVtp).string();
    if (!opt.gray && !vtpPath.empty() && std::filesystem::exists(vtpPath)) {
        // Obojeni model (models/<scena>_boja.vtp) postavljen preko mreze iz simulacije: isti centar i
        // najveca dimenzija kao postavljena prepreka (kao add_model u skripti, koja to cita iz obstacle.stl).
        vtkNew<vtkXMLPolyDataReader> vtp;
        vtp->SetFileName(vtpPath.c_str());
        vtp->Update();
        double b0[6];
        vtp->GetOutput()->GetBounds(b0);
        const double e0 = maxExtent(b0);
        const double e1 = mb.maxExtent();
        const MeshPoint c1 = mb.center();
        const double c0[3] = {0.5 * (b0[0] + b0[1]), 0.5 * (b0[2] + b0[3]), 0.5 * (b0[4] + b0[5])};
        const double s = e0 > 0.0 ? e1 / e0 : 1.0;
        vtkNew<vtkTransform> tr;
        tr->Translate(c1.x - s * c0[0], c1.y - s * c0[1], c1.z - s * c0[2]);
        tr->Scale(s, s, s);
        vtkNew<vtkTransformFilter> moved;
        moved->SetInputConnection(vtp->GetOutputPort());
        moved->SetTransform(tr);
        mapper->SetInputConnection(moved->GetOutputPort());
        mapper->ScalarVisibilityOn();
        mapper->SetScalarModeToUsePointFieldData();
        mapper->SelectColorArray("rgb");
        mapper->SetColorModeToDirectScalars();
        mapper->InterpolateScalarsBeforeMappingOff();
        prop->SetColor(1.0, 1.0, 1.0);
    } else {
        vtkNew<vtkPoints> pts;
        pts->SetNumberOfPoints(static_cast<vtkIdType>(mesh.v.size()));
        for (std::size_t i = 0; i < mesh.v.size(); ++i)
            pts->SetPoint(static_cast<vtkIdType>(i), mesh.v[i].x, mesh.v[i].y, mesh.v[i].z);
        vtkNew<vtkCellArray> tris;
        for (const auto& t : mesh.t) {
            const vtkIdType ids[3] = {t[0], t[1], t[2]};
            tris->InsertNextCell(3, ids);
        }
        vtkNew<vtkPolyData> poly;
        poly->SetPoints(pts);
        poly->SetPolys(tris);
        vtkNew<vtkPolyDataNormals> normals;
        normals->SetInputData(poly);
        normals->SetFeatureAngle(60.0);
        mapper->SetInputConnection(normals->GetOutputPort());
        mapper->ScalarVisibilityOff();
        prop->SetColor(0.78, 0.78, 0.82);
    }
    actor->SetMapper(mapper);
    prop->SetAmbient(0.10);
    prop->SetDiffuse(0.85);
    prop->SetSpecular(0.35);
    prop->SetSpecularPower(30);
    prop->SetInterpolationToGouraud();
    ren->AddActor(actor);
    modelActors.push_back(actor.Get());
}

// Model iz igre ima toon teksture (boja vec "nacrtana" u teksturi), pa je osvjetljenje blago (vise ambijenta),
// a krila su jednostruka povrs: bez odsijecanja zadnjih strana, sa dvostranim osvjetljenjem (podrazumijevano u VTK).
bool Viewer::Impl::buildAnimatedModel(const std::string& dir)
{
    if (!std::filesystem::exists(std::filesystem::path(dir) / "prikaz.bin")) {
        std::fprintf(stderr, "Nema animiranog modela u %s (tools/prepare_fatalis.py); crta se prepreka\n", dir.c_str());
        return false;
    }
    try {
        anim = loadAnimatedMesh(dir);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Animirani model: %s; crta se prepreka\n", e.what());
        return false;
    }
    const vtkIdType np = static_cast<vtkIdType>(anim.pointCount);
    animPts = vtkSmartPointer<vtkPoints>::New();
    animPts->SetDataTypeToFloat();
    animPts->SetNumberOfPoints(np);
    std::memcpy(animPts->GetVoidPointer(0), anim.frames.front().data(), anim.frames.front().size() * sizeof(float));
    animTime = 0.0;

    vtkNew<vtkFloatArray> tcoords;
    tcoords->SetName("uv");
    tcoords->SetNumberOfComponents(2);
    tcoords->SetNumberOfTuples(np);
    std::memcpy(tcoords->GetPointer(0), anim.uv.data(), anim.uv.size() * sizeof(float));

    for (std::size_t mat = 0; mat < anim.textures.size(); ++mat) {
        vtkNew<vtkCellArray> tris;
        for (std::size_t t = 0; t < anim.triMaterial.size(); ++t) {
            if (anim.triMaterial[t] != mat) continue;
            const vtkIdType ids[3] = {anim.tris[3 * t], anim.tris[3 * t + 1], anim.tris[3 * t + 2]};
            tris->InsertNextCell(3, ids);
        }
        if (tris->GetNumberOfCells() == 0) continue;
        vtkNew<vtkPolyData> poly;
        poly->SetPoints(animPts);
        poly->SetPolys(tris);
        poly->GetPointData()->SetTCoords(tcoords);
        vtkNew<vtkPolyDataNormals> normals;   // racunaju se ponovo kad se tacke pomjere
        normals->SetInputData(poly);
        normals->SplittingOff();
        normals->ConsistencyOff();
        normals->AutoOrientNormalsOff();
        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputConnection(normals->GetOutputPort());
        mapper->ScalarVisibilityOff();
        vtkNew<vtkActor> actor;
        actor->SetMapper(mapper);
        vtkProperty* prop = actor->GetProperty();
        const std::string& tex = anim.textures[mat];
        if (!opt.gray && !tex.empty()) {
            // .jpg (logorska vatra) ili .png (zmaj)
            const std::string ext = std::filesystem::path(tex).extension().string();
            vtkSmartPointer<vtkImageReader2> reader;
            if (ext == ".jpg" || ext == ".jpeg" || ext == ".JPG") reader = vtkSmartPointer<vtkJPEGReader>::New();
            else reader = vtkSmartPointer<vtkPNGReader>::New();
            reader->SetFileName(tex.c_str());
            vtkNew<vtkTexture> texture;
            texture->SetInputConnection(reader->GetOutputPort());
            texture->RepeatOn();   // uv modela vatre izlaze iz [0, 1] (tekstura se ponavlja, kao u glTF-u)
            texture->InterpolateOn();
            texture->MipmapOn();
            actor->SetTexture(texture);
            prop->SetColor(1.0, 1.0, 1.0);
        } else {
            prop->SetColor(0.78, 0.78, 0.82);
        }
        prop->SetAmbient(style.modelAmbient);
        prop->SetDiffuse(0.95);
        prop->SetSpecular(0.20);
        prop->SetSpecularPower(20);
        prop->SetInterpolationToGouraud();
        prop->BackfaceCullingOff();
        ren->AddActor(actor);
        modelActors.push_back(actor.Get());
    }
    return true;
}

// Obojena soba (S9): dijelovi iz scene.json (tools/prepare_room.py) sa bojom i teksturom, kao load_room u
// viz/render_room.py. Vraca false ako sobe nema (tada se crta siva koliziona mreza).
bool Viewer::Impl::buildRoom(const std::string& dir)
{
    std::vector<RoomPart> parts;
    try {
        parts = loadRoomScene(dir);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Soba: %s; crta se prepreka\n", e.what());
        return false;
    }
    std::map<std::string, vtkSmartPointer<vtkTexture>> textures;
    int shown = 0;
    for (const RoomPart& part : parts) {
        const std::filesystem::path file = std::filesystem::path(dir) / part.file;
        if (!std::filesystem::exists(file)) continue;
        vtkNew<vtkXMLPolyDataReader> reader;
        reader->SetFileName(file.string().c_str());
        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputConnection(reader->GetOutputPort());
        mapper->ScalarVisibilityOff();
        vtkNew<vtkActor> actor;
        actor->SetMapper(mapper);
        vtkProperty* prop = actor->GetProperty();
        prop->SetColor(part.color[0], part.color[1], part.color[2]);
        prop->SetAmbient(0.15);
        prop->SetDiffuse(0.80);
        prop->SetSpecular(part.specular);
        prop->SetSpecularPower(20);
        prop->SetOpacity(part.opacity);
        const std::filesystem::path tex = std::filesystem::path(dir) / part.texture;
        if (!part.texture.empty() && std::filesystem::exists(tex)) {
            auto it = textures.find(part.texture);
            if (it == textures.end()) {
                const std::string ext = tex.extension().string();
                vtkSmartPointer<vtkImageReader2> img;
                if (ext == ".jpg" || ext == ".jpeg" || ext == ".JPG") img = vtkSmartPointer<vtkJPEGReader>::New();
                else img = vtkSmartPointer<vtkPNGReader>::New();
                img->SetFileName(tex.string().c_str());
                auto t = vtkSmartPointer<vtkTexture>::New();
                t->SetInputConnection(img->GetOutputPort());
                t->InterpolateOn();
                t->RepeatOn();
                t->MipmapOn();
                it = textures.emplace(part.texture, t).first;
            }
            actor->SetTexture(it->second);
        }
        ren->AddActor(actor);
        modelActors.push_back(actor.Get());
        ++shown;
    }
    return shown > 0;
}

// Voda do nivoa (S4, S5): staklena posuda (akvarij) na stolu, napunjena do waterLevel. Bistra, blago tirkizna voda,
// tanki zidovi stakla sa odsjajem, povrsina sa odsjajem i meniskus (tamnija linija nivoa na staklu). Iznad je zrak (u
// simulaciji poklopac, SimConfig::waterLevel). Ivice stakla su okvir kutije (buildBox, boja iz SceneStyle).
void Viewer::Impl::buildWater()
{
    const double L = style.waterLevel;
    if (!(L > 0.0)) return;
    ren->UseDepthPeelingForVolumesOn();   // tinta u prozirnoj vodi: volumen i providne povrsi u ispravnom redoslijedu
    auto addCube = [&](double x0, double x1, double y0, double y1, double z0, double z1, double r, double g, double b,
                       double opacity, double specular) {
        vtkNew<vtkCubeSource> cube;
        cube->SetBounds(x0, x1, y0, y1, z0, z1);
        vtkNew<vtkPolyDataMapper> m;
        m->SetInputConnection(cube->GetOutputPort());
        vtkNew<vtkActor> a;
        a->SetMapper(m);
        a->GetProperty()->SetColor(r, g, b);
        a->GetProperty()->SetOpacity(opacity);
        a->GetProperty()->SetAmbient(0.55);
        a->GetProperty()->SetDiffuse(0.45);
        a->GetProperty()->SetSpecular(specular);
        a->GetProperty()->SetSpecularPower(60);
        a->PickableOff();
        ren->AddActor(a);
    };

    // blaga sjena ispod posude (bez ploce stola: njena ivica bi presjekla svijetli gradijent pozadine)
    vtkNew<vtkPlaneSource> shadow;
    shadow->SetOrigin(-0.05, -0.03, -0.011);
    shadow->SetPoint1(1.07, -0.03, -0.011);
    shadow->SetPoint2(-0.05, 1.09, -0.011);
    vtkNew<vtkPolyDataMapper> shm;
    shm->SetInputConnection(shadow->GetOutputPort());
    vtkNew<vtkActor> sha;
    sha->SetMapper(shm);
    sha->GetProperty()->SetColor(0.55, 0.58, 0.60);
    sha->GetProperty()->SetOpacity(0.35);
    sha->GetProperty()->LightingOff();
    sha->PickableOff();
    ren->AddActor(sha);

    // dno posude (debelo staklo) i zidovi stakla (tanki, providni, sa odsjajem)
    const double t = 0.012;
    addCube(-t, 1.0 + t, -t, 1.0 + t, -t, 0.0, 0.70, 0.85, 0.83, 0.30, 0.6);
    addCube(-t, 0.0, -t, 1.0 + t, 0.0, 1.0, 0.80, 0.93, 0.92, 0.10, 0.9);
    addCube(1.0, 1.0 + t, -t, 1.0 + t, 0.0, 1.0, 0.80, 0.93, 0.92, 0.10, 0.9);
    addCube(0.0, 1.0, -t, 0.0, 0.0, 1.0, 0.80, 0.93, 0.92, 0.08, 0.9);
    addCube(0.0, 1.0, 1.0, 1.0 + t, 0.0, 1.0, 0.80, 0.93, 0.92, 0.10, 0.9);

    // voda: bistra, blago tirkizna (na svijetloj pozadini se vidi kao tonirano staklo)
    addCube(0.0, 1.0, 0.0, 1.0, 0.0, L, 0.66, 0.87, 0.92, 0.11, 0.0);

    vtkNew<vtkPlaneSource> surface;
    surface->SetOrigin(0.0, 0.0, L);
    surface->SetPoint1(1.0, 0.0, L);
    surface->SetPoint2(0.0, 1.0, L);
    vtkNew<vtkPolyDataMapper> sm;
    sm->SetInputConnection(surface->GetOutputPort());
    vtkNew<vtkActor> sa;
    sa->SetMapper(sm);
    sa->GetProperty()->SetColor(0.78, 0.92, 0.96);
    sa->GetProperty()->SetOpacity(0.40);
    sa->GetProperty()->SetAmbient(0.5);
    sa->GetProperty()->SetDiffuse(0.4);
    sa->GetProperty()->SetSpecular(1.0);
    sa->GetProperty()->SetSpecularPower(80);
    sa->PickableOff();
    ren->AddActor(sa);

    vtkNew<vtkOutlineSource> line;   // meniskus: linija nivoa vode na staklu
    line->SetBounds(0.0, 1.0, 0.0, 1.0, L, L);
    vtkNew<vtkPolyDataMapper> lm;
    lm->SetInputConnection(line->GetOutputPort());
    vtkNew<vtkActor> la;
    la->SetMapper(lm);
    la->GetProperty()->SetColor(0.30, 0.55, 0.62);
    la->GetProperty()->SetOpacity(0.95);
    la->GetProperty()->LightingOff();
    la->GetProperty()->SetLineWidth(2.0);
    la->PickableOff();
    ren->AddActor(la);
}

// Pod: rijetka mreza (10 cm) na z = 0 preko kvadrata kutije, da scena ima "tlo" i osjecaj velicine. Bez pune
// ploce: ona bi presjekla gradijent pozadine ostrom linijom horizonta.
void Viewer::Impl::buildFloor()
{
    vtkNew<vtkPlaneSource> grid;
    grid->SetOrigin(0.0, 0.0, -0.001);
    grid->SetPoint1(1.0, 0.0, -0.001);
    grid->SetPoint2(0.0, 1.0, -0.001);
    grid->SetResolution(10, 10);
    vtkNew<vtkPolyDataMapper> gm;
    gm->SetInputConnection(grid->GetOutputPort());
    vtkNew<vtkActor> ga;
    ga->SetMapper(gm);
    ga->GetProperty()->SetRepresentationToWireframe();
    ga->GetProperty()->SetColor(0.34, 0.40, 0.56);
    ga->GetProperty()->SetOpacity(0.40);
    ga->GetProperty()->LightingOff();
    ga->GetProperty()->SetLineWidth(1.0);
    ga->PickableOff();
    ga->SetVisibility(opt.floor && style.showFloor ? 1 : 0);   // npr. nocna scena ima svoje tlo (P i dalje pali mrezu)
    ren->AddActor(ga);
    floorActors.push_back(ga.Get());
}

void Viewer::Impl::buildBox()
{
    vtkNew<vtkOutlineSource> src;
    src->SetBounds(0, 1, 0, 1, 0, 1);
    vtkNew<vtkPolyDataMapper> m;
    m->SetInputConnection(src->GetOutputPort());
    boxActor = vtkSmartPointer<vtkActor>::New();
    boxActor->SetMapper(m);
    boxActor->GetProperty()->SetColor(style.boxColor[0], style.boxColor[1], style.boxColor[2]);
    boxActor->GetProperty()->SetOpacity(style.boxOpacity);
    boxActor->GetProperty()->LightingOff();
    if (style.waterLevel > 0.0) boxActor->GetProperty()->SetLineWidth(2.5);   // ivice stakla posude
    boxActor->SetVisibility(opt.box || style.showBox ? 1 : 0);
    ren->AddActor(boxActor);
}

void Viewer::Impl::buildVolumes()
{
    // N celija po osi = N + 1 tacaka (isto kao .vti iz VTKExporter-a: origin 0, spacing h)
    cells->SetDimensions(n + 1, n + 1, n + 1);
    cells->SetSpacing(h, h, h);
    cells->SetOrigin(0.0, 0.0, 0.0);
    const vtkIdType nc = static_cast<vtkIdType>(n) * n * n;
    cArr->SetName("c");
    cArr->SetNumberOfTuples(nc);
    cArr->FillValue(0.0f);
    cells->GetCellData()->AddArray(cArr);
    thetaArr->SetName("theta");
    thetaArr->SetNumberOfTuples(nc);
    thetaArr->FillValue(0.0f);
    if (style.fire) cells->GetCellData()->AddArray(thetaArr);
    c2p->SetInputData(cells);
    c2p->PassCellDataOff();
    fireArr->SetName("vatra");
    smokeArr->SetName("dim");

    for (const auto& ls : style.layers) {
        vtkNew<vtkColorTransferFunction> color;
        for (const auto& p : ls.colors) color->AddRGBPoint(p.x, p.r, p.g, p.b);
        vtkNew<vtkVolumeProperty> vp;
        vp->SetColor(color);
        vp->SetInterpolationTypeToLinear();
        vp->SetShade(ls.shade ? 1 : 0);
        vp->SetAmbient(ls.ambient);
        vp->SetDiffuse(ls.diffuse);
        vp->SetSpecular(0.0);
        vp->SetScalarOpacityUnitDistance(2.0 * h);
        Layer L;
        L.array = ls.array;
        L.baseOpacity = ls.opacity;
        L.opacity = vtkSmartPointer<vtkPiecewiseFunction>::New();
        vp->SetScalarOpacity(L.opacity);
        L.image = vtkSmartPointer<vtkImageData>::New();
        L.mapper = vtkSmartPointer<vtkGPUVolumeRayCastMapper>::New();
        L.mapper->SetBlendModeToComposite();
        L.mapper->AutoAdjustSampleDistancesOff();
        L.mapper->SetSampleDistance(0.35 * h);
        L.mapper->SetInputData(L.image);
        L.volume = vtkSmartPointer<vtkVolume>::New();
        L.volume->SetMapper(L.mapper);
        L.volume->SetProperty(vp);
        layers.push_back(L);
    }
    applyOpacity();
}

void Viewer::Impl::applyOpacity()
{
    for (auto& L : layers) {
        L.opacity->RemoveAllPoints();
        for (const auto& p : L.baseOpacity) L.opacity->AddPoint(p.x, std::min(1.0, p.a * densityMul));
        if (L.volume) L.volume->SetVisibility(L.array == "vatra" && !fireOn ? 0 : 1);
    }
}

void Viewer::Impl::buildLights()
{
    ren->AutomaticLightCreationOff();
    const double lights[3][4] = {{1.6, -1.4, 2.2, 0.85}, {-1.2, -1.0, 0.9, 0.35}, {1.5, 1.8, 1.2, 0.25}};
    for (const auto& l : lights) {
        vtkNew<vtkLight> light;
        light->SetLightTypeToSceneLight();
        light->SetPosition(l[0], l[1], l[2]);
        light->SetFocalPoint(0.5, 0.5, 0.3);
        light->SetIntensity(style.night ? 0.70 * l[3] : l[3]);   // noc: mjesecina (plavkasta)
        if (style.night) light->SetDiffuseColor(0.62, 0.70, 1.0);
        light->SetAmbientColor(1.0, 1.0, 1.0);
        ren->AddLight(light);
    }
    if (style.fireLight) {
        // Tackasto narandzasto svjetlo u vatri, slabi sa udaljenoscu (kao fire_light u viz/render_zmaj_cajnik.py).
        fireLight = vtkSmartPointer<vtkLight>::New();
        fireLight->SetLightTypeToSceneLight();
        fireLight->PositionalOn();
        fireLight->SetConeAngle(180.0);
        fireLight->SetPosition(style.fireLightPos);
        fireLight->SetFocalPoint(style.fireLightPos[0], style.fireLightPos[1], 0.0);
        fireLight->SetColor(1.0, 0.56, 0.22);
        fireLight->SetAttenuationValues(0.35, 1.2, 4.0);
        fireLight->SetIntensity(style.fireLightLevel >= 0.0 ? style.fireLightLevel : 1.0);
        ren->AddLight(fireLight);
    }
}

void Viewer::Impl::buildText()
{
    auto place = [](vtkTextActor* a, double x, double y) {
        a->GetPositionCoordinate()->SetCoordinateSystemToNormalizedDisplay();
        a->GetPositionCoordinate()->SetValue(x, y);
    };
    // naslov + status gore lijevo (na svijetloj pozadini, npr. tinta u S4/S5, tamni tekst)
    const double* textCol = style.lightBackground ? kTextOnLight : kText;
    const double* dimCol = style.lightBackground ? kDimOnLight : kDim;
    styleText(title->GetTextProperty(), 24, textCol, true);
    title->GetTextProperty()->SetVerticalJustificationToTop();
    place(title, 0.022, 0.972);
    styleText(status->GetTextProperty(), 14, dimCol);
    status->GetTextProperty()->SetVerticalJustificationToTop();
    status->GetTextProperty()->SetLineSpacing(1.25);
    place(status, 0.022, 0.925);
    // znacka gore desno (PLAY / PAUZA / UZIVO / REC)
    styleText(badge->GetTextProperty(), 15, kText, true);
    badge->GetTextProperty()->SetJustificationToRight();
    badge->GetTextProperty()->SetVerticalJustificationToTop();
    badge->GetTextProperty()->SetBackgroundColor(kPanel[0], kPanel[1], kPanel[2]);
    badge->GetTextProperty()->SetBackgroundOpacity(0.75);
    badge->GetTextProperty()->SetFrame(1);
    badge->GetTextProperty()->SetFrameWidth(1);
    badge->GetTextProperty()->SetFrameColor(kAccent[0], kAccent[1], kAccent[2]);
    place(badge, 0.978, 0.972);
    // kratke poruke dolje na sredini
    styleText(toast->GetTextProperty(), 15, kText);
    toast->GetTextProperty()->SetJustificationToCentered();
    toast->GetTextProperty()->SetBackgroundColor(kPanel[0], kPanel[1], kPanel[2]);
    toast->GetTextProperty()->SetBackgroundOpacity(0.80);
    toast->GetTextProperty()->SetFrame(1);
    toast->GetTextProperty()->SetFrameColor(0.30, 0.34, 0.45);
    place(toast, 0.5, 0.115);
    toast->SetVisibility(0);
    // pomoc (H)
    styleText(helpPanel->GetTextProperty(), 15, kText);
    helpPanel->GetTextProperty()->SetFontFamilyToCourier();
    helpPanel->GetTextProperty()->SetJustificationToCentered();
    helpPanel->GetTextProperty()->SetVerticalJustificationToCentered();
    helpPanel->GetTextProperty()->SetBackgroundColor(kPanel[0], kPanel[1], kPanel[2]);
    helpPanel->GetTextProperty()->SetBackgroundOpacity(0.88);
    helpPanel->GetTextProperty()->SetFrame(1);
    helpPanel->GetTextProperty()->SetFrameColor(kAccent[0], kAccent[1], kAccent[2]);
    helpPanel->GetTextProperty()->SetLineSpacing(1.15);
    helpPanel->SetInput(kHelpText);
    place(helpPanel, 0.5, 0.52);
    helpPanel->SetVisibility(0);
    // jedan red dolje desno: kako do pomoci
    styleText(hint->GetTextProperty(), 12, dimCol);
    hint->GetTextProperty()->SetJustificationToRight();
    hint->SetInput("H  pomoc   |   Space  play   |   V  video   G  GIF   S  slika");
    place(hint, 0.978, 0.085);

    for (vtkTextActor* a : {title.Get(), status.Get(), badge.Get(), toast.Get(), helpPanel.Get(), hint.Get()})
        ren->AddViewProp(a);
    if (opt.offscreen) { hint->SetVisibility(0); badge->SetVisibility(0); }
    updateHudVisibility();
}

void Viewer::Impl::updateHudVisibility()
{
    const bool on = hudOn;
    title->SetVisibility(on);
    status->SetVisibility(on);
    const bool ui = on && !recording && !opt.offscreen;
    badge->SetVisibility(ui && badge->GetInput() && *badge->GetInput());
    hint->SetVisibility(ui);
    helpPanel->SetVisibility(ui && helpOn);
    if (!ui) toast->SetVisibility(0);
    if (slider) slider->SetEnabled(ui ? 1 : 0);
}

void Viewer::Impl::buildSlider()
{
    sliderRep = vtkSmartPointer<vtkSliderRepresentation2D>::New();
    sliderRep->SetMinimumValue(0.0);
    sliderRep->SetMaximumValue(1.0);
    sliderRep->SetValue(0.0);
    sliderRep->GetPoint1Coordinate()->SetCoordinateSystemToNormalizedDisplay();
    sliderRep->GetPoint1Coordinate()->SetValue(0.022, 0.045);
    sliderRep->GetPoint2Coordinate()->SetCoordinateSystemToNormalizedDisplay();
    sliderRep->GetPoint2Coordinate()->SetValue(0.978, 0.045);
    sliderRep->SetSliderLength(0.010);
    sliderRep->SetSliderWidth(0.022);
    sliderRep->SetTubeWidth(0.004);
    sliderRep->SetEndCapLength(0.0);
    sliderRep->SetEndCapWidth(0.0);
    sliderRep->ShowSliderLabelOff();
    sliderRep->GetTubeProperty()->SetColor(0.26, 0.29, 0.38);
    sliderRep->GetSliderProperty()->SetColor(kAccent[0], kAccent[1], kAccent[2]);
    sliderRep->GetSelectedProperty()->SetColor(1.0, 0.82, 0.45);
    sliderRep->GetCapProperty()->SetColor(0.26, 0.29, 0.38);

    slider = vtkSmartPointer<vtkSliderWidget>::New();
    slider->SetInteractor(iren);
    slider->SetRepresentation(sliderRep);
    slider->SetAnimationModeToJump();
    slider->EnabledOn();
    vtkNew<vtkCallbackCommand> moved;
    moved->SetCallback(&Impl::onSliderMoved);
    moved->SetClientData(this);
    slider->AddObserver(vtkCommand::StartInteractionEvent, moved);
    slider->AddObserver(vtkCommand::InteractionEvent, moved);
    slider->AddObserver(vtkCommand::EndInteractionEvent, moved);
}

void Viewer::Impl::onTimer(vtkObject*, unsigned long, void* self, void*)
{
    auto* d = static_cast<Impl*>(self);
    if (d->cb.onTick) d->cb.onTick();
}

void Viewer::Impl::onSliderMoved(vtkObject*, unsigned long event, void* self, void*)
{
    auto* d = static_cast<Impl*>(self);
    if (event == vtkCommand::StartInteractionEvent) d->sliderDragging = true;
    if (event == vtkCommand::EndInteractionEvent) d->sliderDragging = false;
    if (d->sliderCount <= 0 || !d->cb.onSlider) return;
    const int idx = static_cast<int>(std::lround(d->sliderRep->GetValue()));
    d->cb.onSlider(std::clamp(idx, 0, d->sliderCount - 1));
}

void Viewer::showFrame(const std::vector<float>& c, const std::vector<float>& theta)
{
    Impl& d = *d_;
    const std::size_t nc = static_cast<std::size_t>(d.n) * d.n * d.n;
    if (c.size() != nc) return;
    std::memcpy(d.cArr->GetPointer(0), c.data(), nc * sizeof(float));
    d.cArr->Modified();
    const bool hasTheta = d.style.fire && theta.size() == nc;
    if (d.style.fire) {
        if (hasTheta) std::memcpy(d.thetaArr->GetPointer(0), theta.data(), nc * sizeof(float));
        else d.thetaArr->FillValue(0.0f);
        d.thetaArr->Modified();
    }
    d.cells->Modified();
    d.c2p->Update();
    vtkImageData* pts = vtkImageData::SafeDownCast(d.c2p->GetOutput());
    if (!pts) return;

    // Dim izlazi kroz zid x = 1 (S7, S8): od x = fadeOutletX do zida se postepeno prozire (samo prikaz), isto kao
    // fade_x u viz/render_zmaj_cajnik.py. Mijenja se samo izlaz c2p (tacke), ne podaci simulacije.
    if (d.style.fadeOutletX > 0.0 && d.style.fadeOutletX < 1.0) {
        if (auto* pcf = vtkFloatArray::SafeDownCast(pts->GetPointData()->GetArray("c"))) {
            int    dims[3];
            double org[3], sp[3];
            pts->GetDimensions(dims);
            pts->GetOrigin(org);
            pts->GetSpacing(sp);
            std::vector<float> fade(static_cast<std::size_t>(std::max(dims[0], 1)));
            for (int i = 0; i < dims[0]; ++i) {
                const double x = org[0] + sp[0] * i;
                double t = std::clamp((1.0 - x) / (1.0 - d.style.fadeOutletX), 0.0, 1.0);
                fade[static_cast<std::size_t>(i)] = static_cast<float>(t * t * (3.0 - 2.0 * t));
            }
            float* p = pcf->GetPointer(0);
            const vtkIdType np = pcf->GetNumberOfTuples();
            for (vtkIdType k = 0; k < np; ++k) p[k] *= fade[static_cast<std::size_t>(k % dims[0])];
            pcf->Modified();
        }
    }

    if (d.style.fire) {
        // Kao Smoke.load u viz/render_zmaj_cajnik.py: f = smoothstep(start, full, theta / (c + 0.02) / ratio),
        // vatra = c * f, dim = c * (1 - f). Svjez dim (visoka theta po kolicini dima) je vatra.
        auto* pc = vtkFloatArray::SafeDownCast(pts->GetPointData()->GetArray("c"));
        auto* pt = vtkFloatArray::SafeDownCast(pts->GetPointData()->GetArray("theta"));
        const vtkIdType np = pc ? pc->GetNumberOfTuples() : 0;
        d.fireArr->SetNumberOfTuples(np);
        d.smokeArr->SetNumberOfTuples(np);
        const FireParams& fp = d.opt.fire;
        for (vtkIdType i = 0; i < np; ++i) {
            const double cv = pc->GetValue(i);
            double f = 0.0;
            if (pt && hasTheta) {
                const double age = pt->GetValue(i) / (cv + 0.02) / fp.ratio;
                f = std::clamp((age - fp.start) / (fp.full - fp.start), 0.0, 1.0);
                f = f * f * (3.0 - 2.0 * f);
            }
            d.fireArr->SetValue(i, static_cast<float>(cv * f));
            d.smokeArr->SetValue(i, static_cast<float>(cv * (1.0 - f)));
        }
        d.fireArr->Modified();
        d.smokeArr->Modified();
        if (d.fireLight && d.style.fireLightLevel < 0.0) {
            // jacina prati kolicinu vatre u frameu (izgladjen maksimum, da prvi frameovi bez vatre ne pojacaju ostale)
            double amount = 0.0;
            const float* fv = d.fireArr->GetPointer(0);
            for (vtkIdType i = 0; i < np; ++i) amount += fv[i];
            d.firePeak = std::max({d.firePeak * 0.995, amount, 1e-6});
            const double level = std::min(1.0, amount / d.firePeak);
            d.fireLight->SetIntensity(d.fireOn ? 0.55 + 1.25 * level : 0.0);
        }
        pts->GetPointData()->AddArray(d.fireArr);
        pts->GetPointData()->AddArray(d.smokeArr);
    }

    for (auto& L : d.layers) {
        L.image->ShallowCopy(pts);
        L.image->GetPointData()->SetActiveScalars(L.array.c_str());
        L.image->Modified();
        if (!d.volumesAdded) d.ren->AddVolume(L.volume);
    }
    d.volumesAdded = true;
}

void Viewer::setModelTime(double t)
{
    Impl& d = *d_;
    if (d.anim.empty() || t == d.animTime) return;
    d.anim.positionsAt(t, d.animBuf);
    std::memcpy(d.animPts->GetVoidPointer(0), d.animBuf.data(), d.animBuf.size() * sizeof(float));
    d.animPts->Modified();
    d.animTime = t;
}

bool Viewer::hasAnimatedModel() const { return !d_->anim.empty(); }

// --- HUD ---
void Viewer::setTitle(const std::string& text) { d_->title->SetInput(text.c_str()); }
void Viewer::setStatus(const std::string& text) { d_->status->SetInput(text.c_str()); }

void Viewer::setBadge(PlayBadge b, const std::string& text)
{
    Impl& d = *d_;
    const double* col = kText;
    static constexpr double kLive[3] = {0.45, 0.85, 0.55}, kRec[3] = {1.0, 0.35, 0.35};
    switch (b) {
        case PlayBadge::Live: col = kLive; break;
        case PlayBadge::Play: col = kAccent; break;
        case PlayBadge::Pause: col = kDim; break;
        case PlayBadge::Rec: col = kRec; break;
        case PlayBadge::None: break;
    }
    d.badge->GetTextProperty()->SetColor(col[0], col[1], col[2]);
    d.badge->GetTextProperty()->SetFrameColor(col[0], col[1], col[2]);
    d.badge->SetInput(b == PlayBadge::None ? "" : ("  " + text + "  ").c_str());
    d.updateHudVisibility();
}

void Viewer::setToast(const std::string& text)
{
    Impl& d = *d_;
    d.toast->SetInput(("  " + text + "  ").c_str());
    d.toast->SetVisibility(!text.empty() && d.hudOn && !d.recording && !d.opt.offscreen ? 1 : 0);
}

void Viewer::toggleHelp()
{
    d_->helpOn = !d_->helpOn;
    d_->updateHudVisibility();
}

void Viewer::setHudVisible(bool on)
{
    d_->hudOn = on;
    d_->updateHudVisibility();
}

bool Viewer::hudVisible() const { return d_->hudOn; }

void Viewer::setRecording(bool on)
{
    d_->recording = on;
    d_->updateHudVisibility();
}

void Viewer::setSlider(int count, int current)
{
    Impl& d = *d_;
    d.sliderCount = count;
    if (!d.sliderRep || d.sliderDragging) return;
    d.sliderRep->SetMaximumValue(std::max(1, count - 1));
    d.sliderRep->SetValue(std::max(0, current));
}

// --- scena ---
void Viewer::setPaintMode(bool on)
{
    d_->paint = on;
    if (d_->appStyle) {
        d_->appStyle->paint = on;
        if (!on) d_->appStyle->painting = false;
    }
    if (!on && d_->brushActor) d_->brushActor->SetVisibility(0);
}

bool Viewer::paintMode() const
{
    return d_->paint;
}

bool Viewer::displayToWorld(int x, int y, double out[3]) const
{
    vtkRenderer* ren = d_->ren;
    double f[3];
    ren->GetActiveCamera()->GetFocalPoint(f);
    ren->SetWorldPoint(f[0], f[1], f[2], 1.0);
    ren->WorldToDisplay();
    const double depth = ren->GetDisplayPoint()[2];   // dubina ravni kroz fokus
    ren->SetDisplayPoint(x, y, depth);
    ren->DisplayToWorld();
    const double* w = ren->GetWorldPoint();
    if (w[3] == 0.0) return false;
    for (int i = 0; i < 3; ++i) out[i] = w[i] / w[3];
    return true;
}

void Viewer::setBrushMarker(bool visible, const double pos[3], double radius)
{
    Impl& d = *d_;
    if (!d.brushActor) {
        d.brushSphere = vtkSmartPointer<vtkSphereSource>::New();
        d.brushSphere->SetThetaResolution(24);
        d.brushSphere->SetPhiResolution(16);
        vtkNew<vtkPolyDataMapper> m;
        m->SetInputConnection(d.brushSphere->GetOutputPort());
        d.brushActor = vtkSmartPointer<vtkActor>::New();
        d.brushActor->SetMapper(m);
        d.brushActor->GetProperty()->SetColor(kAccent[0], kAccent[1], kAccent[2]);
        d.brushActor->GetProperty()->SetOpacity(0.25);
        d.brushActor->GetProperty()->LightingOff();
        d.ren->AddActor(d.brushActor);
    }
    d.brushActor->SetVisibility(visible ? 1 : 0);
    if (visible) {
        d.brushSphere->SetCenter(pos[0], pos[1], pos[2]);
        d.brushSphere->SetRadius(radius);
    }
}

bool Viewer::toggleBox()
{
    const bool on = !d_->boxActor->GetVisibility();
    d_->boxActor->SetVisibility(on);
    return on;
}

bool Viewer::toggleFloor()
{
    if (d_->floorActors.empty()) return false;
    const bool on = !d_->floorActors.front()->GetVisibility();
    for (auto& a : d_->floorActors) a->SetVisibility(on);
    return on;
}

bool Viewer::toggleModel()
{
    if (d_->modelActors.empty()) return false;
    const bool on = !d_->modelActors.front()->GetVisibility();
    for (auto& a : d_->modelActors) a->SetVisibility(on);
    return on;
}

bool Viewer::toggleFire()
{
    if (!d_->style.fire) return false;
    d_->fireOn = !d_->fireOn;
    d_->applyOpacity();
    if (d_->fireLight && !d_->fireOn) d_->fireLight->SetIntensity(0.0);   // vrati se sa sljedecim frameom
    if (d_->fireLight && d_->fireOn && d_->style.fireLightLevel >= 0.0) d_->fireLight->SetIntensity(d_->style.fireLightLevel);
    return d_->fireOn;
}

void Viewer::setDensity(double v)
{
    d_->densityMul = std::clamp(v, 0.1, 8.0);
    d_->applyOpacity();
}

double Viewer::density() const { return d_->densityMul; }

void Viewer::cameraPreset(int i)
{
    resetCamera();
    vtkCamera* cam = d_->ren->GetActiveCamera();
    switch (i) {
        case 2: cam->Azimuth(-65.0); break;
        case 3: cam->Azimuth(65.0); break;
        case 4:
            cam->Elevation(52.0);
            cam->OrthogonalizeViewUp();
            break;
        default: break;
    }
    d_->ren->ResetCameraClippingRange();
}

void Viewer::orbit(double degrees)
{
    vtkCamera* cam = d_->ren->GetActiveCamera();
    // oko vertikalne ose kroz fokus (Azimuth vrti oko "view up", koji je poslije rotacije misem kos)
    double p[3], f[3];
    cam->GetPosition(p);
    cam->GetFocalPoint(f);
    const double a = degrees * 3.141592653589793 / 180.0, ca = std::cos(a), sa = std::sin(a);
    const double dx = p[0] - f[0], dy = p[1] - f[1];
    cam->SetPosition(f[0] + ca * dx - sa * dy, f[1] + sa * dx + ca * dy, p[2]);
    cam->SetViewUp(0.0, 0.0, 1.0);
    d_->ren->ResetCameraClippingRange();
}

void Viewer::render()
{
    d_->ren->ResetCameraClippingRange();
    d_->win->Render();
}

bool Viewer::savePng(const std::string& path)
{
    render();
    vtkNew<vtkWindowToImageFilter> grab;
    grab->SetInput(d_->win);
    grab->ReadFrontBufferOff();
    grab->Update();
    vtkNew<vtkPNGWriter> writer;
    writer->SetFileName(path.c_str());
    writer->SetInputConnection(grab->GetOutputPort());
    writer->Write();
    return writer->GetErrorCode() == 0;
}

bool Viewer::grabRgb(std::vector<std::uint8_t>& rgb, int& width, int& height)
{
    render();
    vtkNew<vtkWindowToImageFilter> grab;
    grab->SetInput(d_->win);
    grab->SetInputBufferTypeToRGB();
    grab->ReadFrontBufferOff();
    grab->Update();
    vtkImageData* img = grab->GetOutput();
    int dims[3];
    img->GetDimensions(dims);
    auto* arr = vtkUnsignedCharArray::SafeDownCast(img->GetPointData()->GetScalars());
    if (!arr || arr->GetNumberOfComponents() != 3) return false;
    width = dims[0];
    height = dims[1];
    rgb.resize(static_cast<std::size_t>(width) * height * 3);
    const std::uint8_t* src = arr->GetPointer(0);
    const std::size_t   row = static_cast<std::size_t>(width) * 3;
    for (int y = 0; y < height; ++y)   // VTK: prvi red je dolje
        std::memcpy(&rgb[static_cast<std::size_t>(y) * row], src + static_cast<std::size_t>(height - 1 - y) * row, row);
    return true;
}

bool Viewer::grabJpeg(std::vector<std::uint8_t>& jpeg, int quality)
{
    render();
    vtkNew<vtkWindowToImageFilter> grab;
    grab->SetInput(d_->win);
    grab->SetInputBufferTypeToRGB();
    grab->ReadFrontBufferOff();
    vtkNew<vtkJPEGWriter> writer;
    writer->SetInputConnection(grab->GetOutputPort());
    writer->SetQuality(std::clamp(quality, 10, 100));
    writer->ProgressiveOff();
    writer->WriteToMemoryOn();
    writer->Write();
    vtkUnsignedCharArray* out = writer->GetResult();
    if (!out || out->GetNumberOfTuples() == 0) return false;
    jpeg.assign(out->GetPointer(0), out->GetPointer(0) + out->GetNumberOfTuples());
    return true;
}

void Viewer::resetCamera()
{
    vtkCamera* cam = d_->ren->GetActiveCamera();
    cam->SetPosition(d_->style.camPos);
    cam->SetFocalPoint(d_->style.camFocal);
    cam->SetViewUp(0.0, 0.0, 1.0);
    cam->SetViewAngle(d_->style.viewAngle);
    d_->ren->ResetCameraClippingRange();
}

void Viewer::run(const Callbacks& cb)
{
    Impl& d = *d_;
    d.cb = cb;
    d.iren = vtkSmartPointer<vtkRenderWindowInteractor>::New();
    vtkNew<AppStyle> style;
    style->onKey = cb.onKey;
    style->paint = d.paint;
    d.appStyle = style.GetPointer();
    if (cb.onPaint) {
        auto onPaint = cb.onPaint;
        Viewer* self = this;
        style->onPaintPx = [self, onPaint](int phase, int x, int y) {
            double w[3];
            if (self->displayToWorld(x, y, w)) onPaint(phase, w[0], w[1], w[2]);
        };
    }
    d.iren->SetInteractorStyle(style);
    d.iren->SetRenderWindow(d.win);
    d.iren->Initialize();
    d.buildSlider();
    d.updateHudVisibility();
    vtkNew<vtkCallbackCommand> timer;
    timer->SetCallback(&Impl::onTimer);
    timer->SetClientData(&d);
    d.iren->AddObserver(vtkCommand::TimerEvent, timer);
    d.iren->CreateRepeatingTimer(16);
    render();
    d.iren->Start();
}

void Viewer::quit()
{
    if (d_->iren) d_->iren->TerminateApp();
}
