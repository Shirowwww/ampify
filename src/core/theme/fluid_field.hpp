#pragma once
// The moving matter of `content: fluid`: two dyes carried by a small incompressible flow. Forces bend and curl the flow, the
// flow carries the dyes, so the picture folds instead of sliding or zooming. Portable; drawn by
// src/win/artwork/fluid_painter.*. From the mock-up of issue #53.

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "fluid_look.hpp"

namespace ampify::theme {

// A local whirl, in shares of the field: `curl` from -1 to 1 is its strength and way.
struct FluidWhirl {
    float x = 0.5f, y = 0.5f, radius = 0.1f, curl = 0;
};

// What pushes the flow during one step.
struct FluidForces {
    std::array<float, 3> currents{};                    // strength of each group of standing currents
    float turbulence = 0;                               // strength of the small eddies all over
    float surge = 0;                                    // how much faster the flow carries the dyes: 1 is twice
    std::optional<std::array<FluidWhirl, 2>> whirls;    // a hit of the bass: two whirls turning against each other
};

class FluidField {
public:
    static constexpr int kWidth = 128;
    static constexpr int kHeight = 72;

    // `seed` is not 0.
    explicit FluidField(std::uint32_t seed = 0x38B13);

    // Takes the speed, the viscosity and the size of the whirls of `look`, without starting again.
    void Become(const FluidLook& look);
    void Step(const FluidForces& forces, float seconds);

    // kWidth x kHeight values from 0 to 1, row by row.
    const std::vector<float>& Dye() const { return m_dye; }
    const std::vector<float>& Ink() const { return m_ink; }
    // Root mean square of the speed, in heights a second.
    float Speed() const;

private:
    using Grid = std::vector<float>;
    using Shapes = std::array<Grid, 2>;

    static void Shape(Grid& dye, Grid& ink, std::uint32_t seed);
    void LayCurrents(float size);
    void Eddies(float strength);
    void Thicken();
    void Whirl(const FluidWhirl& whirl);
    void HoldEdges();
    void CarryFlow(float seconds);
    void KeepVolume();
    void CarryDyes(float seconds, float surge);

    Grid m_dye, m_ink, m_dyeNext, m_inkNext;
    Shapes m_dyeShapes, m_inkShapes;  // what the dyes come back to, one then the other
    Grid m_refresh;                   // how fast, a second
    double m_time = 0;
    float m_speed = 1, m_drag, m_smooth = 0, m_vortex = 1;
    Grid m_u, m_v;  // the flow, in cells a second
    std::array<Grid, 3> m_currentU, m_currentV;
    Grid m_next, m_nextV, m_pressure, m_divergence;  // scratch
};

}  // namespace ampify::theme
