#include "GLGizmoSeam.hpp"

#include "libslic3r/Model.hpp"
#include "libslic3r/TriangleSelector.hpp"
#include "libslic3r/TriangleMesh.hpp"
#include "libslic3r/Geometry.hpp"

//#include "slic3r/GUI/3DScene.hpp"
#include "slic3r/GUI/GLCanvas3D.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/Shortcuts.hpp"
#include "slic3r/GUI/ImGuiWrapper.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/GUI/GUI_ObjectList.hpp"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/Utils/UndoRedo.hpp"
#include "GLGizmoUtils.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <glad/gl.h>
#include <string>
#include "slic3r/GUI/Gizmos/GLGizmoPainterBase.hpp"
#include "slic3r/GUI/Gizmos/GLGizmosManager.hpp"
#include <imgui.h>
#include "slic3r/GUI/Gizmos/GLGizmoBase.hpp"
#include "libslic3r/Format/bbs_3mf.hpp"
#include "slic3r/GUI/Event.hpp"
#include <wx/busycursor.h>
#include <vector>
#include "libslic3r/Color.hpp"
#include "slic3r/GUI/3DScene.hpp"
#include <memory>
#include "slic3r/GUI/GUI_Utils.hpp"


namespace Slic3r::GUI {



void GLGizmoSeam::on_shutdown()
{
    m_parent.toggle_model_objects_visibility(true);
}



bool GLGizmoSeam::on_init()
{
    if (m_target == FacetTarget::Seam)
        m_shortcut = Shortcut::GizmoSeam;

    const wxString ctrl  = GUI::shortkey_ctrl_prefix();
    const wxString shift = GUI::shortkey_shift_prefix();

    m_desc["cursor_size"]      = _L("Brush size");
    m_desc["tool_type"]        = _L("Tool type");
    m_desc["enforce"]          = (m_target == FacetTarget::Nonplanar ? _L("Include non-planar region") : _L("Enforce seam"));
    m_desc["block"]            = (m_target == FacetTarget::Nonplanar ? _L("Exclude non-planar region") : _L("Block seam"));
    m_desc["remove"]           = _L("Erase");
    m_desc["remove_all"]       = _L("Erase all");
    m_desc["circle"]           = _L("Circle");
    m_desc["sphere"]           = _L("Sphere");
    m_desc["height_range"]     = _L("Height range");
    m_desc["smart_fill_angle"] = _L("Smart fill angle");
    m_desc["surface_angle"] = _L("Maximum surface angle");

    m_shortcuts = {
        {_L("Left mouse button"),           m_desc["enforce"]},
        {_L("Right mouse button"),          m_desc["block"]},
        {shift + _L("Left mouse button"),   m_desc["remove"]},
        {ctrl + _L("Mouse wheel"),          m_desc["cursor_size"]}
    };

    return true;
}

GLGizmoSeam::GLGizmoSeam(GLCanvas3D& parent, const std::string& icon_filename, unsigned int sprite_id, FacetTarget target)
    : GLGizmoPainterBase(parent, icon_filename, sprite_id), m_current_tool(ImGui::CircleButtonIcon), m_target(target)
{

}


std::string GLGizmoSeam::on_get_name() const
{
    return m_target == FacetTarget::Nonplanar ? _u8L("Non-planar region painting") : _u8L("Seam painting");
}



void GLGizmoSeam::render_painter_gizmo()
{
    const Selection& selection = m_parent.get_selection();

    glsafe(::glEnable(GL_BLEND));
    glsafe(::glEnable(GL_DEPTH_TEST));

    render_triangles(selection);

    m_c->object_clipper()->render_cut();
    m_c->instances_hider()->render_cut();
    render_cursor();

    glsafe(::glDisable(GL_BLEND));
}

bool GLGizmoSeam::on_tool_shortcut(Shortcut shortcut)
{
    switch (shortcut) {
    case Shortcut::PaintToolSphere: m_current_tool = ImGui::SphereButtonIcon; break;
    case Shortcut::PaintToolCircle: m_current_tool = ImGui::CircleButtonIcon; break;
    case Shortcut::PaintToolFill:
        if (m_target != FacetTarget::Nonplanar) return false;
        m_current_tool = ImGui::FillButtonIcon;
        break;
    case Shortcut::PaintToolHeightRange:
        if (m_target != FacetTarget::Nonplanar) return false;
        m_current_tool = ImGui::HeightRangeIcon;
        break;
    default: return false;
    }
    return true;
}


void GLGizmoSeam::tool_changed(wchar_t old_tool, wchar_t new_tool)
{
    if ((old_tool == ImGui::GapFillIcon && new_tool == ImGui::GapFillIcon) ||
        (old_tool != ImGui::GapFillIcon && new_tool != ImGui::GapFillIcon))
        return;

    for (auto& selector_ptr : m_triangle_selectors) {
        TriangleSelectorPatch* tsp = dynamic_cast<TriangleSelectorPatch*>(selector_ptr.get());
        tsp->set_filter_state(new_tool == ImGui::GapFillIcon);
    }
}

void GLGizmoSeam::on_render_input_window(float x, float y, float bottom_limit)
{
    if (! m_c->selection_info()->model_object())
        return;

    float  scale       = m_parent.get_scale();
    #ifdef WIN32
        int dpi = get_dpi_for_window(wxGetApp().GetTopWindow());
        scale *= (float) dpi / (float) DPI_DEFAULT;
    #endif // WIN32

    const float approx_height = m_imgui->scaled(m_target == FacetTarget::Nonplanar ? 18.f : 12.5f);
    y = std::min(y, bottom_limit - approx_height);
    //BBS: GUI refactor: move gizmo to the right
#if BBS_TOOLBAR_ON_TOP
    GizmoImguiSetNextWIndowPos(x, y, ImGuiCond_Always, 0.0f, 0.0f);
#else
    GizmoImguiSetNextWIndowPos(x, y, ImGuiCond_Always, 1.0f, 0.0f);
#endif
    //m_imgui->set_next_window_pos(x, y, ImGuiCond_Always);

    wchar_t old_tool = m_current_tool;
    //BBS
    ImGuiWrapper::push_toolbar_style(m_parent.get_scale());
    float f_scale = m_parent.get_gizmos_manager().get_layout_scale();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f, 4.0f * f_scale));

    GizmoImguiBegin(get_name(), ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar);

    // First calculate width of all the texts that are could possibly be shown. We will decide set the dialog width based on that:
    const float space_size = m_imgui->get_style_scaling() * 8;
    const float cursor_size_slider_left = m_imgui->calc_text_size(m_desc.at("cursor_size")).x + m_imgui->scaled(1.f);
    const float empty_button_width      = m_imgui->calc_button_size("").x;

    float caption_max    = 0.f;
    float total_text_max = 0.f;
    for (const auto &t : std::array<std::string, 4>{"enforce", "block", "remove", "cursor_size"}) {
        caption_max    = std::max(caption_max, m_imgui->calc_text_size(m_desc[t + "_caption"]).x);
        total_text_max = std::max(total_text_max, m_imgui->calc_text_size(m_desc[t]).x);
    }

    const float sliders_left_width = m_target == FacetTarget::Nonplanar ?
        std::max({cursor_size_slider_left, m_imgui->calc_text_size(m_desc.at("height_range")).x + m_imgui->scaled(1.f),
                  m_imgui->calc_text_size(m_desc.at("smart_fill_angle")).x + m_imgui->scaled(1.f),
                  m_imgui->calc_text_size(m_desc.at("surface_angle")).x + m_imgui->scaled(1.f)}) + 2.f * space_size :
        cursor_size_slider_left;
    const float slider_icon_width  = m_imgui->get_slider_icon_size().x;

    const float sliders_width = m_imgui->scaled(7.0f);
    const float drag_left_width = ImGui::GetStyle().WindowPadding.x + sliders_width - space_size;

    const float max_tooltip_width = ImGui::GetFontSize() * 20.0f;

    ImGui::AlignTextToFramePadding();
    m_imgui->text(m_desc.at("tool_type"));
    const std::array<wchar_t, 4> tool_ids = { ImGui::CircleButtonIcon, ImGui::SphereButtonIcon, ImGui::HeightRangeIcon, ImGui::FillButtonIcon };
    std::array<wchar_t, 4> icons;
    if (m_is_dark_mode)
        icons = { ImGui::CircleButtonDarkIcon, ImGui::SphereButtonDarkIcon, ImGui::HeightRangeDarkIcon, ImGui::FillButtonDarkIcon };
    else
        icons = { ImGui::CircleButtonIcon, ImGui::SphereButtonIcon, ImGui::HeightRangeIcon, ImGui::FillButtonIcon };
    // English, as the tools are named for automation; the tooltips translate them.
    const std::array<const char*, 4> tool_names = { L("Circle"), L("Sphere"), L("Height range"), L("Fill") };
    const size_t tool_count = m_target == FacetTarget::Nonplanar ? tool_ids.size() : 2;
    for (size_t i = 0; i < tool_count; ++i) {
        //std::string  str_label = std::string("##");
        //std::wstring btn_name = icons[i] + boost::nowide::widen(str_label);

        if (i != 0) ImGui::SameLine((empty_button_width + m_imgui->scaled(1.75f)) * i + m_imgui->scaled(1.3f));

        bool is_active = m_current_tool == tool_ids[i];
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding  , 3.f * scale);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding   , ImVec2(4.f * scale, 4.f * scale));
        ImGui::PushStyleColor(ImGuiCol_Text         , ImVec4(1,1,1,1)); // ORCA Fixes icon rendered without colors while using Light theme
        ImGui::PushStyleColor(ImGuiCol_Button       , is_active ? ImVec4(0.f, .59f, .53f, .25f) : ImVec4(0,0,0,0));         // ORCA
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, is_active ? ImVec4(0.f, .59f, .53f, .25f) : ImVec4(.6f,.6f,.6f,.2f)); // ORCA
        ImGui::PushStyleColor(ImGuiCol_ButtonActive , is_active ? ImVec4(0.f, .59f, .53f, .30f) : ImVec4(0,0,0,0));         // ORCA
        ImGui::PushStyleColor(ImGuiCol_Border       , is_active ? ImGuiWrapper::COL_ORCA        : ImVec4(0,0,0,0));         // ORCA
        ImGui::PushStyleColor(ImGuiCol_BorderActive , is_active ? ImGuiWrapper::COL_ORCA        : ImVec4(0,0,0,0));         // ORCA matched color for fixing flicker on click
        bool btn_clicked = m_imgui->glyph_button(icons[i], ImVec2(16.f  * scale, 16.f  * scale), tool_names[i]); // ORCA glyph_button for fixing unequal paddings
        ImGui::PopStyleColor(6);
        ImGui::PopStyleVar(3);

        if (btn_clicked && m_current_tool != tool_ids[i]) {
            m_current_tool = tool_ids[i];
            for (auto& triangle_selector : m_triangle_selectors) {
                triangle_selector->seed_fill_unselect_all_triangles();
                triangle_selector->request_update_render_data();
            }
        }

        if (ImGui::IsItemHovered()) {
            if (tool_ids[i] == ImGui::HeightRangeIcon)
                m_imgui->tooltip(_L("Paint a horizontal band from the clicked height upward."), max_tooltip_width);
            else if (tool_ids[i] == ImGui::FillButtonIcon)
                m_imgui->tooltip(_L("Fill connected faces within the selected angle. Hover over the model to preview the filled region."), max_tooltip_width);
            else
                m_imgui->tooltip(_L(tool_names[i]), max_tooltip_width);
        }
    }

    if (m_current_tool != old_tool)
        this->tool_changed(old_tool, m_current_tool);

    ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.1));

    if (m_current_tool == ImGui::CircleButtonIcon) {
        m_cursor_type = TriangleSelector::CursorType::CIRCLE;
        m_tool_type = ToolType::BRUSH;
    } else if (m_current_tool == ImGui::SphereButtonIcon) {
        m_cursor_type = TriangleSelector::CursorType::SPHERE;
        m_tool_type = ToolType::BRUSH;
    } else if (m_current_tool == ImGui::HeightRangeIcon && m_target == FacetTarget::Nonplanar) {
        m_cursor_type = TriangleSelector::CursorType::HEIGHT_RANGE;
        m_tool_type = ToolType::BRUSH;
    } else if (m_current_tool == ImGui::FillButtonIcon && m_target == FacetTarget::Nonplanar) {
        m_cursor_type = TriangleSelector::CursorType::POINTER;
        m_tool_type = ToolType::SMART_FILL;
    }

    const bool height_range = m_cursor_type == TriangleSelector::CursorType::HEIGHT_RANGE;
    const bool fill = m_tool_type == ToolType::SMART_FILL;
    const char *description = fill ? "smart_fill_angle" : height_range ? "height_range" : "cursor_size";
    m_shortcuts.back().second = m_desc.at(description);
    float &value = fill ? m_smart_fill_angle : height_range ? m_cursor_height : m_cursor_radius;
    const float minimum = fill ? SmartFillAngleMin : height_range ? CursorHeightMin : CursorRadiusMin;
    const float maximum = fill ? SmartFillAngleMax : height_range ? CursorHeightMax : CursorRadiusMax;
    const char *slider_id = fill ? "##smart_fill_angle" : height_range ? "##cursor_height" : "##cursor_radius";
    const char *input_id = fill ? "##smart_fill_angle_input" : height_range ? "##cursor_height_input" : "##cursor_radius_input";
    ImGui::AlignTextToFramePadding();
    m_imgui->text(m_desc.at(description));
    ImGui::SameLine(sliders_left_width);
    ImGui::PushItemWidth(sliders_width);
    bool changed = m_imgui->bbl_slider_float_style(slider_id, &value, minimum, maximum,
                                                  height_range ? "%.2f mm" : "%.2f", 1.0f, true);
    ImGui::PopItemWidth();
    ImGui::SameLine(drag_left_width + sliders_left_width);
    ImGui::PushItemWidth(1.5 * slider_icon_width);
    changed |= ImGui::BBLDragFloat(input_id, &value, 0.05f, fill || height_range ? minimum : 0.f,
                                   fill || height_range ? maximum : 0.f, "%.2f",
                                   fill || height_range ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None);
    ImGui::PopItemWidth();
    if (fill || height_range)
        value = std::clamp(value, minimum, maximum);
    if (fill && changed)
        for (auto &selector : m_triangle_selectors) {
            selector->seed_fill_unselect_all_triangles();
            selector->request_update_render_data();
        }
    if (!fill && !height_range)
        m_imgui->bbl_checkbox(_L("Vertical"), m_vertical_only);

    if (m_target == FacetTarget::Nonplanar) {
        ImGui::Separator();
        m_imgui->bbl_checkbox(_L("Highlight surface angles"), m_highlight_surface_slopes);
        if (ImGui::IsItemHovered())
            m_imgui->tooltip(_L("Highlight upward-facing surfaces up to the selected angle from horizontal: 0 degrees is flat, 90 degrees is vertical. This preview does not paint the model."), max_tooltip_width);
        m_imgui->disabled_begin(!m_highlight_surface_slopes);
        ImGui::AlignTextToFramePadding();
        m_imgui->text(m_desc.at("surface_angle"));
        ImGui::SameLine(sliders_left_width);
        ImGui::PushItemWidth(sliders_width);
        m_imgui->bbl_slider_float_style("##surface_slope_angle", &m_surface_slope_angle, 0.f, 90.f, "%.1f", 1.0f, true);
        ImGui::PopItemWidth();
        ImGui::SameLine(drag_left_width + sliders_left_width);
        ImGui::PushItemWidth(1.5 * slider_icon_width);
        ImGui::BBLDragFloat("##surface_slope_angle_input", &m_surface_slope_angle, 0.1f, 0.f, 90.f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::PopItemWidth();
        m_surface_slope_angle = std::clamp(m_surface_slope_angle, 0.f, 90.f);
        ImGui::Spacing();
        if (m_imgui->button(_L("Include highlighted")))
            paint_highlighted_surfaces(EnforcerBlockerType::ENFORCER);
        if (ImGui::IsItemHovered())
            m_imgui->tooltip(_L("Include all highlighted surfaces in non-planar regions, including disconnected patches."), max_tooltip_width);
        ImGui::SameLine();
        if (m_imgui->button(_L("Exclude highlighted")))
            paint_highlighted_surfaces(EnforcerBlockerType::BLOCKER);
        if (ImGui::IsItemHovered())
            m_imgui->tooltip(_L("Exclude all highlighted surfaces from non-planar regions. Painting outside the highlight is preserved."), max_tooltip_width);
        m_imgui->disabled_end();
    }

    ImGui::Separator();

    GLGizmoUtils::render_tooltip_button(m_imgui, m_parent, m_shortcuts, x, y);

    ImGui::SameLine();
    m_imgui->disabled_begin(!has_painted_facets());
    if (m_imgui->button(m_desc.at("remove_all"))) {
        Plater::TakeSnapshot snapshot(wxGetApp().plater(), "Reset selection", UndoRedo::SnapshotType::GizmoAction);
        ModelObject         *mo  = m_c->selection_info()->model_object();
        int                  idx = -1;
        for (ModelVolume *mv : mo->volumes)
            if (mv->is_model_part()) {
                ++idx;
                m_triangle_selectors[idx]->reset();
                m_triangle_selectors[idx]->request_update_render_data(true);
            }

        update_model_object();
        m_parent.set_as_dirty();
    }
    m_imgui->disabled_end();

    ImGui::SameLine();
    GLGizmoUtils::begin_right_aligned_buttons({_L("Done")});
    if (m_imgui->button(_L("Done"))) {
        m_parent.reset_all_gizmos();
    }

    ImGui::PopStyleVar(1); // ImGuiStyleVar_FramePadding
    GizmoImguiEnd();

    //BBS
    ImGuiWrapper::pop_toolbar_style();
}

