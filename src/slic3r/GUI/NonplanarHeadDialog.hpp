#pragma once

#include "GUI_Utils.hpp"
#include "libslic3r/Nonplanar/HeadEnvelope.hpp"
#include <memory>
#include <wx/gdicmn.h>

class wxWindow;

namespace Slic3r::GUI {

class NonplanarHeadDialog final : public DPIDialog
{
public:
    NonplanarHeadDialog(wxWindow *parent, const Nonplanar::HeadEnvelope &head);
    ~NonplanarHeadDialog() override;
    const Nonplanar::HeadEnvelope &saved_head() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    void on_dpi_changed(const wxRect &suggested_rect) override;
};

} // namespace Slic3r::GUI
