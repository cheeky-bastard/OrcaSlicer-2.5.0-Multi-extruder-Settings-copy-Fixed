#include "NonplanarHeadDialog.hpp"

#include "GUI_App.hpp"
#include "GUI.hpp"
#include "format.hpp"
#include "I18N.hpp"
#include "Widgets/Button.hpp"
#include "Widgets/ComboBox.hpp"
#include "Widgets/DialogButtons.hpp"
#include "Widgets/Label.hpp"
#include "Widgets/LabeledCheckBox.hpp"
#include "Widgets/StateColor.hpp"
#include "Widgets/TextInput.hpp"
#include "libslic3r/Exception.hpp"
#include "libslic3r/Nonplanar/HeadEnvelope.hpp"
#include "libslic3r/Nonplanar/HeadMesh.hpp"
#include "libslic3r/Nonplanar/HeadPreview.hpp"
#include "libslic3r/Point.hpp"
#include "libslic3r/Utils.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <wx/arrstr.h>
#include <wx/brush.h>
#include <wx/colour.h>
#include <wx/dataview.h>
#include <wx/dcbuffer.h>
#include <wx/dcgraph.h>
#include <wx/dialog.h>
#include <wx/display.h>
#include <wx/vector.h>
#include <wx/event.h>
#include <wx/filedlg.h>
#include <wx/gdicmn.h>
#include <wx/mousestate.h>
#include <wx/panel.h>
#include <wx/pen.h>
#include <wx/scrolwin.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/string.h>
#include <wx/textctrl.h>
#include <wx/variant.h>
#include <wx/utils.h>
#include <wx/weakref.h>
#include <wx/window.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <exception>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace Slic3r::GUI {
namespace {

using Nonplanar::HeadBox;
using Nonplanar::HeadEnvelope;

// A view of the clearance geometry, in the same nozzle-tip frame as the slicer.
// Orthographic views and orbiting use the same outline as the slice preview.
class HeadEditorPreview final : public wxPanel
{
public:
    explicit HeadEditorPreview(wxWindow *parent) : wxPanel(parent, wxID_ANY)
    {
        SetName(_L("Print head geometry preview"));
        SetMinSize(FromDIP(wxSize(350, 300)));
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        Bind(wxEVT_PAINT, &HeadEditorPreview::paint, this);
        Bind(wxEVT_SIZE, [this](wxSizeEvent &e) { Refresh(); e.Skip(); });
        Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent &e) {
            if (m_view == 0) start_drag(e.GetPosition(), Drag::Orbit);
            e.Skip();
        });
        Bind(wxEVT_RIGHT_DOWN, [this](wxMouseEvent &e) { start_drag(e.GetPosition(), Drag::Pan); e.Skip(); });
        const auto finish_drag = [this](wxMouseEvent &e) { end_drag(); e.Skip(); };
        Bind(wxEVT_LEFT_UP, finish_drag);
        Bind(wxEVT_RIGHT_UP, finish_drag);
        Bind(wxEVT_CONTEXT_MENU, [](wxContextMenuEvent &) {});
        Bind(wxEVT_MOUSE_CAPTURE_LOST, [this](wxMouseCaptureLostEvent &) { m_drag = Drag::None; Refresh(); });
        Bind(wxEVT_MOTION, [this](wxMouseEvent &e) {
            if (m_drag != Drag::None) {
#ifdef __WXOSX__
                const auto buttons = wxGetMouseState();
#else
                const auto &buttons = e;
#endif
                if (!(m_drag == Drag::Pan ? buttons.RightIsDown() : buttons.LeftIsDown())) {
                    end_drag();
                    e.Skip();
                    return;
                }
                const wxPoint delta = e.GetPosition() - m_mouse;
                m_mouse = e.GetPosition();
                if (m_drag == Drag::Pan)
                    m_pan += delta;
                else {
                    m_yaw += delta.x * 0.01;
                    m_pitch = std::clamp(m_pitch + delta.y * 0.01, -1.4, 1.4);
                }
                Refresh();
            }
            e.Skip();
        });
        Bind(wxEVT_MOUSEWHEEL, [this](wxMouseEvent &e) {
            if (e.GetWheelDelta() != 0) {
                m_zoom = std::clamp(m_zoom * std::pow(1.15, double(e.GetWheelRotation()) / e.GetWheelDelta()), 0.2, 20.);
                Refresh();
            }
        });
    }

    ~HeadEditorPreview() override { if (HasCapture()) ReleaseMouse(); }

    void set_head(const HeadEnvelope &head)
    {
        m_head = head;
        m_outline = Nonplanar::head_preview_outline(head);
        update_selected_outline();
        Refresh();
    }
    void select(const std::vector<size_t> &indices) { m_selected = indices; update_selected_outline(); Refresh(); }
    void view(int index) { m_view = index; fit(); }
    void fit() { m_pan = wxPoint{}; m_zoom = 1.; m_yaw = default_angle; m_pitch = default_angle; Refresh(); }

