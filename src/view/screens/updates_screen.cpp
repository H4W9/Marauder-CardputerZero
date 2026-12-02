// SPDX-License-Identifier: AGPL-3.0-only
#include "updates_screen.h"
#include "asset_manager.h"
#include "bindings.h"
#include "theme.h"

namespace screen {
UpdatesScreen::UpdatesScreen(viewmodel::BaseViewModel& model, app::AssetManager& assets)
    : BaseScreen(model, assets) { init(); }

void UpdatesScreen::build_content(lv_obj_t* content) {
    auto label = [&](int y, int size) {
        auto* item = lv_label_create(content);
        lv_obj_set_pos(item, 9, y);
        lv_obj_set_width(item, 302);
        auto* font = assets().load_standard_font(size);
        lv_obj_set_style_text_font(item, font ? font : LV_FONT_DEFAULT, 0);
        lv_label_set_long_mode(item, LV_LABEL_LONG_WRAP);
        return item;
    };
    heading_ = label(3, 13);
    versions_ = label(23, 11);
    status_ = label(42, 10);
    notes_ = label(62, 10);
    prompt_ = label(105, 10);
    reactive::observe_obj(content, view_model().update_subject(), [](lv_observer_t* observer, lv_subject_t*) {
        static_cast<UpdatesScreen*>(lv_observer_get_user_data(observer))->render();
    }, this);
}

void UpdatesScreen::render() {
    const auto colors = view::palette(view_model().is_dark_mode());
    const auto& result = view_model().update_result();
    lv_label_set_text(heading_, "APP UPDATES");
    const std::string versions = "Installed  " + (result.current.empty() ? std::string("...") : result.current) +
                                 "     Latest  " + (result.latest.empty() ? std::string("--") : result.latest);
    lv_label_set_text(versions_, versions.c_str());
    const std::string status = result.state == "available" ? "UPDATE AVAILABLE" :
        result.state == "current" ? "UP TO DATE" : result.state == "checking" ? "CHECKING" :
        result.state == "installed" ? "INSTALLED" : result.state == "error" ? "UPDATE ERROR" : "NO RELEASE";
    lv_label_set_text(status_, status.c_str());
    const auto notes = view_model().update_notes_window();
    lv_label_set_text(notes_, notes.c_str());
    lv_label_set_text(prompt_, view_model().update_confirming() ?
        "Install this update? Enter to confirm" : result.message.c_str());
    lv_obj_set_style_text_color(heading_, colors.text, 0);
    lv_obj_set_style_text_color(versions_, colors.info, 0);
    lv_obj_set_style_text_color(status_, result.state == "error" ? colors.error : colors.info, 0);
    lv_obj_set_style_text_color(notes_, colors.text, 0);
    lv_obj_set_style_text_color(prompt_, colors.text_disabled, 0);
    set_key_guide(view_model().update_busy() ? "F/X Notes    Esc Back" :
        result.state == "available" ? "F/X Notes  Enter Install  D Check  Esc Back" :
        "F/X Notes  D Check  Esc Back");
}
}
