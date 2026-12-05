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

// true ako je program preveden sa OpenMP-om (CMake: FLUID_WITH_OPENMP).
bool openmpAvailable();
// Broj niti za paralelne petlje (--threads); bez OpenMP-a ne radi nista.
void setThreadCount(int threads);
int  maxThreadCount();
// "static" ili "dynamic" za schedule(runtime) (--schedule); vraca false za nepoznat naziv.
bool setLoopSchedule(const std::string& schedule);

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
