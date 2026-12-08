#pragma once
// Ucitavanje vec izvezene serije (.pvd + .vti iz fluid_serial --export on) u FrameStore, za fluid_app --play.

#include <functional>
#include <string>

#include "render/FrameStore.h"

struct PvdSeries {
    std::string scenario;   // "S10" iz imena fluid_S10_N64.pvd (prazno ako se ne prepozna)
    int         n = 0;      // celija po osi
    std::string dir;        // folder .pvd fajla (tu je i obstacle.stl)
    int         frames = 0;
};

// progress(i, ukupno) se zove poslije svakog ucitanog frame-a. Baca std::runtime_error.
PvdSeries loadPvd(const std::string& path, FrameStore& store, const std::function<void(int, int)>& progress = {});
