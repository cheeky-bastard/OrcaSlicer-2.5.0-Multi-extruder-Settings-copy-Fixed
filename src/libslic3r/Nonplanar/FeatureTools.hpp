#pragma once

namespace Slic3r { class PrintObject; }

namespace Slic3r::Nonplanar {
// Fixed-head toolchangers with separate feature filaments.
bool has_feature_filaments(const PrintObject &object);
bool feature_tools_requested(const PrintObject &object);
}