void GLGizmoSeam::paint_highlighted_surfaces(EnforcerBlockerType state)
{
    if (m_target != FacetTarget::Nonplanar || !m_highlight_surface_slopes)
        return;
    const ModelObject *object = m_c->selection_info()->model_object();
    if (object == nullptr)
        return;

    const auto transforms = mesh_trafo_matrices();
    const Vec3f up = get_tilt_up_direction();
    const float normal_limit = float(std::cos(Geometry::deg2rad(m_surface_slope_angle)));
    // Match the surface-angle shader's inclusive threshold and upward-facing test.
    constexpr float epsilon = 0.0001f;
    bool painted = false;
    size_t mesh_id = 0;
    for (const ModelVolume *volume : object->volumes) {
        if (!volume->is_model_part())
            continue;
        auto &selector = m_triangle_selectors[mesh_id];
        const Matrix3f normal_matrix = transforms[mesh_id++].linear().inverse().transpose().cast<float>();
        if (!normal_matrix.allFinite())
            continue;
        const indexed_triangle_set &mesh = volume->mesh().its;
        bool mesh_changed = false;
        for (size_t facet = 0; facet < mesh.indices.size(); ++facet) {
            Vec3f normal = normal_matrix * its_face_normal(mesh, mesh.indices[facet]);
            if (!normal.allFinite() || normal.squaredNorm() == 0.f)
                continue;
            normal.normalize();
            const float upward = normal.dot(up);
            if (upward > epsilon && upward >= normal_limit - epsilon) {
                selector->set_facet(int(facet), state);
                mesh_changed = true;
            }
        }
        if (mesh_changed) {
            selector->seed_fill_unselect_all_triangles();
            selector->request_update_render_data(true);
            painted = true;
        }
    }
    if (!painted)
        return;

    // The model still holds the old annotations; selectors are committed after the snapshot.
    Plater::TakeSnapshot snapshot(wxGetApp().plater(), state == EnforcerBlockerType::ENFORCER ?
        _u8L("Include highlighted non-planar surfaces") : _u8L("Exclude highlighted non-planar surfaces"),
        UndoRedo::SnapshotType::GizmoAction);
    update_model_object();
    m_parent.set_as_dirty();
}

