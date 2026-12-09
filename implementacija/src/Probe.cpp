#include "Probe.h"

#include <algorithm>

FrequencyEstimate estimateFrequency(const std::vector<double>& t, const std::vector<double>& value, double tStart) {
    FrequencyEstimate r;
    std::vector<double> ts, vs;
    for (std::size_t i = 0; i < t.size() && i < value.size(); ++i)
        if (t[i] >= tStart) {
            ts.push_back(t[i]);
            vs.push_back(value[i]);
        }
    if (vs.size() < 4) return r;
    double mean = 0.0;
    for (double v : vs) mean += v;
    mean /= static_cast<double>(vs.size());
    double lo = vs[0] - mean, hi = lo;
    std::vector<double> up;
    for (std::size_t i = 0; i < vs.size(); ++i) {
        const double v = vs[i] - mean;
        lo = std::min(lo, v);
        hi = std::max(hi, v);
        if (i == 0) continue;
        const double a = vs[i - 1] - mean;
        if (a < 0.0 && v >= 0.0) up.push_back(ts[i - 1] + (ts[i] - ts[i - 1]) * (-a) / (v - a));
    }
    r.amplitude = 0.5 * (hi - lo);
    r.crossings = static_cast<int>(up.size());
    if (up.size() >= 3 && up.back() > up.front())
        r.frequency = static_cast<double>(up.size() - 1) / (up.back() - up.front());
    return r;
}
