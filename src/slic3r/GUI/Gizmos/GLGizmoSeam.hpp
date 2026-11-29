#ifndef slic3r_GLGizmoSeam_hpp_
#define slic3r_GLGizmoSeam_hpp_

#include "GLGizmoPainterBase.hpp"
#include "slic3r/GUI/Gizmos/GLGizmoBase.hpp"
#include <string>
#include <wx/string.h>
#include <map>
#include <vector>
#include <utility>

namespace Slic3r::GUI {

class GLGizmoSeam : public GLGizmoPainterBase
{
public:
    enum class FacetTarget { Seam, Nonplanar };

    GLGizmoSeam(GLCanvas3D& parent, const std::string& icon_filename, unsigned int sprite_id,
                FacetTarget target = FacetTarget::Seam);

    void render_painter_gizmo() override;

    bool on_tool_shortcut(Shortcut shortcut) override;

protected:
    // BBS
    void on_set_state() override;

    wchar_t  m_current_tool = 0;
    void on_render_input_window(float x, float y, float bottom_limit) override;
    std::string on_get_name() const override;
    PainterGizmoType get_painter_type() const override;
    float get_surface_slope_highlight_angle() const override
    { return m_target == FacetTarget::Nonplanar && m_highlight_surface_slopes ? m_surface_slope_angle : -1.f; }

    void tool_changed(wchar_t old_tool, wchar_t new_tool);

    wxString handle_snapshot_action_name(bool shift_down, Button button_down) const override;

    std::string get_gizmo_entering_text() const override { return m_target == FacetTarget::Nonplanar ? _u8L("Entering non-planar painting") : _u8L("Entering seam painting"); }
    std::string get_gizmo_leaving_text() const override { return m_target == FacetTarget::Nonplanar ? _u8L("Leaving non-planar painting") : _u8L("Leaving Seam painting"); }
    std::string get_action_snapshot_name() const override { return m_target == FacetTarget::Nonplanar ? _u8L("Paint-on non-planar editing") : _u8L("Paint-on seam editing"); }
    static const constexpr float      CursorRadiusMin = 0.05f; // cannot be zero

    const float get_cursor_radius_min() const override { return CursorRadiusMin; }

private:
    FacetTarget m_target;
    bool m_highlight_surface_slopes = false;
    float m_surface_slope_angle = 30.f;
    bool has_painted_facets() const;
    void paint_highlighted_surfaces(EnforcerBlockerType state);
    bool on_init() override;

    //BBS:remove const
    void update_model_object() override;
    //BBS: add logic to distinguish the first_time_update and later_update
    void update_from_model_object(bool first_update = false) override;

    void on_opening() override {}
    void on_shutdown() override;

    // This map holds all translated description texts, so they can be easily referenced during layout calculations
    // etc. When language changes, GUI is recreated and this class constructed again, so the change takes effect.
    std::map<std::string, wxString> m_desc;

    // Contains all shortcuts in the format of {shortcut, description}, e.g. {alt + _L("Left mouse button"), _L("Part_selection")}
    std::vector<std::pair<wxString, wxString>> m_shortcuts;
};



} // namespace Slic3r::GUI


#endif // slic3r_GLGizmoSeam_hpp_
