#pragma once

#include <vector>

// Frekvencija periodicnog signala (npr. poprecna brzina v iza stuba u aerotunelu, S13).
// Uzimaju se uzorci sa t >= tStart (prelazni period se odbacuje), oduzme se srednja vrijednost i broje se
// prolasci kroz nulu prema gore (vrijeme prolaska linearnom interpolacijom). f = (m - 1) / (t_zadnji - t_prvi)
// za m prolazaka. Vraca 0 ako ima manje od tri prolaska (nema jasnog perioda).
struct FrequencyEstimate {
    double frequency = 0.0;   // [Hz]
    int    crossings = 0;
    double amplitude = 0.0;   // (max - min) / 2 poslije oduzimanja srednje vrijednosti
};

FrequencyEstimate estimateFrequency(const std::vector<double>& t, const std::vector<double>& value, double tStart);
