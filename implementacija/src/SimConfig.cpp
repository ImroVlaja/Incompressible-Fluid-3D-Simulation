#include "SimConfig.h"

#include <cctype>
#include <stdexcept>

namespace {
constexpr float kRhoAir   = 1.2f;     // [kg/m^3]
constexpr float kRhoWater = 1000.0f;  // [kg/m^3]

// Tacka iz koordinata fajla modela u koordinate simulacije. Modeli zmaj.stl i cajnik.stl su pripremljeni
// (tools/prepare_zmaj_cajnik.py) tako da im je centar ogradjujuceg kvadra u ishodistu, najveca dimenzija 1,
// a z je osa "gore"; buildPlacedMesh() ih tada postavlja kao p_sim = centar + size * p_fajl (rotZDeg = 0).
struct Anchor {
    double x, y, z;
};
Anchor placeAnchor(const MeshObstacle& m, double lx, double ly, double lz) {
    return {m.cx + m.size * lx, m.cy + m.size * ly, m.cz + m.size * lz};
}

// S7 i S8: logorska vatra (models/logorska_vatra, tools/prepare_logorska_vatra.py; model "Camp fire" autora Joe sa
// Sketchfab-a, CC-BY-4.0, vidi models/camp_fire/license.txt): krug kamenja precnika 0.5 m sa pepelom, dva polusagorjela
// panja i grancicama. Kolizija (zatvoreni dijelovi modela) je vec u koordinatama simulacije; vatra je pri x ~ 0.37,
// uz vjetar od zida x = 0, pa dim ide preko kutije i izlazi kroz zid x = 1. Prikaz je kao kod animiranog zmaja:
// teksturisan model (sa "upecenim" zarom) i sumsko tlo oko vatre (models/logorska_vatra/prikaz.bin).
//   Vjetar: aerotunel kao u S13 (ulaz = izlaz kroz zidove x), bez pruga boje, sa sporim nepravilnim naletima
//   (tunnel.gust*) i prizemnim slojem (pri tlu slabiji); zbog izlaza dim napusta kutiju umjesto da se skuplja pod
//   plafonom kao u zatvorenoj sobi.
//   Vatra: Gaussov izvor iznad sredine zara (tezisni centar emisione teksture modela), tik iznad panjeva; treperenje
//   plamena su brzi nepravilni naleti (gustAmplitude) i njihanje (wobbleAngle). Odnos thetaRate / smokeRate = 24 / 28
//   kao kod zmaja, pa fluid_app i viz/render_zmaj_cajnik.py svjez, vruc dim crtaju kao vatru (theta / c), a ohladjen
//   kao dim.
//   S8 (smoldering = true): vatra tinja (vlazna drva): mnogo dima, malo toplote (theta / c ~ 0.47, zar bez plamena),
//   dim je tezi od zraka (alpha) i brzo se hladi; poslije t* ~ ln(beta * 0.47 / alpha) / coolingK se spusta i vjetar
//   ga vuce nisko preko tla.
// Sidro (ispis tools/prepare_logorska_vatra.py): sredina zara (0.3714, 0.4713); najvisa tacka mreze iznad nje
// (tanka grancica) z = 0.0635.
void setupCamp(SimConfig& cfg, bool smoldering) {
    cfg.vizOnly = true;
    cfg.rho = kRhoAir;
    cfg.useTemperature = true;
    cfg.hasMesh = true;
    cfg.mesh.path = "models/logorska_vatra/kolizija.stl";
    cfg.mesh.placed = true;         // tacke su vec u koordinatama simulacije
    // Izvor je u procjepu izmedju panjeva (na N = 64 drva su do z ~ 0.09 sa strane, a ispod sredine zara je pepeo),
    // pa plamen izlazi izmedju drva.
    const Anchor fire{ 0.3714, 0.4713, 0.045 };
    cfg.hasSource = true;
    cfg.source = Sphere{ fire.x, fire.y, fire.z, 0.03 };

    cfg.tunnel.enabled = true;
    cfg.tunnel.dyeSpacing = 0.0f;   // bez pruga boje
    cfg.tunnel.rampTime = 1.5f;     // vjetar se digne postepeno, dok se vatra rasplamsa
    cfg.tunnel.profileBase = 0.0f;  // tlo je pod kutije
    cfg.tunnel.profileHeight = 0.35f;   // pri vatri slabije, puna brzina od ~0.35 m navise
    cfg.tunnel.profileExponent = 0.35f;

    cfg.steps = 1600;               // 8 s
    cfg.exportEvery = 5;
    cfg.pressureSolver = PressureSolver::RedBlack;
    cfg.sorOmega = 1.8f;
    cfg.jacobiIters = 40;
    cfg.velocityAdvection = AdvectionScheme::SemiLagrange;
    cfg.scalarAdvection = AdvectionScheme::MacCormack;
    cfg.conserveScalarMass = false; // dim izlazi kroz zid x = 1

    auto& gs = cfg.gaussian;
    gs.enabled = true;
    gs.cx = fire.x;
    gs.cy = fire.y;
    gs.cz = fire.z;
    gs.rampTime = 0.6f;
    gs.seed = smoldering ? 8 : 7;
    if (!smoldering) {
        cfg.alpha = 0.0f;
        cfg.beta = 8.0f;            // vruc plamen: jak uzgon, ali se brzo hladi (kratki jezici plamena, pa dim)
        cfg.coolingK = 2.0f;
        cfg.smokeDecay = 0.20f;     // dim se na otvorenom razrjedjuje dok putuje
        cfg.vorticityEps = 10.0f;
        cfg.tunnel.speed = 0.35f;   // lagan povjetarac; pri vrhu plamena (~0.1 m) ~0.2 m/s (profil)
        cfg.tunnel.gustAmplitude = 0.45f;
        cfg.tunnel.gustFrequency = 0.18f;
        gs.sigma = 0.030f;          // zar je sirok (panjevi ~0.25 m)
        gs.smokeRate = 28.0f;
        gs.thetaRate = 24.0f;
        gs.inflowSpeed = 0.35f;     // plamen gura dim naviso
        gs.noiseAmplitude = 0.35f;
        gs.gustAmplitude = 0.6f;    // treperenje plamena
        gs.gustFrequency = 2.2f;
        gs.wobbleAngle = 0.3f;
        gs.wobbleFrequency = 1.3f;
    } else {
        cfg.alpha = 0.9f;           // dim tezi od zraka: kad se ohladi, spusta se
        cfg.beta = 4.0f;
        cfg.coolingK = 2.0f;
        cfg.smokeDecay = 0.04f;     // gust dim dugo ostaje
        cfg.vorticityEps = 8.0f;
        cfg.tunnel.speed = 0.30f;
        cfg.tunnel.gustAmplitude = 0.35f;
        cfg.tunnel.gustFrequency = 0.15f;
        gs.sigma = 0.034f;
        gs.smokeRate = 45.0f;
        gs.thetaRate = 21.0f;       // theta / c ~ 0.47: bez visokog plamena; zar svijetli samo u jezgru izvora (c tamo
                                    // dostigne 1 prije theta, pa theta / c raste)
        gs.inflowSpeed = 0.15f;     // dim tek izlazi iz drva
        gs.noiseAmplitude = 0.3f;
        gs.gustAmplitude = 0.5f;    // dim izlazi u oblacicima
        gs.gustFrequency = 0.8f;
        gs.wobbleAngle = 0.3f;
        gs.wobbleFrequency = 0.6f;
    }
}
}  // namespace

