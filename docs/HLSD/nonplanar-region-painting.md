# Non-planar region painting

The Non-planar region painting gizmo writes include/exclude annotations to model-part surfaces. It shares Orca's painting engine and the existing non-planar facet storage, undo history and 3MF serialization. Existing seam and filament annotations are separate.

## Tools

- Circle and Sphere apply the existing brush strokes.
- Height range paints every model-part surface intersecting the horizontal band from the clicked world-space height upward. Its thickness uses Orca's existing 0.1–8 mm range. Ctrl/Command-wheel adjusts the thickness. The shared selector splits triangles at the band's boundaries and respects part/instance transformations.
- Fill previews and paints connected surface patches. Smart fill angle controls how far the connected patch spreads across changes in face angle. It uses the support painter's smart-fill engine and hover contour, including live angle changes.

Left click includes a region, right click excludes it, and Shift-click erases. Erase all clears only non-planar annotations. The painting toolbar's existing tool shortcuts also select Height range and Fill while this gizmo is active.

## Surface-angle preview

Highlight surface angles is a visual overlay independent of painting. Maximum surface angle is measured from horizontal: zero is a flat top, ninety is a vertical wall. The overlay highlights upward-facing surfaces whose slope is at or below the selected angle; downward-facing surfaces and vertical walls are excluded. It uses inverse-transpose world normals and the build plate's up direction, so rotation, mirroring, nonuniform scale and tilted-plate orientation use the same coordinate frame as the painter.

Include highlighted and Exclude highlighted apply the current surface-angle criterion to every model part in the selected object, including disconnected patches. Only qualifying original facets are replaced; painting on other facets is preserved. The actions use the same inverse-transpose normals, build-plate up vector and numerical tolerance as the overlay, and each click is one gizmo undo action. The buttons are disabled while highlighting is off.

Both shader versions implement this overlay. Each drawing pass sets its uniforms explicitly and clears the active flag on exit. Other painters retain their existing support-overhang highlighting and default appearance. The overlay and its angle do not create facet annotations or modify slicing settings.

## Slicing scope

These tools select surface regions, rather than adding process height-range modifiers. The existing non-planar region-mask pipeline consumes the painted upward-facing surfaces as projected include/exclude areas. A height-painted band therefore has the same slicing meaning as applying the brush to those same facets; it does not independently restrict every generated path to that Z interval. Non-planar slicing still needs to be enabled, and its geometry and clearance checks remain in effect.
