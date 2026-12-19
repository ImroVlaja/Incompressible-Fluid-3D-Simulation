#include "render/FrameStore.h"

#include <algorithm>
#include <cmath>

namespace {

inline std::uint16_t quantize(float v, float inv)
{
    if (!(v > 0.0f)) return 0;   // i NaN
    const float q = v * inv * 65535.0f + 0.5f;
    return q >= 65535.0f ? std::uint16_t(65535) : static_cast<std::uint16_t>(q);
}

}  // namespace

void FrameStore::add(int step, double time, const std::vector<float>& c, const std::vector<float>& theta,
                     const std::vector<float>* vel)
{
    Frame f;
    f.info = {step, time};
    f.c.resize(c.size());
    for (std::size_t i = 0; i < c.size(); ++i) f.c[i] = quantize(c[i], 1.0f);
    if (!theta.empty()) {
        float mx = 0.0f;
        for (float t : theta)
            if (std::isfinite(t)) mx = std::max(mx, t);
        f.thetaScale = mx;
        const float inv = mx > 0.0f ? 1.0f / mx : 0.0f;
        f.theta.resize(theta.size());
        for (std::size_t i = 0; i < theta.size(); ++i) f.theta[i] = quantize(theta[i], inv);
    }
    if (vel && !vel->empty()) {
        float mx = 0.0f;
        for (float v : *vel)
            if (std::isfinite(v)) mx = std::max(mx, std::abs(v));
        f.velScale = mx;
        const float inv = mx > 0.0f ? 32767.0f / mx : 0.0f;
        f.vel.resize(vel->size());
        for (std::size_t i = 0; i < vel->size(); ++i) {
            const float v = std::isfinite((*vel)[i]) ? (*vel)[i] * inv : 0.0f;
            f.vel[i] = static_cast<std::int16_t>(std::lround(std::clamp(v, -32767.0f, 32767.0f)));
        }
    }
    const std::size_t b = (f.c.size() + f.theta.size() + f.vel.size()) * sizeof(std::uint16_t);
    std::lock_guard<std::mutex> lock(mutex_);
    frames_.push_back(std::move(f));
    bytes_ += b;
}

std::size_t FrameStore::size() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return frames_.size();
}

std::size_t FrameStore::bytes() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return bytes_;
}

void FrameStore::dropOldest(std::size_t count)
{
    std::lock_guard<std::mutex> lock(mutex_);
    count = std::min(count, frames_.size());
    for (std::size_t i = 0; i < count; ++i)
        bytes_ -= (frames_[i].c.size() + frames_[i].theta.size() + frames_[i].vel.size()) * sizeof(std::uint16_t);
    frames_.erase(frames_.begin(), frames_.begin() + static_cast<std::ptrdiff_t>(count));
    dropped_ += count;
}

std::size_t FrameStore::dropped() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return dropped_;
}

FrameStore::Info FrameStore::info(std::size_t i) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return i < frames_.size() ? frames_[i].info : Info{};
}

bool FrameStore::get(std::size_t i, std::vector<float>& c, std::vector<float>& theta, Info& info) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (i >= frames_.size()) return false;
    const Frame& f = frames_[i];
    info = f.info;
    c.resize(f.c.size());
    const float k = 1.0f / 65535.0f;
    for (std::size_t j = 0; j < f.c.size(); ++j) c[j] = f.c[j] * k;
    theta.resize(f.theta.size());
    const float kt = f.thetaScale / 65535.0f;
    for (std::size_t j = 0; j < f.theta.size(); ++j) theta[j] = f.theta[j] * kt;
    return true;
}

bool FrameStore::getVelocity(std::size_t i, std::vector<float>& vel) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (i >= frames_.size()) return false;
    const Frame& f = frames_[i];
    vel.resize(f.vel.size());
    const float k = f.velScale / 32767.0f;
    for (std::size_t j = 0; j < f.vel.size(); ++j) vel[j] = f.vel[j] * k;
    return true;
}
