#pragma once

#include <string>
#include <vector>

// OpenMP infrastruktura (--impl omp). Serijska i OpenMP implementacija su isti kod: svaka paralelna petlja
// ima klauzulu if(omp_), pa se uz --impl serial izvrsava u jednoj niti, bez raspodjele posla.
//
// Obrazac za petlju po celijama (FluidSolver ima clan omp_):
//
//     #pragma omp parallel for schedule(runtime) if(omp_)
//     for (int k = 0; k < n; ++k)
//         for (int j = 0; j < n; ++j)
//             for (int i = 0; i < n; ++i) { ... pise samo svoj indeks ... }
//
// schedule(runtime): raspored (static/dynamic) bira --schedule (eksperiment E5), bez ponovnog prevodjenja.
// Brojac petlje mora biti int (OpenMP), a sve sto jedna iteracija pise mora biti samo njeno; privremeni
// baferi koje dijele sve niti (npr. jedan std::vector za cijelu petlju) su greska (race condition).
// Sume NE preko reduction(+:...), nego preko sumSlices ispod. reduction(max/min:...) i brojanje (cijeli
// brojevi) su u redu: ne zavise od redoslijeda.
//
// Iskustvo iz pritiska (osoba A, izmjereno):
//  - Vise petlji zaredom: jedan "#pragma omp parallel" region i u njemu vise "#pragma omp for". Izmedju petlji
//    je implicitna barijera; "nowait" samo kad sljedeca petlja ne cita ono sto prethodna pise.
//  - "omp for" bez "parallel" (u funkciji koja se poziva iz regiona) dijeli posao medju nitima tog regiona;
//    van regiona radi kao obicna petlja. Tako solvePressure() ima jedan region za svih K iteracija.
//  - Tijelo "omp for" kompajler premjesti u posebnu funkciju, pa veliko tijelo zna biti sporije i serijski.
//    collapse(2) je Jacobi usporio ~20 %. Rjesenje: racun jednog sloja u obicnoj funkciji, a pokazivace iz
//    strukture prepisati u lokalne const varijable (inace ih kompajler cita iz memorije u svakoj iteraciji).
//    Vidi jacobiSlice/redBlackSlice u Pressure.cpp. Uvijek uporediti --impl serial prije i poslije.

// ---------------------------------------------------------------------------------------------------------
// SIMD (vektorizacija). Makro FLUID_SIMD se stavlja neposredno ispred UNUTRASNJE petlje po i (uzastopni
// elementi u memoriji), unutar vec postojece OpenMP petlje po k:
//
//     #pragma omp for schedule(runtime)          // niti dijele k-slojeve (nepromijenjeno)
//     for (int k = ...; ++k)
//         for (int j = ...; ++j) {
//             FLUID_SIMD                           // SIMD registri dijele i-petlju unutar jedne niti
//             for (int i = ...; ++i) { ... }
//         }
//
// Dva nivoa paralelizma su tako odvojena: niti (jezgra) po k, SIMD trake (AVX registri) po i.
// Pravila koja vrijede za svaku petlju sa FLUID_SIMD:
//  - iteracije moraju biti nezavisne (nema citanja onoga sto druga iteracija pise u istom prolazu);
//    FLUID_SIMD je obecanje kompajleru, ne provjera, pa pogresno obecanje daje tihe pogresne rezultate;
//  - bez break/return/izuzetaka u tijelu; uslovi se pisu kao `uslov ? a : b` (blend), a ne `continue`;
//  - SUME se NE vektorizuju: SIMD sabira parcijalne sume po trakama, pa bi se redoslijed sabiranja
//    promijenio i rezultat vise ne bi bio bit-po-bit isti kao serijski (isti razlog kao za sumSlices);
//  - citanja koja bi izasla iz polja za neku traku (susjedi na rubu kutije) se ne smiju pisati kao
//    `a > 0 ? a * p[idx - 1] : 0`, osim ako je indeks za SVE trake petlje unutar polja (vidi Pressure.cpp).
//
// MSVC: `#pragma omp simd` radi samo uz /openmp:experimental (ili /openmp:llvm, zavisno od verzije).
// Zato se makro ukljucuje tek kad CMake definise FLUID_HAVE_OMP_SIMD=1; inace se koristi `loop(ivdep)`,
// koji MSVC-ovom auto-vektorizatoru kaze da u petlji nema zavisnosti (isto obecanje, ali samo savjet).
// gcc/clang: -fopenmp-simd (ili -fopenmp).
#if defined(_MSC_VER) && !defined(__clang__)
#if defined(FLUID_HAVE_OMP_SIMD) && FLUID_HAVE_OMP_SIMD
#define FLUID_SIMD __pragma(omp simd)
#define FLUID_SIMD_NAME "omp simd"
#else
#define FLUID_SIMD __pragma(loop(ivdep))
#define FLUID_SIMD_NAME "loop(ivdep) + MSVC auto-vektorizator"
#endif
#else
#define FLUID_PRAGMA_STR_(x) _Pragma(#x)
#define FLUID_SIMD FLUID_PRAGMA_STR_(omp simd)
#define FLUID_SIMD_NAME "omp simd"
#endif

// true ako je program preveden sa OpenMP-om (CMake: FLUID_WITH_OPENMP).
bool openmpAvailable();
// Broj niti za paralelne petlje (--threads); bez OpenMP-a ne radi nista.
void setThreadCount(int threads);
int  maxThreadCount();
// "static" ili "dynamic" za schedule(runtime) (--schedule); vraca false za nepoznat naziv.
bool setLoopSchedule(const std::string& schedule);
// Naziv nacina vektorizacije (FLUID_SIMD i AVX2 jezgra) za ispis u zaglavlju izvjestaja.
const char* simdMode();

// Rucno vektorizovana jezgra (AVX2 intrinzici, npr. crveno-crni korak pritiska u Pressure.cpp). Prevode se
// kad kompajler cilja AVX2 (MSVC /arch:AVX2, gcc/clang -mavx2: tada je __AVX2__ definisan). Ukljucena su
// podrazumijevano; --no-simd ih iskljucuje u istom exe-u (mjerenje serial prema serial+SIMD, E7). Rezultat je
// isti bit-po-bit sa i bez njih (test Simd.Avx2RedBlackIsBitIdenticalToScalar).
bool avx2KernelsBuilt();
void setSimdKernels(bool on);
bool simdKernels();   // ugradjena i ukljucena

// Deterministicka suma po k-slojevima: partial[k] = sliceSum(k) (svaki sloj sabire jedna nit, uvijek istim
// redom), pa se partial[0..n-1] sabere u jednoj niti. Rezultat je bit-po-bit isti za bilo koji broj niti i
// raspored, pa OpenMP polja ostaju identicna serijskim (E1, test OpenMP.*). Sa reduction(+:...) redoslijed
// sabiranja zavisi od broja niti, a sabiranje float/double nije asocijativno, pa bi se rezultati razilazili
// u zadnjim bitovima i rasli kroz korake.
template <class F>
double sumSlices(int n, bool parallel, F&& sliceSum) {
    std::vector<double> partial(static_cast<std::size_t>(n), 0.0);
#pragma omp parallel for schedule(static) if(parallel)
    for (int k = 0; k < n; ++k) partial[static_cast<std::size_t>(k)] = sliceSum(k);
    double s = 0.0;
    for (double x : partial) s += x;
    return s;
}
