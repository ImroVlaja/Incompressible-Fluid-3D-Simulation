#pragma once

#include <string>
#include <vector>

// S5 (kap tinte) je samo za vizualizaciju i nije dio specifikacije; isto vazi za S6-S18.
// S15 vulkan, S16 svijece, S17 zmaj napada dvorac, S18 krvni sud sa suzenjem (stenoza).
enum class ScenarioId { S0, S1, S2, S3, S4, S5, S6, S7, S8, S9, S10, S11, S12, S13, S14, S15, S16, S17, S18 };

struct Sphere {
    double cx = 0.0, cy = 0.0, cz = 0.0;  // [m]
    double r = 0.0;                       // [m]

    bool contains(double x, double y, double z) const {
        const double dx = x - cx, dy = y - cy, dz = z - cz;
        return dx * dx + dy * dy + dz * dz <= r * r;
    }
};

enum class AdvectionScheme { SemiLagrange, MacCormack };

// Iteracija za pritisak. Spec. 2.7 propisuje Jacobijevu (isti posao u svim implementacijama, pa je
// poredjenje serial/omp/gpu posten?). RedBlack je izvan specifikacije: Gauss-Seidel/SOR sa crno-crvenim
// redoslijedom, u mjestu, koji konvergira znatno brze po iteraciji.
enum class PressureSolver { Jacobi, RedBlack };

// Nacin na koji se mreza prepreke prenosi na MAC mrezu.
//   Voxel:    celija je cvrsta ako joj je centar unutar mreze (isto pravilo kao za kuglu u spec. 2.9)
//   Fraction: svaka stranica dobije udio otvorene povrsine a u [0,1] (djelimicne stranice); divergencija
//             i Laplasijan pritiska koriste te udjele, pa povrs ne mora pratiti ivice celija
enum class MeshMode { Voxel, Fraction };

// Prepreka zadana trouglastom mrezom (izvan specifikacije; zamjenjuje kuglu `obstacle`).
struct MeshObstacle {
    std::string path;                      // fajl (.stl, .obj) ili "builtin:sphere|box|cylinder|cone|tree"
    double      cx = 0.5, cy = 0.5, cz = 0.5;   // centar ogradjujuceg kvadra [m]
    double      size = 0.3;                // najveca dimenzija ogradjujuceg kvadra [m]
    double      rotZDeg = 0.0;             // rotacija oko ose z [stepeni]
    bool        yUp = false;               // model ima y kao "gore" (vecina OBJ/glTF modela)
    MeshMode    mode = MeshMode::Fraction;
    int         samples = 3;               // podjela svake celije po osi za racun udjela (neparan broj)
    float       minFraction = 0.02f;       // udjeli ispod ove vrijednosti smatraju se zatvorenim
    // true: tacke fajla su vec u koordinatama simulacije, pa se cx, cy, cz, size, rotZDeg i yUp ne primjenjuju
    // (animirana prepreka: svaki uzorak ima drugi ogradjujuci kvadar, pa bi ga skaliranje pomjeralo).
    bool        placed = false;
    // Razvlacenje po z oko cz poslije skaliranja (npr. ugradjeni cilindar precnika size postaje stub visine
    // size * stretchZ, S13). 1 = bez promjene.
    double      stretchZ = 1.0;
    // Isto po x i y (zid dvorca u S17: ugradjena kocka postaje kvadar size*stretchX x size*stretchY x size*stretchZ).
    double      stretchX = 1.0;
    double      stretchY = 1.0;
};

