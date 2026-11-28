# Existing Orca preset import

The fork retains its own installation and application-data identity. Startup seeds its preset library once from stock Orca's normal user-data location: the sibling OrcaSlicer application-data folder on Windows/macOS, or the OrcaSlicer XDG configuration folder on Linux, with the standard Flatpak locations as fallbacks. `ORCA_PRESET_IMPORT_SOURCE` selects a stock portable data directory elsewhere.

The importer reads the stock configuration without acquiring a source write lock or repairing its files. On Windows, a verified backup may supply configuration values during read-only recovery, while both original files remain unchanged.

Preset JSON and bundle metadata from the active account and default profile folders are copied into the fork's default and saved active-user folders. Existing destination presets win by name and filename. The stock active account takes precedence over its default folder. Invalid JSON and redirected profile directories are skipped; destination redirection is rejected. Writes use the normal destination preset lock and never replace an existing file.

Enabled printer models and materials are merged into the fork's choices. A fresh setup also retains preset selections, per-printer settings and basic language/theme/mode preferences. Existing fork selections remain unchanged. Cloud session tokens, device databases, caches and executable plugins are not imported.

The completion marker is saved in the fork configuration. Later stock changes can be brought over with normal preset-bundle import. The `nonplanar_import_orca_presets` configuration flag disables automatic discovery; automation seeds this flag as false so test instances remain independent of personal profiles.
