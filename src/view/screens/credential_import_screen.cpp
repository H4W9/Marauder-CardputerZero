// SPDX-License-Identifier: AGPL-3.0-only
#include "credential_import_screen.h"
#include "asset_manager.h"
#include "bindings.h"
#include "theme.h"

#include <algorithm>

namespace screen {

CredentialImportScreen::CredentialImportScreen(viewmodel::BaseViewModel& model, app::AssetManager& assets)
    : BaseScreen(model, assets) { init(); }

void CredentialImportScreen::build_content(lv_obj_t* content) {
    auto* small = assets().load_standard_font(10);
    auto* regular = assets().load_standard_font(11);
    title_ = lv_label_create(content);
    lv_obj_set_pos(title_, 8, 2);
    lv_obj_set_width(title_, 304);
    lv_obj_set_style_text_font(title_, regular ? regular : LV_FONT_DEFAULT, 0);
    message_ = lv_label_create(content);
    lv_obj_set_pos(message_, 8, 20);
    lv_obj_set_width(message_, 304);
    lv_label_set_long_mode(message_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(message_, small ? small : LV_FONT_DEFAULT, 0);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i];
        row.box = lv_obj_create(content);
        lv_obj_remove_style_all(row.box);
        lv_obj_set_pos(row.box, 6, 37 + static_cast<int>(i) * 28);
        lv_obj_set_size(row.box, 308, 25);
        lv_obj_set_style_radius(row.box, 4, 0);
        lv_obj_set_style_bg_opa(row.box, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(row.box, 1, 0);
        lv_obj_clear_flag(row.box, LV_OBJ_FLAG_SCROLLABLE);
        row.name = lv_label_create(row.box);
        lv_obj_set_pos(row.name, 7, 5);
        lv_obj_set_width(row.name, 218);
        lv_label_set_long_mode(row.name, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(row.name, regular ? regular : LV_FONT_DEFAULT, 0);
        row.status = lv_label_create(row.box);
        lv_obj_align(row.status, LV_ALIGN_RIGHT_MID, -7, 0);
        lv_obj_set_style_text_font(row.status, small ? small : LV_FONT_DEFAULT, 0);
    }
    reactive::observe_obj(content, view_model().credential_import_subject(),
        [](lv_observer_t* observer, lv_subject_t*) {
            static_cast<CredentialImportScreen*>(lv_observer_get_user_data(observer))->render();
        }, this);
    render();
}

void CredentialImportScreen::render() {
    auto& vm = view_model();
    const auto colors = view::palette(vm.is_dark_mode());
    const bool instructions = vm.credential_import_view() == viewmodel::BaseViewModel::CredentialImportView::Instructions;
    const bool devices = vm.credential_import_view() == viewmodel::BaseViewModel::CredentialImportView::Devices;
    const auto& drives = vm.credential_import_devices();
    const auto& fields = vm.credential_import_fields();
    const auto& marked = vm.credential_import_marked();
    const auto count = instructions ? rows_.size() : devices ? drives.size() : fields.size();
    lv_label_set_text(title_, instructions ? "Prepare credential USB" :
        devices ? "Import credentials > USB" : "Import credentials > Files");
    lv_label_set_text(message_, vm.credential_import_message().c_str());
    lv_obj_set_style_text_color(title_, colors.text, 0);
    lv_obj_set_style_text_color(message_, colors.text_disabled, 0);
    const auto cursor = vm.credential_import_cursor();
    if (cursor < first_) first_ = cursor;
    if (cursor >= first_ + rows_.size()) first_ = cursor + 1 - rows_.size();
    for (std::size_t row_index = 0; row_index < rows_.size(); ++row_index) {
        auto& row = rows_[row_index];
        const auto index = first_ + row_index;
        if (index >= count) { lv_obj_add_flag(row.box, LV_OBJ_FLAG_HIDDEN); continue; }
        lv_obj_remove_flag(row.box, LV_OBJ_FLAG_HIDDEN);
        const bool focus = index == cursor;
        lv_obj_set_style_bg_color(row.box, focus ? colors.button : colors.surface, 0);
        lv_obj_set_style_border_color(row.box, focus ? colors.warning : colors.border, 0);
        std::string name, status;
        if (instructions) {
            static constexpr const char* names[] = {"wigle_api_name", "wigle_token_key", "wdg_wars_api_key"};
            static constexpr const char* roles[] = {"WiGLE NAME", "WiGLE TOKEN", "WDG KEY"};
            name = names[index];
            status = roles[index];
        } else if (devices) {
            name = drives[index].label.empty() ? "USB storage" : drives[index].label;
            status = drives[index].mount_path.empty() ? "UNMOUNTED" : "MOUNTED";
        } else {
            name = std::string(marked[index] ? "[x] " : "[ ] ") + fields[index].name;
            status = fields[index].found ? "FOUND" : "MISSING";
        }
        lv_label_set_text(row.name, name.c_str());
        lv_label_set_text(row.status, status.c_str());
        lv_obj_set_style_text_color(row.name, colors.text, 0);
        lv_obj_set_style_text_color(row.status, status == "FOUND" ? colors.success :
                                    status == "MISSING" ? colors.text_disabled : colors.info, 0);
    }
    set_key_guide(vm.credential_import_busy() ? "Working..." : instructions ?
        "Enter Scan USB  Esc Back" : devices ?
        "Enter Open  R Refresh  Esc Help" : "Enter Mark  I Import  A All  Esc USB");
}

} // namespace screen
