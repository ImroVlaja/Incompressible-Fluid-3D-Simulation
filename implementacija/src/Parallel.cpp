#include "Parallel.h"

#if FLUID_HAVE_OPENMP
#include <omp.h>
#endif

bool openmpAvailable() { return FLUID_HAVE_OPENMP != 0; }

void setThreadCount(int threads) {
#if FLUID_HAVE_OPENMP
    if (threads > 0) omp_set_num_threads(threads);
#else
    (void)threads;
#endif
}

int maxThreadCount() {
#if FLUID_HAVE_OPENMP
    return omp_get_max_threads();
#else
    return 1;
#endif
}

bool setLoopSchedule(const std::string& schedule) {
#if FLUID_HAVE_OPENMP
    // chunk 0 = podrazumijevana velicina (static: jednaki blokovi, dynamic: 1 iteracija)
    if (schedule == "static") omp_set_schedule(omp_sched_static, 0);
    else if (schedule == "dynamic") omp_set_schedule(omp_sched_dynamic, 0);
    else return false;
    return true;
#else
    return schedule == "static" || schedule == "dynamic";
#endif
}

#if defined(__AVX2__)
const char* simdMode() { return FLUID_SIMD_NAME " + AVX2 jezgra (crveno-crni pritisak)"; }
bool        avx2KernelsBuilt() { return true; }
#else
const char* simdMode() { return FLUID_SIMD_NAME " (bez AVX2 jezgara: prevedeno bez AVX2)"; }
bool        avx2KernelsBuilt() { return false; }
#endif

namespace {
bool gSimdKernels = true;   // postavlja se jednom na pocetku (main, testovi), prije paralelnih regiona
}
void setSimdKernels(bool on) { gSimdKernels = on; }
bool simdKernels() { return gSimdKernels && avx2KernelsBuilt(); }
