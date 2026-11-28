#pragma once

#include "PrintConfig.hpp"

namespace Slic3r {

// Prepare editable process columns while preserving authored values and routing.
void ensure_process_variant_columns(DynamicPrintConfig& config, const DynamicPrintConfig& printer_config);

} // namespace Slic3r