// BBS
void GLGizmoSeam::on_set_state()
{
    GLGizmoPainterBase::on_set_state();

    if (get_state() == Off) {
        ModelObject* mo = m_c->selection_info()->model_object();
        if (mo) Slic3r::save_object_mesh(*mo);
    }
}

//BBS: remove const
bool GLGizmoSeam::has_painted_facets() const
{
    const ModelObject *object = m_c->selection_info()->model_object();
    if (m_target == FacetTarget::Seam)
        return object->is_seam_painted();
    return std::any_of(object->volumes.begin(), object->volumes.end(), [](const ModelVolume *volume) {
        return volume->is_model_part() && volume->is_nonplanar_painted();
    });
}

void GLGizmoSeam::update_model_object()
{
    bool updated = false;
    ModelObject* mo = m_c->selection_info()->model_object();
    int idx = -1;
    for (ModelVolume* mv : mo->volumes) {
        if (! mv->is_model_part())
            continue;
        ++idx;
        FacetsAnnotation &facets = m_target == FacetTarget::Nonplanar ? mv->nonplanar_facets : mv->seam_facets;
        updated |= facets.set(*m_triangle_selectors[idx].get());
    }

    if (updated) {
        const ModelObjectPtrs& mos = wxGetApp().model().objects;
        wxGetApp().obj_list()->update_info_items(std::find(mos.begin(), mos.end(), mo) - mos.begin());
        m_parent.post_event(SimpleEvent(EVT_GLCANVAS_SCHEDULE_BACKGROUND_PROCESS));
    }
}


