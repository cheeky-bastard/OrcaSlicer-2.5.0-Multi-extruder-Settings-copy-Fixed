#pragma once

#include "libslic3r/Point.hpp"
#include <vector>

namespace Slic3r::Nonplanar {
struct HeadEnvelope;

// Pairs of endpoints in millimetres, relative to the nozzle tip. Infinite
// gantry constraints have no finite surface and are excluded from the drawing.
std::vector<Vec3f> head_preview_outline(const HeadEnvelope &head);
}
