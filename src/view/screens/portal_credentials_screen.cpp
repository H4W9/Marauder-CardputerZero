// SPDX-License-Identifier: AGPL-3.0-only
#include "portal_credentials_screen.h"
#include "asset_manager.h"
#include "bindings.h"
#include "theme.h"
#include <algorithm>
#include <vector>

namespace screen {
PortalCredentialsScreen::PortalCredentialsScreen(viewmodel::BaseViewModel& model, app::AssetManager& assets)
    : BaseScreen(model, assets) { init(); }
void PortalCredentialsScreen::build_content(lv_obj_t* content) {
    auto* small = assets().load_standard_font(10); auto* regular = assets().load_standard_font(11);
    title_ = lv_label_create(content); lv_obj_set_pos(title_, 8, 2); lv_obj_set_width(title_, 220);
    lv_obj_set_style_text_font(title_, regular ? regular : LV_FONT_DEFAULT, 0);
    count_ = lv_label_create(content); lv_obj_align(count_, LV_ALIGN_TOP_RIGHT, -8, 3);
    lv_obj_set_style_text_font(count_, small ? small : LV_FONT_DEFAULT, 0);
    message_ = lv_label_create(content); lv_obj_set_pos(message_, 9, 25); lv_obj_set_width(message_, 300);
    lv_label_set_long_mode(message_, LV_LABEL_LONG_WRAP); lv_obj_set_style_text_font(message_, regular ? regular : LV_FONT_DEFAULT, 0);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i]; row.box = lv_obj_create(content); lv_obj_remove_style_all(row.box);
        lv_obj_set_pos(row.box, 6, 22 + static_cast<int>(i) * 25); lv_obj_set_size(row.box, 308, 23);
        lv_obj_set_style_radius(row.box, 4, 0); lv_obj_set_style_bg_opa(row.box, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(row.box, 1, 0); lv_obj_clear_flag(row.box, LV_OBJ_FLAG_SCROLLABLE);
        row.name = lv_label_create(row.box); lv_obj_set_pos(row.name, 7, 1); lv_obj_set_width(row.name, 188);
        lv_label_set_long_mode(row.name, LV_LABEL_LONG_DOT); lv_obj_set_style_text_font(row.name, regular ? regular : LV_FONT_DEFAULT, 0);
        row.meta = lv_label_create(row.box); lv_obj_set_pos(row.meta, 198, 2); lv_obj_set_width(row.meta, 103);
        lv_label_set_long_mode(row.meta, LV_LABEL_LONG_DOT); lv_obj_set_style_text_align(row.meta, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_style_text_font(row.meta, small ? small : LV_FONT_DEFAULT, 0);
    }
    reactive::observe_obj(content, view_model().portal_credentials_subject(), [](lv_observer_t* observer, lv_subject_t*) {
        static_cast<PortalCredentialsScreen*>(lv_observer_get_user_data(observer))->render();
    }, this);
}
void PortalCredentialsScreen::render() {
    auto& vm = view_model(); using V = viewmodel::BaseViewModel::PortalCredentialView;
    const auto mode = vm.portal_credentials_view(); const auto colors = view::palette(vm.is_dark_mode());
    struct Flat {
        const platform::portal::CredentialCaptureField* field;
        const platform::portal::CredentialCaptureEntry* entry;
    };
    std::vector<Flat> flat;
    if (mode == V::Entries || mode == V::Detail) for (const auto& entry : vm.portal_credential_entries())
        for (const auto& field : entry.fields) flat.push_back({&field, &entry});
    const std::size_t total = mode == V::Files ? vm.portal_credential_files().size() :
        mode == V::Entries ? flat.size() : mode == V::Devices ? vm.portal_credential_mounts().size() : 0;
    const auto cursor = vm.portal_credentials_cursor();
    const bool busy = vm.portal_credentials_busy();
    lv_label_set_text(title_, mode == V::Files ? "Portal credentials" : mode == V::Entries ? "Captured submissions" :
        mode == V::Detail ? "Credential detail" : "Export to USB");
    std::string count_text;
    if (mode == V::Detail && cursor < flat.size()) {
        const auto safe = vm.screen_secret_bytes(flat[cursor].field->value);
        const auto pages = std::max<std::size_t>(1, (safe.size() + 87) / 88);
        count_text = std::to_string(vm.portal_credentials_detail_page() + 1) + "/" + std::to_string(pages);
    } else count_text = std::to_string(total) + (mode == V::Entries ? " fields" : " items");
    lv_label_set_text(count_, count_text.c_str());
    lv_obj_set_style_text_color(count_, mode == V::Entries || mode == V::Detail ? colors.success : colors.info, 0);
    const bool empty = mode != V::Detail && total == 0;
    const bool detail = mode == V::Detail && cursor < flat.size();
    const bool show_message = busy || detail || empty || !vm.portal_credentials_message().empty();
    if (show_message) lv_obj_remove_flag(message_, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(message_, LV_OBJ_FLAG_HIDDEN);
    std::string message;
    if (detail) {
        const auto safe = vm.screen_secret_bytes(flat[cursor].field->value);
        const auto offset = std::min(vm.portal_credentials_detail_page() * std::size_t{88}, safe.size());
        message = vm.screen_field(flat[cursor].field->name) + "\nClient " +
            vm.screen_identifier(flat[cursor].entry->client) + "\nTime " +
            vm.screen_field(flat[cursor].entry->timestamp) + "\nValue: " + safe.substr(offset, 88);
    } else if (!vm.portal_credentials_message().empty()) message = vm.portal_credentials_message();
    else message = mode == V::Files ? "No Evil Portal credential captures saved." :
        mode == V::Entries ? "No fields captured." : "No mounted USB storage found.";
    lv_label_set_text(message_, message.c_str());
    lv_obj_set_style_text_color(message_, colors.text_disabled, 0);
    if (cursor < first_) first_ = cursor;
    if (cursor >= first_ + rows_.size()) first_ = cursor + 1 - rows_.size();
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i]; const auto index = first_ + i;
        lv_obj_set_y(row.box, (show_message ? 38 : 22) + static_cast<int>(i) * (show_message ? 21 : 25));
        lv_obj_set_height(row.box, show_message ? 20 : 23);
        if (busy || detail || empty || index >= total) { lv_obj_add_flag(row.box, LV_OBJ_FLAG_HIDDEN); continue; }
        lv_obj_remove_flag(row.box, LV_OBJ_FLAG_HIDDEN); const bool focus = index == cursor;
        lv_obj_set_style_bg_color(row.box, focus ? colors.button : colors.surface, 0);
        lv_obj_set_style_border_color(row.box, focus ? colors.warning : colors.border, 0);
        std::string name, meta;
        if (mode == V::Files) { const auto& file = vm.portal_credential_files()[index]; name = vm.screen_capture_name(file.name); meta = std::to_string(file.bytes) + " B"; }
        else if (mode == V::Entries) { name = vm.screen_field(flat[index].field->name) + " = " + vm.screen_secret_bytes(flat[index].field->value); meta = vm.screen_identifier(flat[index].entry->client); }
        else { const auto& mount = vm.portal_credential_mounts()[index]; name = mount.label.empty() ? "USB storage" : vm.screen_field(mount.label); meta = mount.read_only ? "READ ONLY" : "WRITE"; }
        lv_label_set_text(row.name, name.c_str()); lv_label_set_text(row.meta, meta.c_str());
        lv_obj_set_style_text_color(row.name, colors.text, 0); lv_obj_set_style_text_color(row.meta, colors.text_disabled, 0);
    }
    set_key_guide(busy ? "Esc Cancel" : mode == V::Files ? "F/X Browse  Enter View  E Export  DEL Delete" :
        mode == V::Entries ? "F/X Fields  Enter Detail  Esc Files" :
        mode == V::Detail ? "F/X Value pages  Enter/Esc Back" : "F/X Drives  Enter Export  Esc Files");
}
} // namespace screen
