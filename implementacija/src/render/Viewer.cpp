#include "render/Viewer.h"

#include <vtkActor.h>
#include <vtkActor2D.h>
#include <vtkCallbackCommand.h>
#include <vtkCamera.h>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkCellDataToPointData.h>
#include <vtkColorTransferFunction.h>
#include <vtkCommand.h>
#include <vtkCoordinate.h>
#include <vtkFloatArray.h>
#include <vtkGPUVolumeRayCastMapper.h>
#include <vtkImageData.h>
#include <vtkInteractorStyleTrackballCamera.h>
#include <vtkLight.h>
#include <vtkNew.h>
#include <vtkObjectFactory.h>
#include <vtkOutlineSource.h>
#include <vtkPNGWriter.h>
#include <vtkPiecewiseFunction.h>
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
#include <vtkTextActor.h>
#include <vtkTextProperty.h>
#include <vtkTransform.h>
#include <vtkTransformFilter.h>
#include <vtkVolume.h>
#include <vtkVolumeProperty.h>
#include <vtkWindowToImageFilter.h>
#include <vtkXMLPolyDataReader.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

namespace {

// Trackball kamera kao u ParaView-u; tasteri idu programu umjesto VTK precica (w = wireframe, s = surface...).
class AppStyle : public vtkInteractorStyleTrackballCamera {
public:
    static AppStyle* New();
    vtkTypeMacro(AppStyle, vtkInteractorStyleTrackballCamera);
    std::function<void(const std::string&)> onKey;
    void OnKeyPress() override
    {
        const char* sym = this->Interactor ? this->Interactor->GetKeySym() : nullptr;
        if (onKey && sym) onKey(sym);
    }
    void OnChar() override {}
};
vtkStandardNewMacro(AppStyle);

double maxExtent(const double b[6])
{
    return std::max({b[1] - b[0], b[3] - b[2], b[5] - b[4]});
}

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
        vtkSmartPointer<vtkImageData>        image;
        vtkSmartPointer<vtkGPUVolumeRayCastMapper> mapper;
        vtkSmartPointer<vtkVolume>           volume;
    };
    std::vector<Layer> layers;
    bool               volumesAdded = false;

    vtkNew<vtkTextActor> status, help;
    Callbacks            cb;

    void buildModel(const TriMesh& mesh);
    void buildVolumes();
    void buildLights();
    void buildText();
    void buildSlider();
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

    d_->ren->SetBackground(style.background);
    d_->ren->UseDepthPeelingOn();
    d_->win->AddRenderer(d_->ren);
    d_->win->SetSize(opt.width, opt.height);
    d_->win->SetMultiSamples(8);
    d_->win->SetAlphaBitPlanes(1);
    d_->win->SetWindowName("fluid_app");
    if (opt.offscreen) d_->win->SetOffScreenRendering(1);

    d_->buildModel(mesh);
    if (opt.box) {
        vtkNew<vtkOutlineSource> src;
        src->SetBounds(0, 1, 0, 1, 0, 1);
        vtkNew<vtkPolyDataMapper> m;
        m->SetInputConnection(src->GetOutputPort());
        vtkNew<vtkActor> a;
        a->SetMapper(m);
        a->GetProperty()->SetColor(0.55, 0.60, 0.75);
        a->GetProperty()->SetOpacity(0.6);
        a->GetProperty()->LightingOff();
        d_->ren->AddActor(a);
    }
    d_->buildVolumes();
    d_->buildLights();
    d_->buildText();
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
        vtkNew<vtkPiecewiseFunction> opacity;
        for (const auto& p : ls.opacity) opacity->AddPoint(p.x, p.a);
        vtkNew<vtkVolumeProperty> vp;
        vp->SetColor(color);
        vp->SetScalarOpacity(opacity);
        vp->SetInterpolationTypeToLinear();
        vp->SetShade(ls.shade ? 1 : 0);
        vp->SetAmbient(0.45);
        vp->SetDiffuse(0.7);
        vp->SetSpecular(0.0);
        vp->SetScalarOpacityUnitDistance(2.0 * h);
        Layer L;
        L.array = ls.array;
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
        light->SetIntensity(l[3]);
        light->SetAmbientColor(1.0, 1.0, 1.0);
        ren->AddLight(light);
    }
}

void Viewer::Impl::buildText()
{
    status->GetTextProperty()->SetFontSize(16);
    status->GetTextProperty()->SetColor(0.88, 0.90, 0.95);
    status->GetPositionCoordinate()->SetCoordinateSystemToNormalizedDisplay();
    status->GetPositionCoordinate()->SetValue(0.015, 0.955);
    status->GetTextProperty()->SetVerticalJustificationToTop();
    ren->AddViewProp(status);
    if (opt.offscreen) return;
    help->SetInput("Space play/pauza   <- -> frame   Home/End pocetak/uzivo   + - brzina   R kamera   S slika   Q izlaz");
    help->GetTextProperty()->SetFontSize(13);
    help->GetTextProperty()->SetColor(0.60, 0.64, 0.74);
    help->GetPositionCoordinate()->SetCoordinateSystemToNormalizedDisplay();
    help->GetPositionCoordinate()->SetValue(0.015, 0.095);
    ren->AddViewProp(help);
}

void Viewer::Impl::buildSlider()
{
    sliderRep = vtkSmartPointer<vtkSliderRepresentation2D>::New();
    sliderRep->SetMinimumValue(0.0);
    sliderRep->SetMaximumValue(1.0);
    sliderRep->SetValue(0.0);
    sliderRep->GetPoint1Coordinate()->SetCoordinateSystemToNormalizedDisplay();
    sliderRep->GetPoint1Coordinate()->SetValue(0.03, 0.05);
    sliderRep->GetPoint2Coordinate()->SetCoordinateSystemToNormalizedDisplay();
    sliderRep->GetPoint2Coordinate()->SetValue(0.97, 0.05);
    sliderRep->SetSliderLength(0.012);
    sliderRep->SetSliderWidth(0.03);
    sliderRep->SetTubeWidth(0.006);
    sliderRep->SetEndCapLength(0.004);
    sliderRep->SetEndCapWidth(0.03);
    sliderRep->ShowSliderLabelOff();
    sliderRep->GetTubeProperty()->SetColor(0.30, 0.33, 0.42);
    sliderRep->GetSliderProperty()->SetColor(0.95, 0.60, 0.20);
    sliderRep->GetSelectedProperty()->SetColor(1.0, 0.80, 0.40);
    sliderRep->GetCapProperty()->SetColor(0.45, 0.48, 0.58);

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

void Viewer::setStatus(const std::string& text) { d_->status->SetInput(text.c_str()); }

void Viewer::setSlider(int count, int current)
{
    Impl& d = *d_;
    d.sliderCount = count;
    if (!d.sliderRep || d.sliderDragging) return;
    d.sliderRep->SetMaximumValue(std::max(1, count - 1));
    d.sliderRep->SetValue(std::max(0, current));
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
    d.iren->SetInteractorStyle(style);
    d.iren->SetRenderWindow(d.win);
    d.iren->Initialize();
    d.buildSlider();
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