private:
    HeadEnvelope m_head;
    std::vector<Vec3f> m_outline, m_selected_outline;
    std::vector<size_t> m_selected;
    int m_view = 0;
    static constexpr double default_angle = 0.7853981633974483;
    double m_yaw = default_angle, m_pitch = default_angle, m_zoom = 1.;
    enum class Drag { None, Orbit, Pan };
    Drag m_drag = Drag::None;
    wxPoint m_mouse;
    wxPoint m_pan;

    void update_selected_outline()
    {
        m_selected_outline.clear();
        for (size_t index : m_selected)
            if (index < m_head.boxes.size() && m_head.boxes[index].mesh) {
                const auto outline = Nonplanar::head_mesh_outline(m_head.boxes[index]);
                m_selected_outline.insert(m_selected_outline.end(), outline.begin(), outline.end());
            }
    }

    void start_drag(const wxPoint &position, Drag drag)
    {
        if (m_drag != Drag::None) return;
        m_mouse = position;
        m_drag = drag;
        if (!HasCapture()) CaptureMouse();
    }

    void end_drag()
    {
        m_drag = Drag::None;
        if (HasCapture()) ReleaseMouse();
    }

    Vec2d project(const Vec3d &p) const
    {
        if (m_view == 1) return {p.x(), -p.z()};
        if (m_view == 2) return {p.y(), -p.z()};
        if (m_view == 3) return {p.x(), -p.y()};
        // Screen Y points down. Positive pitch looks from above, matching Camera::set_default_orientation().
        return {std::cos(m_yaw) * p.x() - std::sin(m_yaw) * p.y(),
                -std::sin(m_pitch) * (std::sin(m_yaw) * p.x() + std::cos(m_yaw) * p.y()) - std::cos(m_pitch) * p.z()};
    }

    void paint(wxPaintEvent &)
    {
        wxAutoBufferedPaintDC buffer(this);
        buffer.SetBackground(wxBrush(StateColor::darkModeColorFor(wxColour("#F5F7F8"))));
        buffer.Clear();
        wxGCDC dc(buffer);
        dc.SetFont(GetFont());
        dc.SetTextForeground(StateColor::darkModeColorFor(wxColour("#303840")));
        const wxSize size = GetClientSize();
        if (size.x < FromDIP(60) || size.y < FromDIP(60)) return;

        double extent = 10.;
        for (const Vec3f &p : m_outline) extent = std::max(extent, double(p.cwiseAbs().maxCoeff()));
        Vec2d lo = Vec2d::Zero(), hi = Vec2d::Zero();
        auto extend = [&](const Vec3d &p) { const Vec2d q = project(p); lo = lo.cwiseMin(q); hi = hi.cwiseMax(q); };
        for (const Vec3f &p : m_outline) extend(p.cast<double>());
        for (const auto &box : m_head.boxes)
            if (box.infinite_x || box.infinite_y) {
                extend(Vec3d(box.infinite_x ? -extent : box.min.x(), box.infinite_y ? -extent : box.min.y(), box.min.z()));
                extend(Vec3d(box.infinite_x ? extent : box.max.x(), box.infinite_y ? extent : box.max.y(), box.max.z()));
            }
        const double scale = m_zoom * std::min((size.x - FromDIP(60)) / std::max(1., hi.x() - lo.x()),
                                               (size.y - FromDIP(80)) / std::max(1., hi.y() - lo.y()));
        const Vec2d center = 0.5 * (lo + hi);
        auto screen = [&](const Vec3d &p) {
            const Vec2d q = (project(p) - center) * scale;
            return wxPoint(int(std::lround(size.x * 0.5 + q.x())) + m_pan.x, int(std::lround(size.y * 0.5 + q.y())) + m_pan.y);
        };
        auto line = [&](const Vec3d &a, const Vec3d &b) { dc.DrawLine(screen(a), screen(b)); };
        auto draw_box = [&](const HeadBox &box) {
            Vec3d low = box.min, high = box.max;
            if (box.infinite_x) { low.x() = -extent; high.x() = extent; }
            if (box.infinite_y) { low.y() = -extent; high.y() = extent; }
            for (int i = 0; i < 8; ++i) {
                Vec3d a;
                for (int axis = 0; axis < 3; ++axis) a[axis] = (i & (1 << axis)) ? high[axis] : low[axis];
                for (int axis = 0; axis < 3; ++axis)
                    if (!(i & (1 << axis))) { Vec3d b = a; b[axis] = high[axis]; line(a, b); }
            }
        };

        dc.SetPen(wxPen(StateColor::darkModeColorFor(wxColour("#91A0AA")), FromDIP(1), wxPENSTYLE_SHORT_DASH));
        for (const auto &box : m_head.boxes) if (box.infinite_x || box.infinite_y) draw_box(box);
        dc.SetPen(wxPen(wxColour("#159C95"), FromDIP(1)));
        for (size_t i = 0; i + 1 < m_outline.size(); i += 2) line(m_outline[i].cast<double>(), m_outline[i + 1].cast<double>());
        dc.SetPen(wxPen(wxColour("#EE8C2D"), FromDIP(2)));
        for (size_t i = 0; i + 1 < m_selected_outline.size(); i += 2)
            line(m_selected_outline[i].cast<double>(), m_selected_outline[i + 1].cast<double>());
        for (size_t index : m_selected)
            if (index < m_head.boxes.size() && !m_head.boxes[index].mesh) draw_box(m_head.boxes[index]);
        const std::array<wxColour, 3> colors{wxColour("#D95252"), wxColour("#53A461"), wxColour("#578DD5")};
        const std::array<wxString, 3> labels{"+X", "+Y", "+Z"};
        for (int axis = 0; axis < 3; ++axis) {
            Vec3d end = Vec3d::Zero(); end[axis] = extent * 0.2;
            dc.SetPen(wxPen(colors[axis], FromDIP(2)));
            line(Vec3d::Zero(), end);
            dc.DrawText(labels[axis], screen(end));
        }
        dc.SetBrush(wxBrush(wxColour("#EE8C2D")));
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.DrawCircle(screen(Vec3d::Zero()), FromDIP(3));
        dc.DrawText(_L("Nozzle tip: X 0, Y 0, Z 0"), FromDIP(10), size.y - FromDIP(26));
    }
};

wxString component_label(const HeadBox &box, size_t index)
{
    return wxString::Format("%zu. ", index + 1) + from_u8(box.name) + (box.mesh ? " [STL]" : "");
}

} // namespace