const char* scenarioName(ScenarioId id) {
    switch (id) {
        case ScenarioId::S0: return "S0";
        case ScenarioId::S1: return "S1";
        case ScenarioId::S2: return "S2";
        case ScenarioId::S3: return "S3";
        case ScenarioId::S4: return "S4";
        case ScenarioId::S5: return "S5";
        case ScenarioId::S6: return "S6";
        case ScenarioId::S7: return "S7";
        case ScenarioId::S8: return "S8";
        case ScenarioId::S9: return "S9";
        case ScenarioId::S10: return "S10";
        case ScenarioId::S11: return "S11";
        case ScenarioId::S12: return "S12";
        case ScenarioId::S13: return "S13";
        case ScenarioId::S14: return "S14";
    }
    return "?";
}

ScenarioId parseScenario(const std::string& s) {
    std::string t;
    for (char ch : s) t += static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    if (!t.empty() && std::isdigit(static_cast<unsigned char>(t[0]))) t = "S" + t;
    if (t == "S0") return ScenarioId::S0;
    if (t == "S1") return ScenarioId::S1;
    if (t == "S2") return ScenarioId::S2;
    if (t == "S3") return ScenarioId::S3;
    if (t == "S4") return ScenarioId::S4;
    if (t == "S5") return ScenarioId::S5;
    if (t == "S6") return ScenarioId::S6;
    if (t == "S7") return ScenarioId::S7;
    if (t == "S8") return ScenarioId::S8;
    if (t == "S9") return ScenarioId::S9;
    if (t == "S10") return ScenarioId::S10;
    if (t == "S11") return ScenarioId::S11;
    if (t == "S12") return ScenarioId::S12;
    if (t == "S13") return ScenarioId::S13;
    if (t == "S14") return ScenarioId::S14;
    throw std::invalid_argument("Nepoznat scenarij: " + s);
}

