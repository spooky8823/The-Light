// Roads: centre lines with a finished surface height, cut into the terrain and drawn on top of it.
// Pure C++ (no raylib) so the world maths stays testable headless. world.hpp decides WHERE the roads go;
// this file knows how a road reshapes the ground around it and how to answer "am I on the paving?".
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace roads {

struct Sample {
    double x, z;    // centre line
    double y;       // finished surface height
    double hw;      // half width of the paving here (roads can flare at junctions and widen at the end)
    double s;       // distance along the road from its start
};

struct Road {
    std::vector<Sample> p;
};

// How a road is cut into the terrain ------------------------------------------------------------------------
// The terrain is only sampled every GRID metres, and a mesh triangle that touches the paving must lie *under*
// it. A triangle's corners are at most one grid diagonal (4*sqrt(2) = 5.7 m) from the point it covers, so the
// ground is levelled for kShoulder = 5.8 m beyond the paving. Past that it blends back to the natural terrain,
// over a distance that grows with how much earth had to be moved (gentle embankments, not walls).
inline constexpr double kBedDepth = 0.30;       // terrain sits this far under the paving: a visible kerb
inline constexpr double kShoulder = 5.8;
inline constexpr double kBlendMin = 10.0, kBlendMax = 46.0, kBlendPerMetre = 1.3;
inline constexpr double kReach = kShoulder + 4.5 + kBlendMax + 2.0;   // nothing is affected beyond this
inline constexpr double kCell = 128.0;
inline constexpr std::size_t kClusterGap = 48;  // segments; passes of a spiral are much further apart than this

inline double smoothstep(double a, double b, double x) {
    const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

class Network {
public:
    // Returns the road's index.
    int add(Road r) {
        roads_.push_back(std::move(r));
        return (int)roads_.size() - 1;
    }
    const std::vector<Road>& roads() const { return roads_; }

    // Call once after the last add().
    void index() {
        segs_.clear();
        cells_.clear();
        double x0 = 1e30, z0 = 1e30, x1 = -1e30, z1 = -1e30;
        for (std::size_t r = 0; r < roads_.size(); ++r) {
            const auto& p = roads_[r].p;
            for (std::size_t i = 0; i + 1 < p.size(); ++i) segs_.push_back({(uint32_t)r, (uint32_t)i});
            for (const Sample& q : p) {
                x0 = std::min(x0, q.x); x1 = std::max(x1, q.x);
                z0 = std::min(z0, q.z); z1 = std::max(z1, q.z);
            }
        }
        if (segs_.empty()) return;
        ox_ = std::floor((x0 - kReach) / kCell) * kCell;
        oz_ = std::floor((z0 - kReach) / kCell) * kCell;
        nx_ = (int)std::ceil((x1 + kReach - ox_) / kCell) + 1;
        nz_ = (int)std::ceil((z1 + kReach - oz_) / kCell) + 1;
        cells_.assign((std::size_t)nx_ * (std::size_t)nz_, {});
        for (std::size_t id = 0; id < segs_.size(); ++id) {
            const Sample& a = roads_[segs_[id].road].p[segs_[id].i];
            const Sample& b = roads_[segs_[id].road].p[segs_[id].i + 1];
            const int cx0 = cellX(std::min(a.x, b.x) - kReach), cx1 = cellX(std::max(a.x, b.x) + kReach);
            const int cz0 = cellZ(std::min(a.z, b.z) - kReach), cz1 = cellZ(std::max(a.z, b.z) + kReach);
            for (int cz = cz0; cz <= cz1; ++cz)
                for (int cx = cx0; cx <= cx1; ++cx)
                    cells_[(std::size_t)cz * (std::size_t)nx_ + (std::size_t)cx].push_back((uint32_t)id);
        }
    }

    // Reshape the terrain around the roads. `natural` is the height without roads; the result is the terrain
    // actually drawn and walked on. *weight (optional) receives 0..1: how much of the point is road bed.
    double carve(double x, double z, double natural, double* weight = nullptr) const {
        if (weight != nullptr) *weight = 0.0;
        const std::vector<uint32_t>* list = cell(x, z);
        if (list == nullptr || list->empty()) return natural;

        double sumDelta = 0.0, sumW = 0.0, ceiling = 1e30;
        Hit best{};
        bool have = false;
        std::size_t lastId = 0;
        uint32_t lastRoad = 0;
        auto flush = [&]() {
            if (!have) return;
            const double flat = best.hw + kShoulder;
            const double bench = best.y - kBedDepth;
            have = false;
            if (best.d >= flat + kBlendMax) return;
            const double blend = std::clamp(kBlendMin + kBlendPerMetre * std::fabs(natural - bench), kBlendMin, kBlendMax);
            const double w = 1.0 - smoothstep(flat, flat + blend, best.d);
            sumDelta += w * (bench - natural);
            sumW += w;
            // Never let overlapping roads (a junction) lift the ground into another road's paving.
            if (best.d <= flat + 0.5) ceiling = std::min(ceiling, bench + 2.0 * std::max(0.0, best.d - (flat - 0.5)));
        };
        for (uint32_t id : *list) {
            const Seg& sg = segs_[id];
            if (have && (sg.road != lastRoad || id - lastId > kClusterGap)) flush();
            Hit h;
            if (!project(sg, x, z, h)) continue;
            if (!have || h.d < best.d) { best = h; have = true; }
            lastId = id;
            lastRoad = sg.road;
        }
        flush();
        if (sumW <= 0.0) return natural;
        if (weight != nullptr) *weight = std::min(1.0, sumW);
        return std::min(natural + sumDelta / std::max(1.0, sumW), ceiling);
    }

    // Is (x,z) on the paving? If so, y is the surface height there.
    bool surface(double x, double z, double& y) const {
        const std::vector<uint32_t>* list = cell(x, z);
        if (list == nullptr) return false;
        bool on = false;
        double bestD = 1e30;
        for (uint32_t id : *list) {
            Hit h;
            if (!project(segs_[id], x, z, h) || h.d > h.hw || h.d >= bestD) continue;
            bestD = h.d;
            y = h.y;
            on = true;
        }
        return on;
    }

private:
    struct Seg { uint32_t road, i; };
    struct Hit { double d, y, hw; };

    int cellX(double x) const { return std::clamp((int)std::floor((x - ox_) / kCell), 0, nx_ - 1); }
    int cellZ(double z) const { return std::clamp((int)std::floor((z - oz_) / kCell), 0, nz_ - 1); }
    const std::vector<uint32_t>* cell(double x, double z) const {
        if (cells_.empty()) return nullptr;
        const int cx = (int)std::floor((x - ox_) / kCell), cz = (int)std::floor((z - oz_) / kCell);
        if (cx < 0 || cz < 0 || cx >= nx_ || cz >= nz_) return nullptr;
        return &cells_[(std::size_t)cz * (std::size_t)nx_ + (std::size_t)cx];
    }

    // Distance from (x,z) to the segment, with the road's height and half width interpolated at the closest point.
    bool project(const Seg& sg, double x, double z, Hit& out) const {
        const Sample& a = roads_[sg.road].p[sg.i];
        const Sample& b = roads_[sg.road].p[sg.i + 1];
        const double dx = b.x - a.x, dz = b.z - a.z;
        const double len2 = dx * dx + dz * dz;
        if (len2 <= 1e-12) return false;
        const double u = std::clamp(((x - a.x) * dx + (z - a.z) * dz) / len2, 0.0, 1.0);
        const double px = a.x + dx * u - x, pz = a.z + dz * u - z;
        const double d2 = px * px + pz * pz;
        if (d2 > kReach * kReach) return false;
        out.d = std::sqrt(d2);
        out.y = a.y + (b.y - a.y) * u;
        out.hw = a.hw + (b.hw - a.hw) * u;
        return true;
    }

    std::vector<Road> roads_;
    std::vector<Seg> segs_;
    std::vector<std::vector<uint32_t>> cells_;
    double ox_ = 0, oz_ = 0;
    int nx_ = 0, nz_ = 0;
};

// Helpers for building roads ---------------------------------------------------------------------------------

// Re-space a polyline at a fixed distance. Returns samples with s filled in (y and hw left at 0).
inline std::vector<Sample> resample(const std::vector<Sample>& in, double step) {
    std::vector<Sample> out;
    if (in.size() < 2) return out;
    std::vector<double> cum(in.size(), 0.0);
    for (std::size_t i = 1; i < in.size(); ++i)
        cum[i] = cum[i - 1] + std::hypot(in[i].x - in[i - 1].x, in[i].z - in[i - 1].z);
    const double total = cum.back();
    const int n = std::max(2, (int)std::round(total / step) + 1);
    std::size_t j = 0;
    for (int k = 0; k < n; ++k) {
        const double s = total * k / (n - 1);
        while (j + 2 < in.size() && cum[j + 1] < s) ++j;
        const double span = std::max(1e-9, cum[j + 1] - cum[j]);
        const double u = std::clamp((s - cum[j]) / span, 0.0, 1.0);
        Sample q{};
        q.x = in[j].x + (in[j + 1].x - in[j].x) * u;
        q.z = in[j].z + (in[j + 1].z - in[j].z) * u;
        q.s = s;
        out.push_back(q);
    }
    return out;
}

// Finished surface height: follow the (smoothed) natural ground, but never climb or fall faster than maxGrade.
// If startY is given the road is pinned to it at the first sample (so a branch meets its parent road exactly).
inline void designProfile(std::vector<Sample>& p, const std::vector<double>& ground, double smoothMetres,
                          double maxGrade, bool pinStart, double startY) {
    const std::size_t n = p.size();
    if (n == 0) return;
    const double step = n > 1 ? p[1].s - p[0].s : 1.0;
    const int k = std::max(1, (int)std::round(smoothMetres / step));
    std::vector<double> y(n);
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t lo = i > (std::size_t)k ? i - (std::size_t)k : 0, hi = std::min(n - 1, i + (std::size_t)k);
        double sum = 0.0;
        for (std::size_t j = lo; j <= hi; ++j) sum += ground[j];
        y[i] = sum / (double)(hi - lo + 1);
    }
    if (pinStart) y[0] = startY;
    const double dy = maxGrade * step;
    for (std::size_t i = 1; i < n; ++i) y[i] = std::clamp(y[i], y[i - 1] - dy, y[i - 1] + dy);
    if (!pinStart)
        for (std::size_t i = n - 1; i-- > 0;) y[i] = std::clamp(y[i], y[i + 1] - dy, y[i + 1] + dy);
    for (std::size_t i = 0; i < n; ++i) p[i].y = y[i];
}

} // namespace roads