struct NonplanarHeadDialog::Impl
{
    NonplanarHeadDialog *dialog;
    HeadEnvelope head;
    HeadEnvelope original;
    std::string base_id;
    HeadEditorPreview *preview = nullptr;
    wxDataViewListCtrl *components = nullptr;
    ::TextInput *profile_name = nullptr, *component_name = nullptr;
    std::array<::TextInput *, 6> dimensions{};
    std::array<::TextInput *, 8> mesh_parameters{};
    LabeledCheckBox *mesh_local_origin = nullptr;
    wxBoxSizer *mesh_fields = nullptr, *component_form = nullptr;
    wxScrolledWindow *component_scroll = nullptr;
    std::array<::TextInput *, 5> parameters{};
    std::array<LabeledCheckBox *, 5> flags{};
    wxStaticText *status = nullptr;
    wxTextCtrl *notes = nullptr;
    Button *save = nullptr, *export_button = nullptr, *duplicate = nullptr, *remove = nullptr;
    std::vector<Button *> buttons;
    std::vector<::TextInput *> inputs;
    ::ComboBox *view = nullptr;
    int selected = -1;
    bool updating = false;

    Impl(NonplanarHeadDialog *owner, const HeadEnvelope &source) : dialog(owner), head(source), original(source), base_id(source.id) {}

    ::TextInput *input(wxWindow *parent, const wxString &label, wxSizer *sizer, double value)
    {
        auto *row = new wxBoxSizer(wxHORIZONTAL);
        auto *text = new wxStaticText(parent, wxID_ANY, label);
        auto *field = new ::TextInput(parent, wxString::Format("%.12g", value), "", "", wxDefaultPosition, dialog->FromDIP(wxSize(120, 30)));
        field->SetName(label);
        field->GetTextCtrl()->SetName(label);
        row->Add(text, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, dialog->FromDIP(8));
        row->Add(field, 0, wxALIGN_CENTER_VERTICAL);
        sizer->Add(row, 0, wxEXPAND | wxBOTTOM, dialog->FromDIP(5));
        field->GetTextCtrl()->Bind(wxEVT_TEXT, [this](wxCommandEvent &e) { if (!updating) apply(); e.Skip(); });
        inputs.push_back(field);
        return field;
    }

    Button *button(wxWindow *parent, wxSizer *sizer, const wxString &label, std::function<void()> action)
    {
        auto *control = new Button(parent, label);
        control->SetStyle(ButtonStyle::Regular, ButtonType::Compact);
        control->Bind(wxEVT_BUTTON, [action = std::move(action)](wxCommandEvent &e) { action(); e.Skip(); });
        sizer->Add(control, 0, wxRIGHT, dialog->FromDIP(5));
        buttons.push_back(control);
        return control;
    }

    double number(::TextInput *field) const
    {
        double value = 0.;
        if (!field->GetTextCtrl()->GetValue().ToDouble(&value) || !std::isfinite(value) || std::abs(value) > 10000.)
            throw RuntimeError(into_u8(_L("Enter finite dimensions between -10000 and 10000 mm.")));
        return value;
    }

    bool apply()
    {
        if (updating) return true;
        try {
            HeadEnvelope next = head;
            next.name = into_u8(profile_name->GetTextCtrl()->GetValue().Strip(wxString::both));
            if (next.name.empty()) throw RuntimeError(into_u8(_L("Enter a profile name.")));
            if (selected >= 0) {
                auto &box = next.boxes[size_t(selected)];
                box.name = into_u8(component_name->GetTextCtrl()->GetValue().Strip(wxString::both));
                if (box.name.empty()) throw RuntimeError(into_u8(_L("Enter a component name.")));
                box.nozzle = flags[0]->GetValue(); box.block = flags[1]->GetValue(); box.duct = flags[2]->GetValue();
                box.infinite_x = flags[3]->GetValue(); box.infinite_y = flags[4]->GetValue();
                if (box.mesh) {
                    Nonplanar::HeadMesh mesh = *box.mesh;
                    mesh.local_origin = mesh_local_origin->GetValue();
                    mesh.offset = Vec3d(number(mesh_parameters[0]), number(mesh_parameters[1]), number(mesh_parameters[2]));
                    mesh.rotation = Vec3d(number(mesh_parameters[3]), number(mesh_parameters[4]), number(mesh_parameters[5]));
                    mesh.scale = number(mesh_parameters[6]);
                    mesh.resolution = number(mesh_parameters[7]);
                    Nonplanar::update_head_mesh(box, mesh);
                    const std::array<double, 6> bounds{0.5 * (box.min.x() + box.max.x()), 0.5 * (box.min.y() + box.max.y()), box.min.z(),
                                                       box.max.x() - box.min.x(), box.max.y() - box.min.y(), box.max.z() - box.min.z()};
                    for (size_t i = 0; i < bounds.size(); ++i)
                        dimensions[i]->GetTextCtrl()->ChangeValue(wxString::Format("%.12g", bounds[i]));
                } else {
                    const double x = number(dimensions[0]), y = number(dimensions[1]), z = number(dimensions[2]);
                    const double width = number(dimensions[3]), depth = number(dimensions[4]), height = number(dimensions[5]);
                    if (width < 0. || depth < 0. || height < 0.)
                        throw RuntimeError(into_u8(_L("Component width, depth and height cannot be negative.")));
                    box.min = Vec3d(x - width * 0.5, y - depth * 0.5, z);
                    box.max = Vec3d(x + width * 0.5, y + depth * 0.5, z + height);
                }
            }
            next.margin = number(parameters[0]); next.lateral_margin = number(parameters[1]);
            next.tip_flat_radius = number(parameters[2]);
            next.tip_allowance.radius = number(parameters[3]); next.tip_allowance.height = number(parameters[4]);
            if (next.margin < 0. || next.lateral_margin < 0. || next.tip_flat_radius < 0. ||
                next.tip_allowance.radius < 0. || next.tip_allowance.height < 0.)
                throw RuntimeError(into_u8(_L("Clearance margins and nozzle allowances cannot be negative.")));
            next.calibrated = false;
            next.provenance = into_u8(notes->GetValue());
            const bool geometry_changed = next.boxes != head.boxes;
            if (!next.extensions.empty() && (next.boxes != original.boxes || next.tip_flat_radius != original.tip_flat_radius ||
                !(next.tip_allowance == original.tip_allowance))) {
                // Analytic coverage describes the supplied geometry; manual edits use the actual boxes instead.
                auto extensions = nlohmann::json::parse(next.extensions);
                extensions.erase("coverage");
                next.extensions = extensions.dump();
            }
            head = std::move(next);
            if (selected >= 0) components->SetTextValue(component_label(head.boxes[size_t(selected)], size_t(selected)), selected, 0);
            if (geometry_changed) preview->set_head(head);
            status->SetLabel(head.boxes.empty() ? _L("Empty toolhead. Import STL components or add a box before saving.") :
                selected_rows().size() > 1 ? _L("Multiple components selected. Remove deletes the selection; select one component to edit its properties.") :
                _L("Unsaved custom profile. Reslice after saving to update clearance checks."));
            save->Enable(!head.boxes.empty());
            export_button->Enable(!head.boxes.empty());
            return true;
        } catch (const std::exception &error) {
            status->SetLabel(from_u8(error.what()));
            save->Disable();
            export_button->Disable();
            return false;
        }
    }