// Parametri iz spec. 4.3.
SimConfig makeScenario(ScenarioId id, int n) {
    SimConfig cfg;
    cfg.id   = id;
    cfg.name = scenarioName(id);
    cfg.n    = n;

    const Sphere smokeSource{0.5, 0.5, 0.15, 0.08};

    switch (id) {
        case ScenarioId::S0:
            cfg.rho = kRhoAir;
            break;

        case ScenarioId::S1:
            cfg.rho       = kRhoAir;
            cfg.buoyancyB = 2.0f;
            cfg.hasSource = true;
            cfg.source    = smokeSource;
            break;

        case ScenarioId::S2:
            cfg.rho         = kRhoAir;
            cfg.buoyancyB   = 2.0f;
            cfg.hasSource   = true;
            cfg.source      = smokeSource;
            cfg.hasObstacle = true;
            cfg.obstacle    = Sphere{0.5, 0.5, 0.55, 0.12};
            break;

        case ScenarioId::S3:
            cfg.rho            = kRhoAir;
            cfg.useTemperature = true;
            cfg.alpha          = 0.3f;
            cfg.beta           = 3.0f;
            cfg.coolingK       = 0.5f;
            cfg.hasSource      = true;
            cfg.source         = smokeSource;
            break;

        // Zrcalna slika S1 gore-dolje (test T5): izvor na 1 - 0.15 m i suprotan predznak uzgona.
        case ScenarioId::S4:
            cfg.rho       = kRhoWater;
            cfg.buoyancyB = -2.0f;
            cfg.hasSource = true;
            cfg.source    = Sphere{0.5, 0.5, 0.85, 0.08};
            break;

        // Kap tinte u vodi: samo za vizualizaciju (nije u specifikaciji, ne ulazi u E1-E5 ni T5),
        // pa uvijek koristi izmjene iz --viz. Kap se ubacuje kratko (activeUntil) sa brzinom
        // prema dolje; teza tinta zatim tone i namotava se u vrtlozni prsten.
        case ScenarioId::S5: {
            cfg.rho        = kRhoWater;
            cfg.buoyancyB  = -1.5f;
            cfg.hasSource  = true;
            cfg.vizOnly    = true;
            cfg.steps      = 800;
            cfg.exportEvery = 4;
            cfg.velocityAdvection = AdvectionScheme::SemiLagrange;
            cfg.scalarAdvection   = AdvectionScheme::MacCormack;
            // Slab vorticity confinement: jak (8-16) kovitla tintu kao dim u oblak; sa 4 ostaje uredan vrtlozni prsten
            // sa tankim repom, kao prava kap tinte (prsten se na dnu rasiri u krug).
            cfg.vorticityEps      = 4.0f;
            cfg.conserveScalarMass = true;
            auto& gs = cfg.gaussian;
            gs.enabled        = true;
            // Posuda je napunjena do 4/5 (waterLevel 0.8, iznad je zrak): kap se ubaci tik ispod povrsine, sa brzinom
            // prema dolje, kao da je upravo pala u vodu.
            cfg.waterLevel = 0.80;
            gs.cx = 0.52;
            gs.cy = 0.49;
            gs.cz = 0.74;
            // mala, gusta kap koja brzo udje u vodu (jaci, kompaktniji prsten)
            gs.sigma          = 0.035f;
            gs.smokeRate      = 20.0f;
            gs.inflowSpeed    = -1.0f;
            gs.noiseAmplitude = 0.35f;
            gs.activeUntil    = 0.2f;
            gs.seed           = 5;
            cfg.source = Sphere{gs.cx, gs.cy, gs.cz, 3.0 * gs.sigma};
            break;
        }
                           // S6: dvije ploce sa suprotnim prolazima (lijevo na z=0.35, desno na z=0.65): dim cik-cak.
                   // baffles.stl je vec u koordinatama simulacije, pa je size 1.0 i centar 0.5.
        case ScenarioId::S6: {
            cfg.vizOnly = true;
            cfg.rho = kRhoAir;
            cfg.buoyancyB = 2.0f;
            cfg.hasSource = true;
            cfg.source = smokeSource;
            cfg.hasMesh = true;
            cfg.mesh.path = "models/baffles.stl";   // ranije .obj, koji nije bio u repou
            cfg.mesh.cx = 0.5;
            cfg.mesh.cy = 0.5;
            cfg.mesh.cz = 0.5;
            cfg.mesh.size = 1.0;
            cfg.steps = 1200;
            cfg.exportEvery = 5;
            cfg.velocityAdvection = AdvectionScheme::SemiLagrange;
            cfg.scalarAdvection = AdvectionScheme::MacCormack;
            cfg.vorticityEps = 8.0f;
            cfg.conserveScalarMass = true;
            auto& gs = cfg.gaussian;
            gs.enabled = true;
            gs.cx = cfg.source.cx + 0.02;
            gs.cy = cfg.source.cy - 0.01;
            gs.cz = cfg.source.cz;
            gs.sigma = 0.04f;
            gs.smokeRate = 10.0f;
            gs.thetaRate = 0.0f;
            gs.inflowSpeed = 0.3f;
            gs.noiseAmplitude = 0.2f;
            gs.pulseAmplitude = 0.6f;
            gs.pulseFrequency = 1.0f;
            break;
        }

        // S7 i S8: logorska vatra na otvorenom (models/logorska_vatra), vidi setupCamp() gore.
        case ScenarioId::S7: setupCamp(cfg, false); break;   // vatra gori: plamen, topao dim se dize i vjetar ga nosi
        case ScenarioId::S8: setupCamp(cfg, true); break;    // vatra tinja: gust, tezak dim se vuce po tlu

        // S9: hodnik i soba (models/soba, tools/prepare_room.py). Kanta sa dimom je na kraju hodnika,
        // iza zadnjeg zida sobe; topao dim se digne do plafona hodnika, tece ispod plafona prema vratima,
        // prelije kroz resetku iznad vrata i gornji dio vrata u sobu, pa se u sobi ponovo digne pod plafon.
        // Mreza je vec u koordinatama simulacije (kutija [0,1]^3): plafon z = 0.376 m, sve iznad je cvrsto;
        // otvor vrata x 0.194-0.212, y 0.484-0.618, z 0-0.358; vrh kante (0.097, 0.819, 0.076).
        case ScenarioId::S9: {
            cfg.vizOnly = true;
            cfg.rho = kRhoAir;
            cfg.useTemperature = true;
            cfg.alpha = 0.3f;
            cfg.beta = 4.0f;
            cfg.coolingK = 0.3f;        // sporo hladjenje: dim ostaje topao dok ne stigne u sobu
            cfg.hasSource = true;
            cfg.source = Sphere{ 0.097, 0.819, 0.106, 0.06 };
            cfg.hasMesh = true;
            cfg.mesh.path = "models/soba/room_collision.obj";
            cfg.mesh.cx = 0.5;
            cfg.mesh.cy = 0.5;
            cfg.mesh.cz = 0.5;
            cfg.mesh.size = 1.0;
            cfg.steps = 2400;           // 12 s: dim stigne do vrata za ~2-3 s, zatim puni sobu
            cfg.exportEvery = 5;
            // Dug, uzak hodnik: Jacobi sa 80 iteracija ne stigne prenijeti pritisak s kraja na kraj,
            // pa je ovdje crno-crveni SOR (kao --solver rb; scenarij nije dio mjerenja).
            cfg.pressureSolver = PressureSolver::RedBlack;
            cfg.sorOmega = 1.8f;
            cfg.jacobiIters = 40;
            cfg.velocityAdvection = AdvectionScheme::SemiLagrange;
            cfg.scalarAdvection = AdvectionScheme::MacCormack;
            cfg.vorticityEps = 6.0f;
            cfg.conserveScalarMass = true;
            auto& gs = cfg.gaussian;
            gs.enabled = true;
            gs.cx = cfg.source.cx;
            gs.cy = cfg.source.cy;
            gs.cz = cfg.source.cz;
            gs.sigma = 0.03f;
            gs.smokeRate = 12.0f;
            gs.thetaRate = 12.0f;
            gs.inflowSpeed = 0.35f;     // plamen gura dim naviso
            gs.noiseAmplitude = 0.2f;
            gs.pulseAmplitude = 0.4f;
            gs.pulseFrequency = 1.0f;
            gs.seed = 9;
            break;
        }

        // S10: zmaj (models/zmaj.stl, Stanford "xyzrgb_dragon") izdise dim kroz otvorena usta.
        // Model je u fajlu zaokrenut za 45 stepeni oko z (tools/prepare_zmaj_cajnik.py): glava gleda prema uglu
        // (+x, +y) kutije, pa ispred usta ima ~0.45 m slobodnog prostora iako je zmaj ~25 % veci nego ranije, a
        // kamera skripti (sa strane +x, -y) ga vidi tacno iz profila.
        // Izvor je na izlazu iz usta (izmedju vrhova vilica), a mlaz je usmjeren (jetLength): prvih 4 cm ciljna
        // brzina (0.75 m/s) vazi duz ose usta, pa dim krene naprijed, zatim se siri, usporava i uzgon ga savije uvis (bez
        // usmjerenog dijela je na N = 64 numericka difuzija mlaz za par cm pretvarala u loptu oko glave).
        // Da pocetak mlaza ne bude ravna, jednolicna bijela cijev: dah ide u nepravilnim naletima (gustAmplitude,
        // mijenja i kolicinu dima i brzinu), smjer mlaza se blago njise (wobbleAngle), a izvor je siri i rjedji
        // (sigma 2.6 cm, smokeRate 28), pa jezgro nije zasiceno (c = 1) i naleti se vide. Dima je ~3x vise nego
        // u prvobitnoj sceni. Temperatura theta se izvozi i sluzi za boju vatre u paraview_zmaj_cajnik.py.
        case ScenarioId::S10: {
            cfg.vizOnly = true;
            cfg.rho = kRhoAir;
            cfg.useTemperature = true;
            cfg.alpha = 0.0f;           // dim ne tone: putanju odredjuju zamah mlaza i toplota
            cfg.beta = 5.0f;
            cfg.coolingK = 0.5f;
            cfg.hasMesh = true;
            cfg.mesh.path = "models/zmaj.stl";
            cfg.mesh.size = 0.76;      // najveca dimenzija (dijagonalno postavljen); ranije 0.68 duz x
            cfg.mesh.cx = 0.42;        // kvadar x 0.04 - 0.80
            cfg.mesh.cy = 0.335;       // kvadar y 0.06 - 0.61
            cfg.mesh.cz = 0.222;       // stopala pri z = 0.03
            const Anchor mouth = placeAnchor(cfg.mesh, 0.30685, 0.25524, 0.06064);   // duboko u ustima
            const double dirX = 0.70207, dirY = 0.70207, dirZ = -0.11915;   // osa usta (jedinicni vektor)
            constexpr double kForward = 0.045;   // od sidra do izlaza iz usta [m]
            const Anchor src{ mouth.x + kForward * dirX, mouth.y + kForward * dirY, mouth.z + kForward * dirZ };
            cfg.hasSource = true;
            cfg.source = Sphere{ src.x, src.y, src.z, 0.02 };
            cfg.steps = 1400;          // 7 s
            // Uska usta: crno-crveni SOR kao u S9 (Jacobi sa 80 iteracija slabo prenosi pritisak oko glave).
            cfg.exportEvery = 5;
            cfg.pressureSolver = PressureSolver::RedBlack;
            cfg.sorOmega = 1.8f;
            cfg.jacobiIters = 40;
            cfg.velocityAdvection = AdvectionScheme::SemiLagrange;
            cfg.scalarAdvection = AdvectionScheme::MacCormack;
            cfg.vorticityEps = 14.0f;   // vrtlozi siroki mlaz poslije usmjerenog dijela
            cfg.conserveScalarMass = true;
            auto& gs = cfg.gaussian;
            gs.enabled = true;
            gs.cx = src.x;
            gs.cy = src.y;
            gs.cz = src.z;
            gs.sigma = 0.026f;          // ranije 0.016 pa 0.022: siri izvor, obimniji dim
            gs.smokeRate = 28.0f;       // ranije 40: jezgro mlaza vise nije zasiceno (c = 1), pa nije jednolicna cijev
            gs.thetaRate = 24.0f;
            constexpr double kSpeed = 1.25;                     // m/s duz ose usta (ranije 0.6)
            gs.inflowU = static_cast<float>(kSpeed * dirX);
            gs.inflowV = static_cast<float>(kSpeed * dirY);
            gs.inflowSpeed = static_cast<float>(kSpeed * dirZ); // w
            gs.jetLength = 0.04f;       // usmjereni dio mlaza [m] (ranije 0.10: dugacka ravna cijev)
            gs.jetSpread = 3.0f;        // na kraju usmjerenog dijela je mlaz 4x siri
            gs.noiseAmplitude = 0.25f;
            gs.pulseAmplitude = 0.0f;   // umjesto pravilnog pulsa: nepravilni naleti
            gs.gustAmplitude = 0.9f;    // dah u naletima (dim i brzina, 0 - 1.9x)
            gs.gustFrequency = 1.2f;
            gs.wobbleAngle = 0.4f;      // smjer mlaza se njise do ~20 stepeni
            gs.wobbleFrequency = 0.8f;
            gs.rampTime = 0.4f;
            gs.seed = 10;
            break;
        }

        // S12: animirani zmaj (models/fatalis_anim, tools/prepare_fatalis.py; model "Fatalis" autora sharksly sa
        // Sketchfab-a, CC-BY-4.0, porijeklom iz igre Monster Hunter Riders, vidi models/fatalis/license.txt).
        // Animacija napada dahom, usporena 2x (6.8 s): zmaj se propne, otvori usta i zamahne glavom ~100 stepeni,
        // pa zatvori usta. Prepreka (tijelo bez krila) se mijenja 12 puta u sekundi, a izvor u svakom koraku prati
        // usta: polozaj i smjer mlaza iz usta.csv, a dotok dima/toplote i brzina rastu sa otvorenoscu usta (0 dok
        // su usta zatvorena). Ostalo kao S10 (vatra = theta). Poslije animacije zmaj miruje sa zatvorenim ustima,
        // pa dim jos ~1.7 s putuje i dize se.
        case ScenarioId::S12: {
            cfg.vizOnly = true;
            cfg.rho = kRhoAir;
            cfg.useTemperature = true;
            cfg.alpha = 0.0f;
            cfg.beta = 5.0f;
            cfg.coolingK = 1.1f;        // brze hladjenje nego S10: plamen kod usta, dalje sivi dim
            cfg.hasMesh = true;
            cfg.mesh.path = "models/fatalis_anim/kolizija_0000.stl";
            cfg.mesh.placed = true;     // fajlovi su vec u koordinatama simulacije
            cfg.animation.enabled = true;
            cfg.animation.mouthSpeed = 1.2f;
            cfg.animation.openStart = 0.15f;
            cfg.animation.openFull = 0.55f;
            cfg.animation.burstGain = 3.0f;     // prvi dah: 4x vise toplote (plamen), pa se smiri za ~1 s
            cfg.animation.burstSmoke = 1.5f;    // 2.5x vise "materijala": plamen je gust i svijetao, ne prozirna izmaglica
            cfg.animation.burstSpeed = 0.6f;    // i 1.6x brzi mlaz (plamen dobaci dalje)
            cfg.animation.burstTime = 0.6f;
            cfg.hasSource = true;
            cfg.source = Sphere{ 0.41, 0.43, 0.15, 0.02 };   // samo okvirno; stvarni polozaj dolazi iz usta.csv
            cfg.steps = 1700;           // 8.5 s
            cfg.exportEvery = 5;
            cfg.pressureSolver = PressureSolver::RedBlack;
            cfg.sorOmega = 1.8f;
            cfg.jacobiIters = 40;
            cfg.velocityAdvection = AdvectionScheme::SemiLagrange;
            cfg.scalarAdvection = AdvectionScheme::MacCormack;
            cfg.vorticityEps = 14.0f;
            cfg.conserveScalarMass = true;
            auto& gs = cfg.gaussian;
            gs.enabled = true;
            gs.cx = cfg.source.cx;
            gs.cy = cfg.source.cy;
            gs.cz = cfg.source.cz;
            gs.sigma = 0.018f;          // usta su otvorena ~6.6 cm
            gs.smokeRate = 30.0f;
            gs.thetaRate = 26.0f;
            gs.jetLength = 0.04f;
            gs.jetSpread = 3.0f;
            gs.noiseAmplitude = 0.25f;
            gs.gustAmplitude = 0.5f;    // dah u naletima; smjer vec mijenja glava, pa bez njihanja (wobble)
            gs.gustFrequency = 1.2f;
            gs.seed = 12;
            break;
        }

        // S13: aerotunel. Stub (cilindar precnika D = 0.1 m kroz cijelu visinu) u struji U = 1 m/s; iza njega se
        // vrtlozi naizmjenicno odvajaju (Karmanova vrtlozna staza) frekvencijom f ~ St U / D, St ~ 0.2 (Re ~ 10^2..10^5).
        // Stub je malo pomjeren od sredine po y, da simetrija ne odgodi odvajanje.
        case ScenarioId::S13: {
            cfg.vizOnly = true;
            cfg.rho = kRhoAir;
            cfg.hasMesh = true;
            cfg.mesh.path = "builtin:cylinder";
            cfg.mesh.size = 0.10;
            cfg.mesh.stretchZ = 9.98;   // visina 0.998 m: stub od poda do plafona (centri svih celija po z su unutar)
            cfg.mesh.cx = 0.25;
            cfg.mesh.cy = 0.505;
            cfg.mesh.cz = 0.5;
            cfg.tunnel.enabled = true;
            cfg.tunnel.speed = 1.0f;
            cfg.tunnel.dyeSpacing = 0.08f;     // 12 niti boje, svaka siroka jednu celiju (N = 64)
            cfg.tunnel.dyeWidth = 0.014f;
            cfg.tunnel.dyeHalfDepth = 0.025f;  // tanak list oko z = 0.5: odozgo se vidi trag kao u 2D
            cfg.tunnel.probeX = 0.55;
            cfg.tunnel.probeY = 0.5;
            cfg.tunnel.probeZ = 0.5;
            cfg.steps = 1000;           // 5 s, ~10 perioda odvajanja
            cfg.exportEvery = 4;
            cfg.pressureSolver = PressureSolver::RedBlack;
            cfg.sorOmega = 1.8f;
            cfg.jacobiIters = 60;
            cfg.velocityAdvection = AdvectionScheme::MacCormack;   // manja numericka viskoznost: vrtlozi prezive
            cfg.scalarAdvection = AdvectionScheme::MacCormack;
            cfg.vorticityEps = 0.0f;    // bez vjestackog pojacanja: frekvencija treba biti fizicka
            cfg.conserveScalarMass = false;   // boja ulazi i izlazi kroz zidove
            break;
        }

        // S14: crtanje dimom (fluid_app, tipka D). Prazna kutija bez izvora: dim i toplotu dodaje korisnik misem
        // (UserSource). Topao dim se dize (beta), hladi i polako blijedi (smokeDecay), pa se platno samo cisti.
        // Prikaz je vatra -> dim kao kod zmaja. Radi "bez kraja" (100000 koraka); fluid_app tada izbacuje najstarije
        // frameove kad se popuni RAM limit.
        case ScenarioId::S14: {
            cfg.vizOnly = true;
            cfg.rho = kRhoAir;
            cfg.useTemperature = true;
            cfg.alpha = 0.0f;
            cfg.beta = 3.0f;
            cfg.coolingK = 0.9f;
            cfg.smokeDecay = 0.12f;
            cfg.steps = 100000;
            cfg.exportEvery = 3;
            cfg.pressureSolver = PressureSolver::RedBlack;
            cfg.sorOmega = 1.8f;
            cfg.jacobiIters = 40;
            cfg.velocityAdvection = AdvectionScheme::SemiLagrange;
            cfg.scalarAdvection = AdvectionScheme::MacCormack;
            cfg.vorticityEps = 10.0f;
            cfg.conserveScalarMass = false;
            break;
        }

        // S11: cajnik (models/cajnik.stl, Utah teapot) i para koja izlazi iz otvora sipke.
        // Sipka je na +x strani, otvor gleda gore i malo od tijela (osa sipke na vrhu).
        // Para krece brzo ali glatko (rampTime 0.5 s), izlazi ~0.7 m/s u nepravilnim naletima, smjer joj se blago
        // njise, a uzgon (beta 2.4, sporije hladjenje) je dize visoko kao pramen koji se uvija i siri, ne kao krut
        // stub. Pare je ~1.5x vise nego ranije (smokeRate 60, sigma 2 cm).
        case ScenarioId::S11: {
            cfg.vizOnly = true;
            cfg.rho = kRhoAir;
            cfg.useTemperature = true;
            cfg.alpha = 0.05f;          // para je skoro bez tezine: uzgon dolazi od temperature
            cfg.beta = 2.4f;            // 5 je davalo krut stub, 1.8 prenizak pramen
            cfg.coolingK = 0.7f;        // sporije hladjenje: para se dize vise
            cfg.hasMesh = true;
            cfg.mesh.path = "models/cajnik.stl";
            cfg.mesh.size = 0.62;
            cfg.mesh.cx = 0.35;        // rucka pri x = 0.04, otvor sipke pri x = 0.62
            cfg.mesh.cy = 0.50;
            cfg.mesh.cz = 0.182;       // dno pri z = 0.03
            const Anchor spout = placeAnchor(cfg.mesh, 0.43255, 0.0, 0.13755);
            const double dirX = 0.28735, dirZ = 0.95783;    // osa sipke na izlazu (jedinicni vektor u ravni x-z)
            cfg.hasSource = true;
            cfg.source = Sphere{ spout.x, spout.y, spout.z, 0.015 };
            cfg.steps = 1400;
            cfg.exportEvery = 5;
            cfg.pressureSolver = PressureSolver::RedBlack;
            cfg.sorOmega = 1.8f;
            cfg.jacobiIters = 40;
            cfg.velocityAdvection = AdvectionScheme::SemiLagrange;
            cfg.scalarAdvection = AdvectionScheme::MacCormack;
            cfg.vorticityEps = 12.0f;   // pramen se uvija i siri (16 je davalo sitne, ostre listove)
            cfg.conserveScalarMass = true;
            auto& gs = cfg.gaussian;
            gs.enabled = true;
            gs.cx = spout.x;
            gs.cy = spout.y;
            gs.cz = spout.z;
            gs.sigma = 0.020f;
            gs.smokeRate = 60.0f;       // ranije 45: vise pare
            gs.thetaRate = 20.0f;
            constexpr double kSpeed = 0.70;                     // 1.0 m/s je "pucalo" iz sipke, 0.45 - 0.55 je bilo sporo
            gs.inflowSpeed = static_cast<float>(kSpeed * dirZ); // w
            gs.inflowU = static_cast<float>(kSpeed * dirX);     // u
            gs.noiseAmplitude = 0.4f;   // nemiran pramen (kljucanje je nepravilno)
            gs.pulseAmplitude = 0.0f;
            gs.gustAmplitude = 0.35f;   // nepravilni naleti (umjesto pravilnog pulsa)
            gs.gustFrequency = 1.1f;
            gs.wobbleAngle = 0.25f;     // zrak u sobi blago njise pramen
            gs.wobbleFrequency = 0.45f;
            gs.rampTime = 0.5f;         // ranije 1.2 s: para krene brze
            gs.seed = 11;
            break;
        }
    }
    return cfg;
}