// Aerotunel (S13; izvan specifikacije): zrak ulazi kroz zid x = 0 i izlazi kroz zid x = 1 brzinom U(t)
// (smoothstep od 0 do speed za rampTime), ostali zidovi su klizni. Ulaz i izlaz su jednaki, pa je problem pritiska
// (Neumann na svim zidovima) i dalje saglasan. Na ulazu se dodaju pruge boje (c = 1) na razmaku dyeSpacing po y,
// debljine dyeWidth, u sloju |z - 0.5| < dyeHalfDepth, kao dimne niti u pravom aerotunelu.
struct WindTunnel {
    bool  enabled = false;
    float speed = 1.0f;          // [m/s]
    float rampTime = 0.3f;       // [s]
    float dyeSpacing = 0.0625f;  // [m]
    float dyeWidth = 0.016f;     // [m]
    float dyeHalfDepth = 0.12f;  // [m]
    // Naleti vjetra (S7, S8): U(t) se mnozi istom funkcijom kao naleti izvora (GaussianSource::gustAmplitude),
    // max(0, 1 + A (0.55 sin(2 pi f t) + 0.30 sin(2 pi 2.13 f t + 1.7) + 0.15 sin(2 pi 4.37 f t + 4.1))).
    // Ulaz i izlaz se mijenjaju zajedno, pa problem pritiska ostaje saglasan. 0 = stalna brzina (S13).
    float gustAmplitude = 0.0f;  // relativno
    float gustFrequency = 0.2f;  // [Hz]
    // Profil vjetra po visini (S7, S8): U(z) = U * min(1, max(0, z - profileBase) / profileHeight)^profileExponent,
    // kao prizemni sloj na otvorenom (pri tlu skoro mirno, iznad drveca puna brzina). Isti profil na ulazu i izlazu,
    // pa je protok kroz oba zida isti. profileHeight = 0: ista brzina na svim visinama (S13).
    float profileHeight = 0.0f;  // [m]
    float profileBase = 0.0f;    // [m], visina tla
    float profileExponent = 0.3f;
    // Sonda za frekvenciju odvajanja vrtloga (v u tacki iza prepreke), fluid_serial --probe.
    double probeX = 0.6, probeY = 0.5, probeZ = 0.5;
    // Kasni pocetak (S16: nalet vjetra ugasi svijece): do startTime je brzina 0 (zatvorena kutija), pa raste za
    // rampTime. 0 = od pocetka (S7, S8, S13).
    float startTime = 0.0f;      // [s]
    // Otkucaji srca (S18, krv kroz arteriju): U(t) se mnozi sa heartBase + (1 - heartBase) * talas(t), gdje je talas
    // sistolni vrh (1) i manji dikrotski vrh u svakom otkucaju, frekvencije heartRate. 0 = stalan tok.
    float heartRate = 0.0f;      // [Hz] (1.2 Hz = 72 otkucaja u minuti)
    float heartBase = 0.3f;      // dijastolni (najmanji) udio brzine
};

// Animirana prepreka i izvor koji prati usta (S12; izvan specifikacije). Podatke pravi
// tools/prepare_fatalis.py: folder sa kolizija_NNNN.stl (zatvorena mreza za svaki uzorak, vec u koordinatama
// simulacije), usta.csv (polozaj izvora, smjer usta i otvorenost po uzorku) i meta.txt (uzorak_dt).
// Folder je onaj u kojem je cfg.mesh.path (prvi uzorak), pa se putanja razrjesava kao i za obicnu mrezu.
struct AnimatedModel {
    bool  enabled = false;
    float mouthSpeed = 1.2f;   // [m/s] ciljna brzina mlaza duz ose usta pri potpuno otvorenim ustima
    // Dotok dima/toplote i brzina mlaza rastu glatko (smoothstep) od 0 pri otvorenosti openStart do punih pri openFull.
    float openStart = 0.15f;
    float openFull = 0.55f;
    // Nalet vatre kad se usta prvi put otvore (otvorenost predje (openStart + openFull) / 2): dotok toplote se mnozi
    // sa 1 + burstGain * b, dima sa 1 + burstSmoke * b, brzina mlaza sa 1 + burstSpeed * b, gdje
    // b = exp(-(t - t0) / burstTime) pada od 1 ka 0. Vise toplote po kolicini dima = vatra u prikazu (FireParams),
    // a vise dima = gusci (vidljiviji) plamen, pa dah krene kao jak plamen i prede u dim.
    float burstGain = 0.0f;
    float burstSmoke = 0.0f;
    float burstSpeed = 0.0f;
    float burstTime = 0.7f;   // [s]
};

struct SimConfig {
    ScenarioId  id = ScenarioId::S0;
    std::string name = "S0";

    int   n = 32;          // N: broj celija po osi, h = 1/N
    float dt = 0.005f;     // [s], fiksan u svim scenarijima (spec. 2.9)
    int   steps = 200;
    int   exportEvery = 10;    // podrazumijevani --export-every
    bool  vizOnly = false;     // scenarij postoji samo za vizualizaciju (S5)
    float rho = 1.2f;      // [kg/m^3]

    int   jacobiIters = 80;              // K
    float tolerance = 1e-3f;             // relativni rezidual
    // false: tacno K iteracija, da sve implementacije rade isti posao (mjerenje brzine);
    // true: iteracije do tolerance (provjera tacnosti), spec. 2.7
    bool  pressureToTolerance = false;
    int   maxPressureIters = 5000;
    PressureSolver pressureSolver = PressureSolver::Jacobi;
    float sorOmega = 1.0f;               // samo RedBlack: 1 = Gauss-Seidel, (1, 2) = SOR