    std::vector<size_t> selected_rows() const
    {
        wxDataViewItemArray items;
        components->GetSelections(items);
        std::vector<size_t> rows;
        for (const auto &item : items) {
            const int row = components->ItemToRow(item);
            if (row >= 0 && size_t(row) < head.boxes.size()) rows.push_back(size_t(row));
        }
        std::sort(rows.begin(), rows.end());
        return rows;
    }

    void select(int index, bool select_row = true)
    {
        updating = true;
        if (select_row) {
            components->UnselectAll();
            if (index >= 0 && size_t(index) < head.boxes.size()) components->SelectRow(unsigned(index));
        }
        const auto rows = selected_rows();
        const bool single = rows.size() == 1;
        selected = single ? int(rows.front()) : -1;
        component_name->Enable(single);
        for (auto *field : dimensions) field->Enable(single);
        for (auto *field : mesh_parameters) field->Enable(single);
        for (auto *flag : flags) flag->Enable(single);
        mesh_local_origin->Enable(single);
        duplicate->Enable(single);
        remove->Enable(!rows.empty());
        preview->select(rows);
        if (!single) {
            component_name->GetTextCtrl()->ChangeValue(wxEmptyString);
            component_form->Show(mesh_fields, false, true);
            component_scroll->Layout(); component_scroll->FitInside();
            updating = false;
            return;
        }
        index = selected;
        const auto &box = head.boxes[index];
        component_name->GetTextCtrl()->ChangeValue(from_u8(box.name));
        const std::array<double, 6> values{0.5 * (box.min.x() + box.max.x()), 0.5 * (box.min.y() + box.max.y()), box.min.z(),
                                         box.max.x() - box.min.x(), box.max.y() - box.min.y(), box.max.z() - box.min.z()};
        for (size_t i = 0; i < values.size(); ++i) dimensions[i]->GetTextCtrl()->ChangeValue(wxString::Format("%.12g", values[i]));
        const bool is_mesh = bool(box.mesh);
        for (auto *field : dimensions) field->Enable(!is_mesh);
        flags[3]->Enable(!is_mesh); flags[4]->Enable(!is_mesh);
        component_form->Show(mesh_fields, is_mesh, true);
        mesh_local_origin->SetValue(is_mesh && box.mesh->local_origin);
        const std::array<double, 8> transform = is_mesh ?
            std::array<double, 8>{box.mesh->offset.x(), box.mesh->offset.y(), box.mesh->offset.z(),
                                   box.mesh->rotation.x(), box.mesh->rotation.y(), box.mesh->rotation.z(), box.mesh->scale, box.mesh->resolution} :
            std::array<double, 8>{0., 0., 0., 0., 0., 0., 1., 0.5};
        for (size_t i = 0; i < transform.size(); ++i)
            mesh_parameters[i]->GetTextCtrl()->ChangeValue(wxString::Format("%.12g", transform[i]));
        component_scroll->Layout(); component_scroll->FitInside();
        const std::array<bool, 5> bools{box.nozzle, box.block, box.duct, box.infinite_x, box.infinite_y};
        for (size_t i = 0; i < bools.size(); ++i) flags[i]->SetValue(bools[i]);
        updating = false;
    }

    void rebuild(int index)
    {
        updating = true;
        components->DeleteAllItems();
        for (size_t i = 0; i < head.boxes.size(); ++i) {
            wxVector<wxVariant> row;
            row.push_back(wxVariant(component_label(head.boxes[i], i)));
            components->AppendItem(row);
        }
        selected = -1;
        updating = false;
        select(index);
        preview->set_head(head);
        apply();
    }

    std::string id_stem() const
    {
        std::string stem = base_id;
        stem.erase(std::remove_if(stem.begin(), stem.end(), [](unsigned char c) {
            return !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_');
        }), stem.end());
        return stem.empty() ? "head" : stem.substr(0, 80);
    }

    int pick_profile_file(wxFileDialog &picker)
    {
        const int result = picker.ShowModal();
#ifdef __WXOSX__
        const wxWeakRef<wxWindow> owner(dialog);
        dialog->CallAfter([owner] {
            if (owner && !owner->IsBeingDeleted() && !wxGetApp().IsScheduledForDestruction(owner.get())) owner->Raise();
        });
#endif
        return result;
    }