// Uzroci "glatke cijevi" i sta pomaze su opisani u docs/scenariji.md.
void applyVizSettings(SimConfig& cfg) {
    if (cfg.vizOnly) return;   // S5 vec ima svoja podesavanja
    cfg.steps = 800;   // 4 s: dim stigne do plafona, rasiri se i spusti niz zidove
    cfg.exportEvery = 5;

    if (cfg.id == ScenarioId::S0) return;
    // MacCormack za brzinu je na 64^3 pravio sum velicine jedne celije i pruge (i bez suma u
    // izvoru i bez confinementa), pa brzina ostaje semi-Lagrange; ostar je samo prenos dima.
    cfg.velocityAdvection = AdvectionScheme::SemiLagrange;
    cfg.scalarAdvection = AdvectionScheme::MacCormack;
    cfg.vorticityEps = 8.0f;
    cfg.conserveScalarMass = true;

    if (cfg.hasSource) {
        auto& gs = cfg.gaussian;
        gs.enabled = true;
        gs.cx = cfg.source.cx + 0.02;   // malo van ose, da dim ne ostane savrseno simetrican
        gs.cy = cfg.source.cy - 0.01;
        gs.cz = cfg.source.cz;
        gs.sigma = 0.04f;
        gs.smokeRate = 10.0f;
        gs.thetaRate = cfg.useTemperature ? 10.0f : 0.0f;
        gs.inflowSpeed = 0.3f;
        gs.noiseAmplitude = 0.2f;
        gs.pulseAmplitude = 0.6f;
        gs.pulseFrequency = 1.0f;
    }
    // S4 za prikaz: posuda napunjena do 4/5 (iznad je zrak), izvor boje tik ispod povrsine, brzina prema dolje:
    // boja ulazi u vodu i tone u naletima (zrcalno S1 uz --viz). Specifikacija (puna posuda, izvor na z = 0.85) vazi
    // i dalje za mjerenja i test T5, koji ne koriste --viz.
    if (cfg.id == ScenarioId::S4) {
        cfg.waterLevel = 0.80;
        cfg.gaussian.cz = 0.74;
        cfg.gaussian.inflowSpeed = -0.3f;
    }
    // coolingK = 2.5 1/s je vrijednost podesena za izgled S3; specifikacija (4.3) trazi 0.5 1/s.
    if (cfg.id == ScenarioId::S3) cfg.coolingK = 2.5f;
}

