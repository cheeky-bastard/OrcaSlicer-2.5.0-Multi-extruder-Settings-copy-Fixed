# Non-planar test models

These model assets come from [PancakeSlicer](https://github.com/ZimengXiong/PancakeSlicer) by ZimengXiong and contributors, commit 4b1599d0e48d002e68f4a09c141dabab8e7ca6d8. They are distributed under AGPL-3.0; see LICENSE.txt and PROVENANCE.json for original paths and SHA-256 hashes.

The starter selection follows Pancake's web/src/components/FirstRun.tsx: serpentine waves, four pyramids, chevron ridges, ripple cylinder and wavy cylinder, with 22 angle variants. Unsuffixed source models are the 10-degree variants; their local filenames include -10 for clarity. Asset bytes are unchanged.

In Prepare, right-click the bed, plate or an object and choose **Non Planar Test models**, then a family and angle. Models load as geometry using the current printer, filament and process settings. Loading a model does not enable non-planar slicing automatically. The angle is the nominal surface slope, not a qualified head-clearance limit.

## Adding contributed models

Add the geometry under this directory, along with its author, source and redistribution license. Add a group or model to catalog.json:

```json
{
  "schema": "orca.nonplanar_test_models.v1",
  "groups": [{
    "label": "Clearance tests",
    "models": [{"label": "30 degrees", "file": "clearance/angle-30.stl"}]
  }]
}
```

Keep the existing groups when extending the catalog. Group labels must be unique, and model labels must be unique within each group. Filenames must be relative paths inside this directory, use forward slashes and end in .drc, .stl, .3mf or .obj. A 3MF entry loads geometry rather than its printer/process configuration. Missing files are disabled in the menu. Restart the application after editing the catalog. No C++ menu change is needed for additional groups or models.

The native [TestModels] checks validate the catalog and import every listed model, checking finite vertices, positive dimensions and nonzero volume.