    void import_stl_components()
    {
        if (!apply()) return;
        wxFileDialog picker(dialog, _L("Import STL head components"), wxEmptyString, wxEmptyString,
                            _L("STL models (*.stl)|*.stl"), wxFD_OPEN | wxFD_FILE_MUST_EXIST | wxFD_MULTIPLE);
        if (pick_profile_file(picker) != wxID_OK) return;
        try {
            wxArrayString paths;
            picker.GetPaths(paths);
            if (paths.size() > 32)
                throw RuntimeError(into_u8(_L("Import at most 32 STL components at a time.")));
            std::vector<HeadBox> imported;
            size_t faces = 0;
            for (const auto &component : head.boxes)
                if (component.mesh) faces += component.mesh->geometry->triangles.size();
            for (const auto &path : paths) {
                auto component = Nonplanar::import_head_stl(into_u8(path));
                faces += component.mesh->geometry->triangles.size();
                if (faces > 1000000)
                    throw RuntimeError(into_u8(_L("Use at most 1000000 triangles across the head components. Simplify the STL models before importing.")));
                imported.push_back(std::move(component));
            }
            if (imported.empty()) return;
            const size_t first = head.boxes.size();
            head.boxes.insert(head.boxes.end(), std::make_move_iterator(imported.begin()), std::make_move_iterator(imported.end()));
            rebuild(int(first));
            preview->fit();
            apply();
            status->SetLabel(_L("STL components imported in their original coordinates. Set offsets, rotation, scale and component roles before saving."));
        } catch (const std::exception &error) {
            status->SetLabel(format_wxstr(_L("Could not import STL components: %1%"), from_u8(error.what())));
        }
    }

    void place_mesh_at_origin()
    {
        if (!apply() || selected < 0 || !head.boxes[size_t(selected)].mesh) return;
        HeadBox next = head.boxes[size_t(selected)];
        Nonplanar::HeadMesh mesh = *next.mesh;
        mesh.offset -= Vec3d(0.5 * (next.min.x() + next.max.x()), 0.5 * (next.min.y() + next.max.y()), next.min.z());
        Nonplanar::update_head_mesh(next, mesh);
        head.boxes[size_t(selected)] = std::move(next);
        rebuild(selected);
        apply();
    }

    void share_mesh_offset()
    {
        if (!apply() || selected < 0 || !head.boxes[size_t(selected)].mesh) return;
        try {
            HeadEnvelope next = head;
            const Vec3d offset = head.boxes[size_t(selected)].mesh->offset;
            for (HeadBox &component : next.boxes)
                if (component.mesh) {
                    Nonplanar::HeadMesh mesh = *component.mesh;
                    mesh.offset = offset;
                    Nonplanar::update_head_mesh(component, mesh);
                }
            head = std::move(next);
            rebuild(selected);
            apply();
        } catch (const std::exception &error) { status->SetLabel(from_u8(error.what())); }
    }

    void create_new()
    {
        updating = true;
        head = HeadEnvelope{};
        head.id = base_id = "head";
        head.name = into_u8(_L("New toolhead"));
        original = head;
        profile_name->GetTextCtrl()->ChangeValue(from_u8(head.name));
        notes->ChangeValue(wxEmptyString);
        const std::array<double, 5> values{head.margin, head.lateral_margin, head.tip_flat_radius,
                                          head.tip_allowance.radius, head.tip_allowance.height};
        for (size_t i = 0; i < values.size(); ++i)
            parameters[i]->GetTextCtrl()->ChangeValue(wxString::Format("%.12g", values[i]));
        updating = false;
        rebuild(-1);
        preview->fit();
    }

    void import_profile()
    {
        wxFileDialog picker(dialog, _L("Import print head profile"), wxEmptyString, wxEmptyString,
                            _L("Print head profiles (*.json)|*.json"), wxFD_OPEN | wxFD_FILE_MUST_EXIST);
        if (pick_profile_file(picker) != wxID_OK) return;
        try {
            if (boost::filesystem::file_size(into_path(picker.GetPath())) > Nonplanar::HeadProfileMaxBytes)
                throw RuntimeError(into_u8(_L("The print head profile exceeds the 64 MB size limit.")));
            boost::nowide::ifstream input(into_u8(picker.GetPath()));
            if (!input) throw RuntimeError(into_u8(_L("Could not read the print head profile.")));
            std::ostringstream text;
            text << input.rdbuf();
            if (input.bad()) throw RuntimeError(into_u8(_L("Could not read the print head profile.")));
            HeadEnvelope imported = Nonplanar::load_head_envelope(text.str());
            for (size_t i = 0; i < imported.boxes.size(); ++i) {
                auto &box = imported.boxes[i];
                if (box.infinite_x && box.min.x() > box.max.x()) std::swap(box.min.x(), box.max.x());
                if (box.infinite_y && box.min.y() > box.max.y()) std::swap(box.min.y(), box.max.y());
                if (box.min.cwiseAbs().maxCoeff() > 10000. || box.max.cwiseAbs().maxCoeff() > 10000. ||
                    (box.max - box.min).maxCoeff() > 10000.)
                    throw RuntimeError(into_u8(_L("Imported component dimensions exceed the editor's 10000 mm limit.")));
                if (box.name.empty()) box.name = into_u8(format_wxstr(_L("Component %1%"), i + 1));
            }
            for (const double value : {imported.margin, imported.lateral_margin, imported.tip_flat_radius,
                                       imported.tip_allowance.radius, imported.tip_allowance.height})
                if (value < 0. || value > 10000.)
                    throw RuntimeError(into_u8(_L("Imported margins and nozzle allowances must be between 0 and 10000 mm.")));
            if (imported.name.empty()) imported.name = imported.id;
            // Commit only a fully parsed and validated draft; the active process and library are untouched.
            updating = true;
            head = imported;
            original = imported;
            base_id = imported.id;
            profile_name->GetTextCtrl()->ChangeValue(from_u8(head.name));
            notes->ChangeValue(from_u8(head.provenance));
            const std::array<double, 5> values{head.margin, head.lateral_margin, head.tip_flat_radius,
                                              head.tip_allowance.radius, head.tip_allowance.height};
            for (size_t i = 0; i < values.size(); ++i)
                parameters[i]->GetTextCtrl()->ChangeValue(wxString::Format("%.12g", values[i]));
            updating = false;
            rebuild(0);
            preview->fit();
            apply();
            status->SetLabel(_L("Profile imported as an editable draft. Save as to add it to your library."));
        } catch (const std::exception &error) {
            status->SetLabel(format_wxstr(_L("Could not import print head: %1%"), from_u8(error.what())));
        }
    }

