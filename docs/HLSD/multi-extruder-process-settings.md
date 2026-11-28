# Multi-extruder process settings

The process copy control compares all per-tool print settings from the selected tool to compatible active tools across every process page. Its candidates include saved and default values, because equality with the saved preset does not imply equality between tools. Candidate construction reads the configuration directly and does not depend on active or lazily constructed page widgets. The existing multi-column dialog selects the destination values. Printer and filament synchronization retain their existing behavior.

Destination eligibility uses the printer's active extruder count, drive type and nozzle-volume compatibility. It has no fixed tool-count limit. Copying resolves physical tools to their process variant columns, including hybrid nozzle layouts. Short value vectors use their first value for missing columns. Routing metadata is excluded.

`ProcessSettingsSync.hpp` holds the window-independent candidate enumeration, destination eligibility and selected-value copy operations used by the GUI and native tests.

The editor and slicing normalization reuse `ensure_process_variant_columns` from `ProcessSettings.hpp`. It synthesizes missing process-column metadata from the printer's variant layout and extends short value vectors before editing, retaining existing individual values and hybrid columns.

**Process (Global) → Others → Tool settings → Share print settings across tools** is an Advanced setting saved in the process preset. It defaults to off. When enabled, the first process column supplies every tool's process values during slicing, including object, part and layer overrides. The process tool selector and copy control are disabled while sharing is active.

Sharing operates on the slicing configuration. Independent values remain in the editable preset and become active again when sharing is disabled. Printer parameters, filament parameters and tool routing remain independent. Switching the option invalidates the slice.

When independent process settings are enabled, the tool selector and whole-process copy action remain available on all process pages, including Others. The selected nozzle variant is copied; other stored variants remain independent. A confirmed global process copy marks the edited preset dirty and updates slicing. Availability follows the configured mode rather than a previously disabled widget; rebuilding enables the selector before selection events remap its fields. Preset loading and undo/reset also synchronize the selector state.

Regression coverage includes a sanitized four-tool, eight-column configuration derived from an example project, complete difference discovery and copying across pages, saved first-layer and wall speeds, all source/destination pairs for representative tool counts through twelve, variant-slot mapping, short vectors, incompatible destinations, scope boundaries, default-off behavior, retained independent values, and four-tool slicing configuration transitions.