    int   diagnosticsEvery = 10;  // 0 = iskljuceno

    // fz = b * c (S1, S2, S4) ili fz = -alpha * c + beta * theta (S3), formula (4)
    float buoyancyB = 0.0f;        // [m/s^2]
    bool  useTemperature = false;
    float alpha = 0.0f;            // [m/s^2]
    float beta = 0.0f;             // [m/s^2]
    float coolingK = 0.0f;         // [1/s]

    bool   hasSource = false;
    Sphere source;
    bool   hasObstacle = false;
    Sphere obstacle;
    bool         hasMesh = false;   // ako je true, mreza zamjenjuje kuglu (hasObstacle se ne koristi)
    MeshObstacle mesh;
    AnimatedModel animation;        // uz hasMesh: prepreka i izvor se mijenjaju kroz vrijeme (S12)
    WindTunnel    tunnel;           // ulaz/izlaz kroz zidove x (S13)

    // Izvan specifikacije (sve iskljuceno u S0-S4, ukljucuje se sa --viz).
    AdvectionScheme velocityAdvection = AdvectionScheme::SemiLagrange;
    AdvectionScheme scalarAdvection = AdvectionScheme::SemiLagrange;   // c i theta
    float           vorticityEps = 0.0f;  // 0 = iskljuceno
    // Ni semi-Lagrange ni MacCormack ne cuvaju kolicinu dima (izmjereno u S5 na 32^3 za 200 koraka:
    // SL gubi oko 24 %, MacCormack dodaje 30-60 %), pa se c i theta poslije advekcije skaliraju
    // na kolicinu prije advekcije.
    bool            conserveScalarMass = false;

    // Gaussov izvor umjesto kugle sa c = 1: c += g * rate * dt * (1 + sum), g = exp(-(r/sigma)^2).
    // Tvrda kugla sa c = 1 u svakom koraku daje glatku cijev konstantne debljine; meki rub,
    // sum i pulsiranje daju neravnine iz kojih rastu vrtlozi.
    struct GaussianSource {
        bool   enabled = false;
        double cx = 0.5, cy = 0.5, cz = 0.15;   // [m]
        float  sigma = 0.04f;                    // [m]
        float  smokeRate = 0.0f;                 // [1/s]
        float  thetaRate = 0.0f;                 // [1/s], samo uz useTemperature
        float  inflowSpeed = 0.0f;               // [m/s], ciljna w u izvoru (negativno = prema dolje)
        float  inflowU = 0.0f;                   // [m/s], ciljna u (po x) u izvoru
        float  inflowV = 0.0f;                   // [m/s], ciljna v (po y) u izvoru
        float  noiseAmplitude = 0.0f;            // relativno, npr. 0.2 = +-20 %
        float  pulseAmplitude = 0.0f;            // relativno
        float  pulseFrequency = 0.0f;            // [Hz]
        float  activeUntil = 1e30f;              // [s]; poslije toga izvor ne radi (kap tinte)
        // [s]; prije toga izvor ne radi (S15 erupcija, S16 svijece se pale jedna po jedna). rampTime se tada
        // racuna od activeFrom. 0 = od pocetka.
        float  activeFrom = 0.0f;
        // Postepeni start: dotok dima, toplote i ciljna brzina rastu od 0 do punih vrijednosti glatko
        // (smoothstep) za rampTime sekundi. 0 = iskljuceno (izvor radi punom snagom od prvog koraka).
        float  rampTime = 0.0f;                  // [s]
        // true: pulsiranje mijenja i ciljnu brzinu (dah u naletima), ne samo kolicinu dima i toplote.
        bool   pulseInflow = false;
        // Usmjereni mlaz (jetLength > 0): ciljna brzina se ne zadaje samo u Gaussovom oblaku oko izvora, nego i
        // duz ose mlaza (smjer = (inflowU, inflowV, inflowSpeed)) na duzini jetLength; tezina opada od 1 na izvoru
        // do 0 na kraju (kosinus), a sirina raste od sigma do sigma * (1 + jetSpread). Dim se i dalje dodaje samo
        // oko izvora. Bez ovoga na gruboj mrezi (N = 64) numericka difuzija uzak mlaz za par cm pretvori u loptu.
        float  jetLength = 0.0f;                 // [m]
        float  jetSpread = 1.0f;
        // Nepravilni naleti (gustAmplitude > 0): dotok dima, toplote i ciljna brzina se mnoze sa
        //   max(0, 1 + A (0.55 sin(2 pi f t) + 0.30 sin(2 pi 2.13 f t + 1.7) + 0.15 sin(2 pi 4.37 f t + 4.1))).
        // Tri nesamjerljive frekvencije: naleti nisu periodicni kao pulseAmplitude, pa mlaz dobije zadebljanja i
        // vrtlozne prstenove razlicite velicine umjesto pravilne cijevi. Zavisi samo od vremena (uniform za GPU).
        float  gustAmplitude = 0.0f;             // relativno
        float  gustFrequency = 1.0f;             // [Hz], osnovna frekvencija
        // Njihanje mlaza (wobbleAngle > 0): smjer ciljne brzine se sporo i nepravilno naginje od ose izvora
        // (do ~wobbleAngle radijana, u dva okomita smjera razlicitim frekvencijama), kao dah ili para koju
        // pomjera zrak u sobi. Velicina brzine ostaje ista; tada se zadaju sve tri komponente brzine.
        float  wobbleAngle = 0.0f;               // [rad]
        float  wobbleFrequency = 0.5f;           // [Hz]
        unsigned seed = 1;
    } gaussian;