    void export_profile()
    {
        if (!apply() || head.boxes.empty()) return;
        wxFileDialog picker(dialog, _L("Export print head profile"), wxEmptyString, from_u8(id_stem() + ".json"),
                            _L("Print head profiles (*.json)|*.json"), wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
        if (pick_profile_file(picker) != wxID_OK) return;
        try {
            const std::string json = Nonplanar::save_head_envelope(head) + '\n';
            Nonplanar::load_head_envelope(json);
            if (const std::error_code error = write_file_atomically(into_u8(picker.GetPath()), json))
                throw RuntimeError(error.message());
            status->SetLabel(_L("Print head profile exported."));
        } catch (const std::exception &error) {
            status->SetLabel(format_wxstr(_L("Could not export print head: %1%"), from_u8(error.what())));
        }
    }

    void build()
    {
        auto *root = new wxBoxSizer(wxVERTICAL);
        auto *identity = new wxBoxSizer(wxHORIZONTAL);
        identity->Add(new wxStaticText(dialog, wxID_ANY, _L("Profile name")), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, dialog->FromDIP(10));
        profile_name = new ::TextInput(dialog, format_wxstr(_L("%1% (custom)"), from_u8(head.name)), "", "",
                                       wxDefaultPosition, dialog->FromDIP(wxSize(450, 32)));
        profile_name->SetName(_L("Profile name"));
        profile_name->GetTextCtrl()->SetName("Profile name");
        inputs.push_back(profile_name);
        identity->Add(profile_name, 1, wxEXPAND);
        root->Add(identity, 0, wxEXPAND | wxALL, dialog->FromDIP(12));

        auto *container = new wxScrolledWindow(dialog, wxID_ANY);
        container->SetScrollRate(dialog->FromDIP(12), dialog->FromDIP(12));
        container->SetMinSize(dialog->FromDIP(wxSize(700, 350)));
        auto *body = new wxBoxSizer(wxHORIZONTAL);
        auto *left = new wxBoxSizer(wxVERTICAL);
        components = new wxDataViewListCtrl(container, wxID_ANY, wxDefaultPosition, dialog->FromDIP(wxSize(250, 420)), wxDV_NO_HEADER | wxDV_ROW_LINES | wxDV_MULTIPLE);
        components->SetName(_L("Head components"));
        components->AppendTextColumn(_L("Component"), wxDATAVIEW_CELL_INERT, dialog->FromDIP(245));
        left->Add(components, 1, wxEXPAND);
        auto *actions = new wxBoxSizer(wxHORIZONTAL);
        button(container, actions, _L("Add"), [this] {
            if (!apply()) return;
            HeadBox box; box.name = into_u8(_L("New component")); box.min = Vec3d(-5., -5., 5.); box.max = Vec3d(5., 5., 15.);
            head.boxes.push_back(box); rebuild(int(head.boxes.size()) - 1); apply();
        });
        duplicate = button(container, actions, _L("Duplicate"), [this] {
            if (!apply() || selected < 0) return;
            HeadBox box = head.boxes[selected]; box.name = into_u8(format_wxstr(_L("%1% (copy)"), from_u8(box.name)));
            head.boxes.push_back(std::move(box)); rebuild(int(head.boxes.size()) - 1); apply();
        });
        remove = button(container, actions, _L("Remove"), [this] {
            const auto rows = selected_rows();
            if (rows.empty()) return;
            // Removing geometry also provides a way out of invalid component edits.
            for (auto row = rows.rbegin(); row != rows.rend(); ++row) head.boxes.erase(head.boxes.begin() + *row);
            rebuild(head.boxes.empty() ? -1 : int(std::min(rows.front(), head.boxes.size() - 1)));
        });
        left->Add(actions, 0, wxTOP, dialog->FromDIP(8));
        auto *fresh = new wxBoxSizer(wxHORIZONTAL);
        button(container, fresh, _L("Create new toolhead"), [this] { create_new(); });
        left->Add(fresh, 0, wxTOP, dialog->FromDIP(8));
        auto *mesh_actions = new wxBoxSizer(wxHORIZONTAL);
        button(container, mesh_actions, _L("Import STL..."), [this] { import_stl_components(); })->SetToolTip(
            _L("Add separate STL components in their shared CAD coordinates. STL coordinates are interpreted as millimetres; use Scale to convert other units."));
        left->Add(mesh_actions, 0, wxTOP, dialog->FromDIP(8));
        body->Add(left, 0, wxEXPAND | wxRIGHT, dialog->FromDIP(12));

        auto *scroll = new wxScrolledWindow(container, wxID_ANY);
        scroll->SetScrollRate(0, dialog->FromDIP(12));
        scroll->SetMinSize(dialog->FromDIP(wxSize(300, 420)));
        auto *form = new wxBoxSizer(wxVERTICAL);
        component_form = form; component_scroll = scroll;
        form->Add(new wxStaticText(scroll, wxID_ANY, _L("Selected component")), 0, wxBOTTOM, dialog->FromDIP(6));
        component_name = new ::TextInput(scroll, "", "", "", wxDefaultPosition, dialog->FromDIP(wxSize(250, 30)));
        component_name->SetName(_L("Component name"));
        component_name->GetTextCtrl()->SetName("Component name");
        inputs.push_back(component_name);
        form->Add(component_name, 0, wxEXPAND | wxBOTTOM, dialog->FromDIP(8));
        const std::array<wxString, 6> labels{_L("Center X (mm)"), _L("Center Y (mm)"), _L("Bottom Z (mm)"),
                                            _L("Width X (mm)"), _L("Depth Y (mm)"), _L("Height Z (mm)")};
        for (size_t i = 0; i < labels.size(); ++i) dimensions[i] = input(scroll, labels[i], form, 0.);
        mesh_fields = new wxBoxSizer(wxVERTICAL);
        mesh_fields->Add(new wxStaticText(scroll, wxID_ANY, _L("STL placement")), 0, wxTOP | wxBOTTOM, dialog->FromDIP(8));
        mesh_local_origin = new LabeledCheckBox(scroll, _L("Use local model origin"));
        mesh_local_origin->SetName(_L("Use local model origin"));
        mesh_local_origin->SetToolTip(_L("Place the source mesh bottom center at the component origin before applying rotation, scale and offsets. Turn off to preserve shared CAD assembly coordinates."));
        mesh_local_origin->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent &e) { if (!updating) apply(); e.Skip(); });
        mesh_fields->Add(mesh_local_origin, 0, wxBOTTOM, dialog->FromDIP(6));
        const std::array<wxString, 8> mesh_labels{_L("Offset X (mm)"), _L("Offset Y (mm)"), _L("Offset Z (mm)"),
            _L("Rotation X (degrees)"), _L("Rotation Y (degrees)"), _L("Rotation Z (degrees)"), _L("Scale"), _L("Collision cell size (mm)")};
        for (size_t i = 0; i < mesh_labels.size(); ++i) mesh_parameters[i] = input(scroll, mesh_labels[i], mesh_fields, i == 6 ? 1. : i == 7 ? 0.5 : 0.);
        mesh_parameters[6]->SetToolTip(_L("STL has no unit information. Use 1 for millimetres or 25.4 to convert inches to millimetres."));
        mesh_parameters[7]->SetToolTip(_L("Smaller cells follow the STL more closely. Clearance checks use a conservative underside envelope; internal cavities may be filled. This changes collision precision, not the displayed mesh."));
        auto *origin_actions = new wxBoxSizer(wxHORIZONTAL);
        button(scroll, origin_actions, _L("Place bottom at origin"), [this] { place_mesh_at_origin(); })->SetToolTip(
            _L("Center this STL component on X/Y and place its lowest point at Z 0. Other components stay in place."));
        mesh_fields->Add(origin_actions, 0, wxTOP | wxBOTTOM, dialog->FromDIP(6));
        auto *shared_offset = new wxBoxSizer(wxHORIZONTAL);
        button(scroll, shared_offset, _L("Apply offset to all STLs"), [this] { share_mesh_offset(); })->SetToolTip(
            _L("Use this component's XYZ offset for every imported STL component. This aligns parts exported in shared CAD coordinates; their rotation and scale stay independent."));
        mesh_fields->Add(shared_offset, 0, wxBOTTOM, dialog->FromDIP(6));
        form->Add(mesh_fields, 0, wxEXPAND | wxBOTTOM, dialog->FromDIP(8));
        const std::array<wxString, 5> flag_labels{_L("Nozzle"), _L("Heater block"), _L("Cooling duct"), _L("Infinite X (gantry)"), _L("Infinite Y (gantry)")};
        for (size_t i = 0; i < flags.size(); ++i) {
            flags[i] = new LabeledCheckBox(scroll, flag_labels[i]);
            flags[i]->SetName(flag_labels[i]);
            flags[i]->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent &e) { if (!updating) apply(); e.Skip(); });
            form->Add(flags[i], 0, wxBOTTOM, dialog->FromDIP(4));
        }
        flags[2]->SetToolTip(_L("Only components marked as cooling ducts are omitted by Ignore cooling duct."));
        form->Add(new wxStaticText(scroll, wxID_ANY, _L("Clearance and nozzle")), 0, wxTOP | wxBOTTOM, dialog->FromDIP(10));
        const std::array<wxString, 5> parameter_labels{_L("Vertical margin (mm)"), _L("Lateral margin (mm)"), _L("Tip flat radius (mm)"),
                                                     _L("Tip allowance radius (mm)"), _L("Tip allowance height (mm)")};
        const std::array<double, 5> values{head.margin, head.lateral_margin, head.tip_flat_radius, head.tip_allowance.radius, head.tip_allowance.height};
        for (size_t i = 0; i < parameters.size(); ++i) parameters[i] = input(scroll, parameter_labels[i], form, values[i]);
        scroll->SetSizer(form); scroll->FitInside();
        body->Add(scroll, 0, wxEXPAND | wxRIGHT, dialog->FromDIP(12));

        auto *right = new wxBoxSizer(wxVERTICAL);
        auto *views = new wxBoxSizer(wxHORIZONTAL);
        wxArrayString choices; choices.Add(_L("Isometric")); choices.Add(_L("Front (X/Z)")); choices.Add(_L("Side (Y/Z)")); choices.Add(_L("Top (X/Y)"));
        view = new ::ComboBox(container, wxID_ANY, choices[0], wxDefaultPosition, dialog->FromDIP(wxSize(175, 30)), 0, nullptr, wxCB_READONLY);
        for (const auto &choice : choices) view->Append(choice);
        view->SetName(_L("Head preview view"));
        view->SetSelection(0);
        view->Bind(wxEVT_COMBOBOX, [this](wxCommandEvent &e) { preview->view(view->GetSelection()); e.Skip(); });
        views->Add(view, 1, wxRIGHT, dialog->FromDIP(5));
        button(container, views, _L("Fit"), [this] { preview->fit(); });
        right->Add(views, 0, wxEXPAND | wxBOTTOM, dialog->FromDIP(6));
        preview = new HeadEditorPreview(container);
        right->Add(preview, 1, wxEXPAND);
        auto *hint = new wxStaticText(container, wxID_ANY, _L("Left-drag to rotate; right-drag to pan; scroll to zoom. Fit resets the view. Orange marks the selected components. Dashed gantry volumes extend infinitely along the marked axes."));
        hint->Wrap(dialog->FromDIP(355));
        right->Add(hint, 0, wxEXPAND | wxTOP, dialog->FromDIP(6));
        right->Add(new wxStaticText(container, wxID_ANY, _L("Measurement notes")), 0, wxTOP | wxBOTTOM, dialog->FromDIP(6));
        notes = new wxTextCtrl(container, wxID_ANY, from_u8(head.provenance), wxDefaultPosition, dialog->FromDIP(wxSize(350, 65)), wxTE_MULTILINE);
        notes->SetName(_L("Measurement notes"));
        right->Add(notes, 0, wxEXPAND);
        body->Add(right, 1, wxEXPAND);
        container->SetSizer(body);
        container->FitInside();
        root->Add(container, 1, wxEXPAND | wxLEFT | wxRIGHT, dialog->FromDIP(12));
        status = new wxStaticText(dialog, wxID_ANY, _L("Edit a custom copy. Supplied profiles stay unchanged; manual edits are uncalibrated."));
        status->Wrap(dialog->FromDIP(920));
        root->Add(status, 0, wxEXPAND | wxALL, dialog->FromDIP(12));
        auto *footer = new DialogButtons(dialog, {L("Import..."), L("Export..."), L("Save as"), L("Cancel")}, _L("Save as"), 2);
        footer->GetButtonFromIndex(0)->SetToolTip(_L("Load a shared print head definition as an editable draft."));
        export_button = footer->GetButtonFromIndex(1);
        export_button->SetToolTip(_L("Export the current geometry, clearance settings and measurement notes as a shareable JSON profile."));
        footer->GetButtonFromIndex(0)->Bind(wxEVT_BUTTON, [this](wxCommandEvent &e) { import_profile(); e.Skip(); });
        footer->GetButtonFromIndex(1)->Bind(wxEVT_BUTTON, [this](wxCommandEvent &e) { export_profile(); e.Skip(); });
        save = footer->GetButtonFromID(wxID_SAVEAS);
        save->SetToolTip(_L("Save a new custom head profile and select it for this process."));
        save->Bind(wxEVT_BUTTON, [this](wxCommandEvent &e) {
            if (apply() && !head.boxes.empty()) {
                try {
                    auto &library = Nonplanar::HeadLibrary::instance();
                    for (const auto &id : library.ids())
                        if (const auto *existing = library.find(id); existing != nullptr && existing->name == head.name)
                            throw RuntimeError(into_u8(_L("A print head profile already uses this name. Enter a different profile name.")));
                    const std::string prefix = id_stem() + "-custom";
                    head.id = prefix;
                    for (size_t i = 2; library.find(head.id) != nullptr; ++i) head.id = prefix + "-" + std::to_string(i);
                    library.save_user_head(head);
                    dialog->EndModal(wxID_OK);
                } catch (const std::exception &error) { status->SetLabel(from_u8(error.what())); }
            }
            e.Skip();
        });
        footer->GetCANCEL()->Bind(wxEVT_BUTTON, [this](wxCommandEvent &e) { dialog->EndModal(wxID_CANCEL); e.Skip(); });
        root->Add(footer, 0, wxEXPAND | wxBOTTOM, dialog->FromDIP(10));
        profile_name->GetTextCtrl()->Bind(wxEVT_TEXT, [this](wxCommandEvent &e) { if (!updating) apply(); e.Skip(); });
        component_name->GetTextCtrl()->Bind(wxEVT_TEXT, [this](wxCommandEvent &e) { if (!updating) apply(); e.Skip(); });
        notes->Bind(wxEVT_TEXT, [this](wxCommandEvent &e) { if (!updating) apply(); e.Skip(); });
        components->Bind(wxEVT_DATAVIEW_SELECTION_CHANGED, [this](wxDataViewEvent &e) {
            if (!updating) {
                const auto rows = selected_rows();
                if (apply()) select(rows.size() == 1 ? int(rows.front()) : -1, false);
                else {
                    updating = true;
                    components->UnselectAll();
                    if (selected >= 0) components->SelectRow(unsigned(selected));
                    updating = false;
                }
                apply();
            }
            e.Skip();
        });
        head.name = into_u8(profile_name->GetTextCtrl()->GetValue());
        rebuild(0);
        dialog->SetSizerAndFit(root);
        int monitor = wxDisplay::GetFromWindow(dialog);
        if (monitor == wxNOT_FOUND) monitor = 0;
        const wxSize available = wxDisplay(unsigned(monitor)).GetClientArea().GetSize();
        const wxSize minimum = dialog->FromDIP(wxSize(760, 500));
        dialog->SetMinSize(wxSize(std::min(minimum.x, available.x), std::min(minimum.y, available.y)));
        const wxSize desired = dialog->FromDIP(wxSize(1100, 760));
        dialog->SetSize(wxSize(std::min(desired.x, available.x), std::min(desired.y, available.y)));
        dialog->CenterOnParent();
    }
};