//BBS: add logic to distinguish the first_time_update and later_update
void GLGizmoSeam::update_from_model_object(bool first_update)
{
    wxBusyCursor wait;

    const ModelObject* mo = m_c->selection_info()->model_object();
    m_triangle_selectors.clear();

    int volume_id = -1;
    std::vector<ColorRGBA> ebt_colors;
    ebt_colors.push_back(GLVolume::NEUTRAL_COLOR);
    ebt_colors.push_back(TriangleSelectorGUI::enforcers_color);
    ebt_colors.push_back(TriangleSelectorGUI::blockers_color);
    for (const ModelVolume* mv : mo->volumes) {
        if (! mv->is_model_part())
            continue;

        ++volume_id;

        // This mesh does not account for the possible Z up SLA offset.
        const TriangleMesh* mesh = &mv->mesh();

        m_triangle_selectors.emplace_back(std::make_unique<TriangleSelectorPatch>(*mesh, ebt_colors));
        // Reset of TriangleSelector is done inside TriangleSelectorGUI's constructor, so we don't need it to perform it again in deserialize().
        // The colour table has NONE/ENFORCER/BLOCKER only: a higher state in the file is reset to NONE.
        m_triangle_selectors.back()->deserialize((m_target == FacetTarget::Nonplanar ? mv->nonplanar_facets : mv->seam_facets).get_data(), false, EnforcerBlockerType::BLOCKER);
        m_triangle_selectors.back()->request_update_render_data();
    }
}


PainterGizmoType GLGizmoSeam::get_painter_type() const
{
    return m_target == FacetTarget::Nonplanar ? PainterGizmoType::NONPLANAR : PainterGizmoType::SEAM;
}

wxString GLGizmoSeam::handle_snapshot_action_name(bool shift_down, GLGizmoPainterBase::Button button_down) const
{
    wxString action_name;
    if (shift_down)
        action_name = _L("Remove selection");
    else {
        if (button_down == Button::Left)
            action_name = m_desc.at("enforce");
        else
            action_name = m_desc.at("block");
    }
    return action_name;
}

} // namespace Slic3r::GUI
