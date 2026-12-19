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

    // c: N^3 vrijednosti (ili prazno, kad scena nema dima: S18); theta: N^3 ili prazno.
    // vel (nije obavezno): brzina u centrima celija, 3 N^3 vrijednosti (u, v, w po celiji); cuva se kao 16-bitni
    // cijeli brojevi sa predznakom, skalirani najvecom komponentom frame-a.
    void add(int step, double time, const std::vector<float>& c, const std::vector<float>& theta,
             const std::vector<float>* vel = nullptr);
    std::size_t size() const;
    std::size_t bytes() const;
    Info info(std::size_t i) const;
    // Vraca false ako frame ne postoji. theta ostaje prazan ako frame nema temperaturu.
    bool get(std::size_t i, std::vector<float>& c, std::vector<float>& theta, Info& info) const;
    // Brzina frame-a i (prazno ako je frame nema).
    bool getVelocity(std::size_t i, std::vector<float>& vel) const;
    // Izbaci najstarijih count frameova (rad "bez kraja", S14): indeksi ostalih se smanje za count.
    // dropped() je ukupan broj izbacenih od pocetka, da prikaz moze pomjeriti svoj indeks.
    void        dropOldest(std::size_t count);
    std::size_t dropped() const;

private:
    struct Frame {
        Info                       info;
        float                      thetaScale = 0.0f;
        float                      velScale = 0.0f;
        std::vector<std::uint16_t> c, theta;
        std::vector<std::int16_t>  vel;
    };
    mutable std::mutex mutex_;
    std::vector<Frame> frames_;
    std::size_t        bytes_ = 0;
    std::size_t        dropped_ = 0;
};
