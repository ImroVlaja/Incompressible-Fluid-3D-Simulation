#pragma once
// Frameovi simulacije u RAM-u za puštanje u fluid_app. Polja se cuvaju kao 16-bitne vrijednosti (c je u [0, 1],
// theta se skalira maksimumom frame-a): 2 B po celiji i polju, pa je N = 64 sa c i theta oko 1 MB po frameu.
// Greska kvantizacije (1/65535) je daleko ispod onoga sto se vidi u volumenu.
//
// Simulacija dodaje frameove iz svoje niti, prikaz ih cita iz glavne; zato mutex.

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

class FrameStore {
public:
    struct Info {
        int    step = 0;
        double time = 0.0;
    };

    // c: N^3 vrijednosti; theta: N^3 ili prazno.
    void add(int step, double time, const std::vector<float>& c, const std::vector<float>& theta);
    std::size_t size() const;
    std::size_t bytes() const;
    Info info(std::size_t i) const;
    // Vraca false ako frame ne postoji. theta ostaje prazan ako frame nema temperaturu.
    bool get(std::size_t i, std::vector<float>& c, std::vector<float>& theta, Info& info) const;

private:
    struct Frame {
        Info                       info;
        float                      thetaScale = 0.0f;
        std::vector<std::uint16_t> c, theta;
    };
    mutable std::mutex mutex_;
    std::vector<Frame> frames_;
    std::size_t        bytes_ = 0;
};