    // Dodatni Gaussovi izvori (izvan specifikacije), svaki sa svojim vremenom paljenja i gasenja (activeFrom,
    // activeUntil): erupcija vulkana (S15), plamen i dim svake svijece (S16), vatra na dvorcu (S17). Radi i bez
    // glavnog izvora (hasSource); u fazi izvora se primjenjuju poslije glavnog, redom iz liste.
    std::vector<GaussianSource> extraSources;
    // Dodatne prepreke uz cfg.mesh (uz hasMesh): sve se spoje u jednu mrezu prije prenosa na MAC mrezu (preklapanje
    // ne smeta, vidi MeshVoxelizer). Uz animirani model (S17) se dodaju svakom uzorku, pa dvorac stoji, a zmaj se mice.
    std::vector<MeshObstacle> extraMeshes;

    // Nivo vode (samo vizualizacija: S4 uz --viz / fluid_app, S5): posuda nije puna do vrha, nego do waterLevel [m];
    // celije iznad su zrak i za rjesavac su cvrste (poklopac). Mirna povrsina vode se za ovo strujanje ponasa
    // priblizno kao zid bez trenja, a slobodna povrsina (talasi) se ne simulira. 0 = posuda puna (specifikacija).
    double waterLevel = 0.0;

    // Blijedjenje dima: c *= (1 - smokeDecay * dt) u svakom koraku (para isparava, dim se razrijedi
    // ispod vidljivosti). 0 = iskljuceno; ne vazi za scenarije iz specifikacije.
    float smokeDecay = 0.0f;       // [1/s]
};

SimConfig makeScenario(ScenarioId id, int n);

// Izmjene samo za vizualizaciju (--viz); scenariji iz specifikacije ostaju netaknuti.
void applyVizSettings(SimConfig& cfg);

// Promjena jednog parametra po imenu (--set kljuc=vrijednost uz --viz), za podesavanje izgleda
// bez ponovnog prevodjenja. Kljucevi: vorticityEps, coolingK, buoyancyB, alpha, beta,
// velocityAdvection/scalarAdvection (sl|maccormack), gaussian (0/1), sigma, smokeRate,
// thetaRate, inflowSpeed, inflowU, inflowV, noise, pulseAmplitude, pulseFrequency, activeUntil, cx, cy, cz,
// rampTime, pulseInflow (0/1), jetLength, jetSpread, gustAmplitude, gustFrequency, wobbleAngle, wobbleFrequency,
// smokeDecay, conserveMass (0/1), mouthSpeed, openStart, openFull, burstGain, burstSmoke, burstSpeed, burstTime (S12),
// tunnelSpeed, dyeSpacing, dyeWidth (S13), windGust, windGustFrequency, windProfileHeight,
// windProfileExponent (S7, S8), waterLevel (S4 uz --viz, S5).
bool setConfigValue(SimConfig& cfg, const std::string& key, const std::string& value, std::string& error);

// Prihvata "S0".."S18", "s1" ili "1"; baca std::invalid_argument.
ScenarioId parseScenario(const std::string& s);

const char* scenarioName(ScenarioId id);
