#include "fluid_field.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <utility>

namespace ampify::theme {

namespace {

constexpr int kW = FluidField::kWidth;
constexpr int kH = FluidField::kHeight;
constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kAspect = static_cast<float>(kW) / kH;
constexpr float kFastest = kH * 0.9f;  // cells a second
constexpr float kDrag = 1.45f;         // a second: the flow dies out in about two seconds without a force
constexpr float kWhirlForce = 1.2f;
constexpr float kEddyForce = .22f;
constexpr int kPressureSteps = 8;
constexpr double kShapeTurn = 0.035;   // radians a second: from one shape of the dyes to the other in a minute and a half

constexpr std::size_t At(int x, int y) { return static_cast<std::size_t>(y) * kW + static_cast<std::size_t>(x); }

// Without a branch, unlike std::clamp here: the hot loops call it several times a cell.
float Between(float value, float low, float high) { return std::min(std::max(value, low), high); }

float Share(int cell, int cells) { return (static_cast<float>(cell) + .5f) / static_cast<float>(cells); }

// Four neighbours of a point of the field and its place between them.
struct Spot {
    std::size_t corner;
    float tx, ty;

    Spot(float x, float y) {
        x = Between(x, 0.0f, kW - 1.001f);
        y = Between(y, 0.0f, kH - 1.001f);
        const int column = static_cast<int>(x);
        const int row = static_cast<int>(y);
        corner = At(column, row);
        tx = x - static_cast<float>(column);
        ty = y - static_cast<float>(row);
    }
    float Read(const float* grid) const {
        const float* p = grid + corner;
        const float top = p[0] + (p[1] - p[0]) * tx;
        const float bottom = p[kW] + (p[kW + 1] - p[kW]) * tx;
        return top + (bottom - top) * ty;
    }
};

struct Whorl {
    float x, y, radius, way;
};
// Two for each group of currents, turning against each other: they shear and stretch, never turn the whole picture.
constexpr std::array<Whorl, 6> kWhorls{{{.25f, .31f, .39f, 1}, {.68f, .64f, .39f, -1}, {.77f, .19f, .27f, 1},
                                        {.22f, .76f, .29f, -1}, {.48f, .47f, .44f, 1}, {.50f, .15f, .27f, -1}}};

// The small eddies: slanted waves that cross each other, each drifting at its own pace. A wave of the stream turns the
// flow without gathering anything.
struct Eddy {
    float across, down;  // waves in one height of the picture
    float drift;         // radians a second
};
constexpr std::array<Eddy, 6> kEddies{{{1.1f, 1.5f, .61f}, {-1.9f, 1.1f, -.83f}, {.6f, -2.4f, .97f}, {2.6f, .9f, -1.13f},
                                       {-1.4f, -2.7f, 1.31f}, {3.1f, -1.8f, -.71f}}};

}  // namespace

FluidField::FluidField(std::uint32_t seed) : m_drag(kDrag) {
    const std::size_t cells = static_cast<std::size_t>(kW) * kH;
    for (Grid* grid : {&m_dye, &m_ink, &m_dyeNext, &m_inkNext, &m_refresh, &m_u, &m_v, &m_next, &m_nextV, &m_pressure, &m_divergence}) {
        grid->assign(cells, 0.0f);
    }
    for (auto* grids : {&m_currentU, &m_currentV}) {
        for (Grid& grid : *grids) grid.assign(cells, 0.0f);
    }
    for (std::size_t i = 0; i < m_dyeShapes.size(); i++) {
        m_dyeShapes[i].assign(cells, 0.0f);
        m_inkShapes[i].assign(cells, 0.0f);
        Shape(m_dyeShapes[i], m_inkShapes[i], seed + static_cast<std::uint32_t>(i) * 7919);
    }
    m_dye = m_dyeShapes[0];
    m_ink = m_inkShapes[0];
    LayCurrents(1);
}

void FluidField::Become(const FluidLook& look) {
    m_speed = std::max(look.speed, 0.0f) / 100;
    m_drag = kDrag * std::exp2((look.viscosity - 50) / 30);
    m_smooth = std::clamp((look.viscosity - 50) / 50, 0.0f, 1.0f) * .8f;
    const float vortex = std::max(look.vortex, 1.0f) / 100;
    if (std::exchange(m_vortex, vortex) != vortex) LayCurrents(vortex);
}

// Broad diagonal folds for one dye, softer pools across them for the other.
void FluidField::Shape(Grid& dye, Grid& ink, std::uint32_t seed) {
    std::array<float, 4> p{};
    for (float& phase : p) {
        seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
        phase = static_cast<float>(seed) / 4294967296.0f * 2 * kPi;
    }
    for (int row = 0; row < kH; row++) {
        for (int column = 0; column < kW; column++) {
            const float x = Share(column, kW), y = Share(row, kH);
            const float wx = x + .12f * std::sin(5.1f * y + 2.5f * x + p[0]) + .07f * std::sin(9 * y - 3 * x + p[2]);
            const float wy = y + .17f * std::sin(5.2f * x - 1.9f * y + p[1]) + .07f * std::cos(8.4f * x + 2 * y + p[3]);
            const float fold = 3.7f * wx + 4.8f * wy + .67f * std::sin(4.4f * wx - 3.6f * wy + p[2]);
            const float cross = 5.6f * wx - 4 * wy + .73f * std::sin(4.5f * wy + 2.4f * wx + p[3]);
            const float broad = .5f + .5f * std::sin(fold);
            const float pools = .5f + .5f * std::sin(cross);
            dye[At(column, row)] = std::clamp(.12f + .69f * broad + .13f * pools, 0.0f, 1.0f);
            ink[At(column, row)] =
                std::clamp(.17f + .5f * pools + .16f * (1 - broad) + .12f * std::sin(fold + cross + p[1]), 0.0f, 1.0f);
        }
    }
}

void FluidField::LayCurrents(float size) {
    const float strength = std::pow(size, -.7f);  // small ones move less of the picture
    for (int row = 0; row < kH; row++) {
        for (int column = 0; column < kW; column++) {
            const std::size_t i = At(column, row);
            const float x = Share(column, kW), y = Share(row, kH);
            const float edge = std::sin(kPi * x) * std::sin(kPi * y);
            m_refresh[i] = .08f + .04f * (1 - edge);
            for (std::size_t group = 0; group < m_currentU.size(); group++) m_currentU[group][i] = m_currentV[group][i] = 0;
            for (std::size_t w = 0; w < kWhorls.size(); w++) {
                const Whorl& whorl = kWhorls[w];
                const float dx = (x - whorl.x) * kAspect / (whorl.radius * size);
                const float dy = (y - whorl.y) / (whorl.radius * size);
                const float force = std::exp(-(dx * dx + dy * dy) * 1.7f) * whorl.way * edge * strength;
                m_currentU[w / 2][i] -= dy * force;
                m_currentV[w / 2][i] += dx * force;
            }
        }
    }
}

void FluidField::Step(const FluidForces& forces, float seconds) {
    const float dt = std::clamp(seconds, 0.0f, 0.05f);
    if (!(dt > 0)) return;
    m_time += dt;
    const float kept = std::exp(-dt * m_drag);
    const float push = dt * kH;
    const auto drive = [&](Grid& flow, const std::array<Grid, 3>& currents) {
        const float* first = currents[0].data();
        const float* second = currents[1].data();
        const float* third = currents[2].data();
        const float a = push * forces.currents[0], b = push * forces.currents[1], c = push * forces.currents[2];
        float* speed = flow.data();
        for (std::size_t i = 0; i < flow.size(); i++) speed[i] = speed[i] * kept + first[i] * a + second[i] * b + third[i] * c;
    };
    drive(m_u, m_currentU);
    drive(m_v, m_currentV);
    if (forces.whirls) {
        for (const FluidWhirl& whirl : *forces.whirls) Whirl(whirl);
    }
    if (forces.turbulence > 0) Eddies(dt * kH * kEddyForce * forces.turbulence);
    if (m_smooth > 0) Thicken();
    HoldEdges();
    CarryFlow(dt);
    KeepVolume();
    CarryDyes(dt, std::max(forces.surge, 0.0f));
}

void FluidField::Whirl(const FluidWhirl& whirl) {
    const float radius = std::clamp(whirl.radius * m_vortex, .035f, .35f);
    const float force = std::clamp(whirl.curl, -1.0f, 1.0f) * kWhirlForce * kH;
    for (int row = 1; row < kH - 1; row++) {
        const float dy = (Share(row, kH) - whirl.y) / radius;
        if (std::abs(dy) >= 2) continue;
        for (int column = 1; column < kW - 1; column++) {
            const float dx = (Share(column, kW) - whirl.x) * kAspect / radius;
            const float away = dx * dx + dy * dy;
            if (away >= 4) continue;
            const float turn = std::exp(-away * 2) * force;
            m_u[At(column, row)] -= dy * turn;
            m_v[At(column, row)] += dx * turn;
        }
    }
}

void FluidField::Eddies(float strength) {
    std::array<float, kW> acrossSin{}, acrossCos{};
    for (const Eddy& eddy : kEddies) {
        const float wide = 2 * kPi * eddy.across / m_vortex, tall = 2 * kPi * eddy.down / m_vortex;
        const float length = std::hypot(eddy.across, eddy.down);
        const float right = -strength * eddy.down / length, below = strength * eddy.across / length;
        for (int x = 0; x < kW; x++) {
            const float angle = Share(x, kW) * kAspect * wide + static_cast<float>(m_time * eddy.drift);
            acrossSin[static_cast<std::size_t>(x)] = std::sin(angle);
            acrossCos[static_cast<std::size_t>(x)] = std::cos(angle);
        }
        for (int y = 0; y < kH; y++) {
            const float rowSin = std::sin(Share(y, kH) * tall), rowCos = std::cos(Share(y, kH) * tall);
            float* u = m_u.data() + At(0, y);
            float* v = m_v.data() + At(0, y);
            for (std::size_t x = 0; x < kW; x++) {
                const float wave = acrossSin[x] * rowCos + acrossCos[x] * rowSin;
                u[x] += right * wave;
                v[x] += below * wave;
            }
        }
    }
}

// Each speed goes some way to that of its neighbours: broad, slow folds.
void FluidField::Thicken() {
    for (auto [flow, next] : {std::pair{&m_u, &m_next}, std::pair{&m_v, &m_nextV}}) {
        const float* from = flow->data();
        float* to = next->data();
        *next = *flow;
        for (std::size_t i = kW; i < At(0, kH - 1); i++) {
            to[i] = from[i] + m_smooth * (.25f * (from[i - 1] + from[i + 1] + from[i - kW] + from[i + kW]) - from[i]);
        }
        std::swap(*flow, *next);
    }
}

// Nothing crosses the edges, and the flow drags along them.
void FluidField::HoldEdges() {
    for (float& speed : m_u) speed = Between(speed, -kFastest, kFastest);
    for (float& speed : m_v) speed = Between(speed, -kFastest, kFastest);
    for (int x = 0; x < kW; x++) {
        for (int y : {0, kH - 1}) m_v[At(x, y)] = 0, m_u[At(x, y)] *= .55f;
    }
    for (int y = 0; y < kH; y++) {
        for (int x : {0, kW - 1}) m_u[At(x, y)] = 0, m_v[At(x, y)] *= .55f;
    }
}

void FluidField::CarryFlow(float seconds) {
    for (int y = 0; y < kH; y++) {
        for (int x = 0; x < kW; x++) {
            const std::size_t i = At(x, y);
            const Spot from(static_cast<float>(x) - m_u[i] * seconds, static_cast<float>(y) - m_v[i] * seconds);
            m_next[i] = from.Read(m_u.data());
            m_nextV[i] = from.Read(m_v.data());
        }
    }
    std::swap(m_u, m_next);
    std::swap(m_v, m_nextV);
    HoldEdges();
}

// Takes out what gathers or spreads, so only turning and shearing are left. A fixed number of passes: near enough for
// the eye, and the same cost every frame.
void FluidField::KeepVolume() {
    std::fill(m_pressure.begin(), m_pressure.end(), 0.0f);
    for (int y = 1; y < kH - 1; y++) {
        for (std::size_t i = At(1, y); i < At(kW - 1, y); i++) {
            m_divergence[i] = .5f * (m_u[i + 1] - m_u[i - 1] + m_v[i + kW] - m_v[i - kW]);
        }
    }
    for (int pass = 0; pass < kPressureSteps; pass++) {
        // Plain pointers: the compiler then works on several cells at a time.
        const float* from = m_pressure.data();
        const float* divergence = m_divergence.data();
        float* to = m_next.data();
        for (std::size_t i = kW; i < At(0, kH - 1); i++) {
            to[i] = .25f * (from[i - 1] + from[i + 1] + from[i - kW] + from[i + kW] - divergence[i]);
        }
        for (int x = 1; x < kW - 1; x++) m_next[At(x, 0)] = m_next[At(x, 1)], m_next[At(x, kH - 1)] = m_next[At(x, kH - 2)];
        for (int y = 0; y < kH; y++) m_next[At(0, y)] = m_next[At(1, y)], m_next[At(kW - 1, y)] = m_next[At(kW - 2, y)];
        std::swap(m_pressure, m_next);
    }
    for (int y = 1; y < kH - 1; y++) {
        for (std::size_t i = At(1, y); i < At(kW - 1, y); i++) {
            m_u[i] -= .5f * (m_pressure[i + 1] - m_pressure[i - 1]);
            m_v[i] -= .5f * (m_pressure[i + kW] - m_pressure[i - kW]);
        }
    }
    HoldEdges();
}

// MacCormack: carried forward, then back, and corrected by half of what the round trip lost, within the values around it.
// A plain carry blurs the folds away in seconds. The dyes also come back slowly to a shape that itself changes over
// minutes: without it an hour of music would stir them into one flat colour. Both dyes at once: they move alike.
void FluidField::CarryDyes(float seconds, float surge) {
    const float carried = seconds * m_speed * (1 + surge);  // the way back to the shapes too: a surge alone would stir the dyes flat
    const float* u = m_u.data();
    const float* v = m_v.data();
    const auto place = [u, v](int x, int y, float way) {
        const std::size_t i = At(x, y);
        return Spot(static_cast<float>(x) + u[i] * way, static_cast<float>(y) + v[i] * way);
    };
    for (int y = 0; y < kH; y++) {
        for (int x = 0; x < kW; x++) {
            const Spot from = place(x, y, -carried);
            m_next[At(x, y)] = from.Read(m_dye.data());
            m_nextV[At(x, y)] = from.Read(m_ink.data());
        }
    }
    const float turn = .5f + .5f * static_cast<float>(std::cos(m_time * kShapeTurn));
    const auto correct = [&](const Grid& dye, const Grid& moved, const Shapes& shapes, const Spot& from, const Spot& to,
                             std::size_t i) {
        const float* p = dye.data() + from.corner;
        const float low = std::min(std::min(p[0], p[1]), std::min(p[kW], p[kW + 1]));
        const float high = std::max(std::max(p[0], p[1]), std::max(p[kW], p[kW + 1]));
        const float value = Between(moved[i] + .5f * (dye[i] - to.Read(moved.data())), low, high);
        const float shape = shapes[1][i] + (shapes[0][i] - shapes[1][i]) * turn;
        return value + (shape - value) * m_refresh[i] * carried;
    };
    for (int y = 0; y < kH; y++) {
        for (int x = 0; x < kW; x++) {
            const std::size_t i = At(x, y);
            const Spot from = place(x, y, -carried);
            const Spot to = place(x, y, carried);
            m_dyeNext[i] = correct(m_dye, m_next, m_dyeShapes, from, to, i);
            m_inkNext[i] = correct(m_ink, m_nextV, m_inkShapes, from, to, i);
        }
    }
    std::swap(m_dye, m_dyeNext);
    std::swap(m_ink, m_inkNext);
}

float FluidField::Speed() const {
    float sum = 0;
    for (std::size_t i = 0; i < m_u.size(); i++) sum += m_u[i] * m_u[i] + m_v[i] * m_v[i];
    return std::sqrt(sum / static_cast<float>(m_u.size())) / kH;
}

}  // namespace ampify::theme
