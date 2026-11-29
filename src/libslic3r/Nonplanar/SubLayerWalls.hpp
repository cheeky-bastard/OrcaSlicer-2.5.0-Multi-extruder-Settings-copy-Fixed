#pragma once

#include <string>

namespace Slic3r {
class PrintObject;
class PrintRegion;
}

namespace Slic3r::Nonplanar {

// Full Spectrum owns sublayer heights; the stored half-wall choices remain unchanged.
bool sublayer_walls_enabled(const PrintObject &object, const PrintRegion &region);

std::string split_sublayer_walls(PrintObject &object);

}