NonplanarHeadDialog::NonplanarHeadDialog(wxWindow *parent, const HeadEnvelope &head)
    : DPIDialog(parent, wxID_ANY, _L("Edit print head"), wxDefaultPosition, wxDefaultSize, wxCAPTION | wxCLOSE_BOX | wxRESIZE_BORDER),
      m_impl(std::make_unique<Impl>(this, head))
{
    SetBackgroundColour(*wxWHITE);
    SetFont(Label::Body_12);
    m_impl->build();
    wxGetApp().UpdateDlgDarkUI(this);
}

NonplanarHeadDialog::~NonplanarHeadDialog()
{
    // Child teardown may send focus/selection events; keep their state alive until it finishes.
    m_impl->updating = true;
    DestroyChildren();
}
const HeadEnvelope &NonplanarHeadDialog::saved_head() const { return m_impl->head; }

void NonplanarHeadDialog::on_dpi_changed(const wxRect &suggested_rect)
{
    if (!m_impl) return;
    for (auto *field : m_impl->inputs) field->Rescale();
    for (auto *flag : m_impl->flags) flag->Rescale();
    for (auto *button : m_impl->buttons) button->Rescale();
    m_impl->view->Rescale();
    SetMinSize(FromDIP(wxSize(760, 500)));
    SetSize(suggested_rect);
    Layout();
    Refresh();
}

} // namespace Slic3r::GUI