namespace {
bool parseScheme(const std::string& v, AdvectionScheme& out) {
    if (v == "sl" || v == "semilagrange") out = AdvectionScheme::SemiLagrange;
    else if (v == "maccormack") out = AdvectionScheme::MacCormack;
    else return false;
    return true;
}
}  // namespace

bool setConfigValue(SimConfig& cfg, const std::string& key, const std::string& value, std::string& error) {
    if (key == "velocityAdvection" || key == "scalarAdvection") {
        AdvectionScheme s;
        if (!parseScheme(value, s)) {
            error = key + ": sl ili maccormack";
            return false;
        }
        (key == "velocityAdvection" ? cfg.velocityAdvection : cfg.scalarAdvection) = s;
        return true;
    }
    double v = 0.0;
    try {
        std::size_t used = 0;
        v = std::stod(value, &used);
        if (used != value.size()) throw std::invalid_argument(value);
    } catch (const std::exception&) {
        error = key + ": ocekuje broj, a dobio je '" + value + "'";
        return false;
    }
    auto& gs = cfg.gaussian;
    const struct { const char* name; float* f; double* d; } fields[] = {
        {"vorticityEps", &cfg.vorticityEps, nullptr}, {"coolingK", &cfg.coolingK, nullptr},
        {"buoyancyB", &cfg.buoyancyB, nullptr}, {"alpha", &cfg.alpha, nullptr}, {"beta", &cfg.beta, nullptr},
        {"sigma", &gs.sigma, nullptr}, {"smokeRate", &gs.smokeRate, nullptr}, {"thetaRate", &gs.thetaRate, nullptr},
        {"inflowSpeed", &gs.inflowSpeed, nullptr}, {"noise", &gs.noiseAmplitude, nullptr},
        {"pulseAmplitude", &gs.pulseAmplitude, nullptr}, {"pulseFrequency", &gs.pulseFrequency, nullptr},
        {"activeUntil", &gs.activeUntil, nullptr},
        {"cx", nullptr, &gs.cx}, {"cy", nullptr, &gs.cy}, {"cz", nullptr, &gs.cz}, {"waterLevel", nullptr, &cfg.waterLevel},
        {"inflowU", &gs.inflowU, nullptr}, {"inflowV", &gs.inflowV, nullptr},
        {"rampTime", &gs.rampTime, nullptr}, {"smokeDecay", &cfg.smokeDecay, nullptr},
        {"jetLength", &gs.jetLength, nullptr}, {"jetSpread", &gs.jetSpread, nullptr},
        {"gustAmplitude", &gs.gustAmplitude, nullptr}, {"gustFrequency", &gs.gustFrequency, nullptr},
        {"wobbleAngle", &gs.wobbleAngle, nullptr}, {"wobbleFrequency", &gs.wobbleFrequency, nullptr},
        {"tunnelSpeed", &cfg.tunnel.speed, nullptr}, {"dyeSpacing", &cfg.tunnel.dyeSpacing, nullptr},
        {"dyeWidth", &cfg.tunnel.dyeWidth, nullptr},
        {"windGust", &cfg.tunnel.gustAmplitude, nullptr}, {"windGustFrequency", &cfg.tunnel.gustFrequency, nullptr},
        {"windProfileHeight", &cfg.tunnel.profileHeight, nullptr}, {"windProfileExponent", &cfg.tunnel.profileExponent, nullptr},
        {"mouthSpeed", &cfg.animation.mouthSpeed, nullptr}, {"openStart", &cfg.animation.openStart, nullptr},
        {"openFull", &cfg.animation.openFull, nullptr}, {"burstGain", &cfg.animation.burstGain, nullptr},
        {"burstSmoke", &cfg.animation.burstSmoke, nullptr},
        {"burstSpeed", &cfg.animation.burstSpeed, nullptr}, {"burstTime", &cfg.animation.burstTime, nullptr},
    };
    for (const auto& f : fields) {
        if (key != f.name) continue;
        if (f.f) *f.f = static_cast<float>(v);
        else *f.d = v;
        return true;
    }
    if (key == "gaussian") {
        gs.enabled = v != 0.0;
        return true;
    }
    if (key == "pulseInflow") {
        gs.pulseInflow = v != 0.0;
        return true;
    }
    if (key == "conserveMass") {
        cfg.conserveScalarMass = v != 0.0;
        return true;
    }
    error = "nepoznat parametar '" + key + "'";
    return false;
}
