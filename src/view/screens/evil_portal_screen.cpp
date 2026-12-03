// SPDX-License-Identifier: AGPL-3.0-only
#include "evil_portal_screen.h"
#include "asset_manager.h"
#include "bindings.h"
#include "theme.h"
#include <algorithm>

namespace screen {
EvilPortalScreen::EvilPortalScreen(viewmodel::BaseViewModel& model, app::AssetManager& assets)
    : BaseScreen(model, assets) { init(); }

void EvilPortalScreen::build_content(lv_obj_t* content) {
    auto* small = assets().load_standard_font(10);
    auto* regular = assets().load_standard_font(11);
    title_ = lv_label_create(content); lv_obj_set_pos(title_, 8, 2); lv_obj_set_width(title_, 190);
    lv_obj_set_style_text_font(title_, regular ? regular : LV_FONT_DEFAULT, 0);
    count_ = lv_label_create(content); lv_obj_set_width(count_, 116);
    lv_obj_align(count_, LV_ALIGN_TOP_RIGHT, -8, 3);
    lv_obj_set_style_text_align(count_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(count_, small ? small : LV_FONT_DEFAULT, 0);
    message_ = lv_label_create(content); lv_obj_set_pos(message_, 9, 24); lv_obj_set_width(message_, 302);
    lv_label_set_long_mode(message_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(message_, regular ? regular : LV_FONT_DEFAULT, 0);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i]; row.box = lv_obj_create(content); lv_obj_remove_style_all(row.box);
        lv_obj_set_pos(row.box, 6, 22 + static_cast<int>(i) * 25); lv_obj_set_size(row.box, 308, 23);
        lv_obj_set_style_radius(row.box, 4, 0); lv_obj_set_style_bg_opa(row.box, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(row.box, 1, 0); lv_obj_clear_flag(row.box, LV_OBJ_FLAG_SCROLLABLE);
        row.name = lv_label_create(row.box); lv_obj_set_pos(row.name, 7, 1); lv_obj_set_width(row.name, 205);
        lv_label_set_long_mode(row.name, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(row.name, regular ? regular : LV_FONT_DEFAULT, 0);
        row.meta = lv_label_create(row.box); lv_obj_set_pos(row.meta, 214, 3); lv_obj_set_width(row.meta, 87);
        lv_obj_set_style_text_align(row.meta, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_style_text_font(row.meta, small ? small : LV_FONT_DEFAULT, 0);
    }
    reactive::observe_obj(content, view_model().evil_portal_subject(), [](lv_observer_t* observer, lv_subject_t*) {
        static_cast<EvilPortalScreen*>(lv_observer_get_user_data(observer))->render();
    }, this);
}

void EvilPortalScreen::render() {
    auto& vm = view_model(); using V = viewmodel::BaseViewModel::EvilPortalView;
    const auto mode = vm.evil_portal_view(); const auto colors = view::palette(vm.is_dark_mode());
    const char* title = mode == V::Source ? "Evil Portal target" : mode == V::Ssid ? "Portal SSID" :
        mode == V::Security ? "Portal security" : mode == V::Channel ? "Portal channel" :
        mode == V::Html ? "Portal HTML" : mode == V::Review ? "Review Evil Portal" :
        mode == V::LiveDetail ? "Captured submission" : "Evil Portal live";
    lv_label_set_text(title_, title);
    std::size_t total = mode == V::Source ? vm.evil_portal_networks().size() + 1 : mode == V::Security ? 2 :
        mode == V::Channel ? vm.evil_portal_channels().size() : mode == V::Html ? vm.evil_portal_html().size() :
        mode == V::Live ? vm.evil_portal_events().size() : 0;
    const auto cursor = vm.evil_portal_cursor();
    std::string count_text;
    if (mode == V::Live) count_text = std::to_string(vm.evil_portal_capture_count()) + " cred | " +
        std::to_string(vm.evil_portal_connected_clients()) + " dev";
    else if (mode == V::LiveDetail && cursor < vm.evil_portal_events().size()) {
        const auto detail = vm.evil_portal_submission_detail();
        const auto pages = std::max<std::size_t>(1, (detail.size() + 87) / 88);
        count_text = std::to_string(vm.evil_portal_detail_page() + 1) + "/" + std::to_string(pages);
    } else if (total) count_text = std::to_string(cursor + 1) + "/" + std::to_string(total);
    lv_label_set_text(count_, count_text.c_str());
    lv_obj_set_style_text_color(count_, mode == V::Live ? colors.success : colors.warning, 0);
    const bool message_only = mode == V::Ssid || mode == V::Review || mode == V::LiveDetail ||
                              (mode == V::Html && total == 0);
    const bool show_message = message_only || mode == V::Live;
    if (show_message) lv_obj_remove_flag(message_, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(message_, LV_OBJ_FLAG_HIDDEN);
    if (mode == V::Ssid) {
        const auto shown = vm.evil_portal_ssid().empty() ? "_" : vm.screen_ssid(vm.evil_portal_ssid());
        lv_label_set_text(message_, (std::string(vm.evil_portal_editing() ? "Typing: " : "SSID: ") + shown + "\n" + vm.evil_portal_message()).c_str());
    } else if (mode == V::Review) {
        const auto html = vm.evil_portal_html_name().empty() ? std::string("None") : vm.evil_portal_html_name();
        const auto security = vm.evil_portal_password().empty() ? "Open" : "WPA2 (password set)";
        const auto text = "SSID  " + vm.screen_ssid(vm.evil_portal_ssid()) + "\nSecurity  " + security +
            "\nChannel  " + std::to_string(vm.evil_portal_channel()) + "\nHTML  " + vm.screen_capture_name(html) +
            "\n" + vm.evil_portal_message();
        lv_label_set_text(message_, text.c_str());
    } else if (mode == V::LiveDetail && cursor < vm.evil_portal_events().size()) {
        const auto detail = vm.evil_portal_submission_detail();
        const auto offset = std::min(vm.evil_portal_detail_page() * std::size_t{88}, detail.size());
        lv_label_set_text(message_, detail.substr(offset, 88).c_str());
    } else if ((mode == V::Html && total == 0) || mode == V::Live)
        lv_label_set_text(message_, vm.evil_portal_message().c_str());
    lv_obj_set_style_text_color(message_, colors.text_disabled, 0);
    if (cursor < first_) first_ = cursor;
    if (cursor >= first_ + rows_.size()) first_ = cursor + 1 - rows_.size();

    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i]; const auto index = first_ + i;
        lv_obj_set_y(row.box, (mode == V::Live ? 38 : 22) + static_cast<int>(i) * (mode == V::Live ? 21 : 25));
        lv_obj_set_height(row.box, mode == V::Live ? 20 : 23);
        if (message_only || index >= total) { lv_obj_add_flag(row.box, LV_OBJ_FLAG_HIDDEN); continue; }
        lv_obj_remove_flag(row.box, LV_OBJ_FLAG_HIDDEN);
        const bool focus = index == cursor;
        lv_obj_set_style_bg_color(row.box, focus ? colors.button : colors.surface, 0);
        lv_obj_set_style_border_color(row.box, focus ? colors.warning : colors.border, 0);
        std::string name, meta;
        if (mode == V::Source) {
            if (index == 0) { name = "Custom SSID"; meta = "TYPE"; }
            else { const auto& ap = vm.evil_portal_networks()[index - 1]; name = ap.raw_ssid.empty() ? "[hidden AP]" : vm.screen_ssid(ap.raw_ssid); meta = "CH " + std::to_string(ap.channel); }
        } else if (mode == V::Security) { name = index ? "WPA2 password" : "Open network"; meta = index ? "TYPE" : "OPEN"; }
        else if (mode == V::Channel) { name = "Channel " + std::to_string(vm.evil_portal_channels()[index]); meta = "SELECT"; }
        else if (mode == V::Html) { name = vm.screen_capture_name(vm.evil_portal_html()[index].name); meta = "HTML"; }
        else if (mode == V::Live) {
            const auto& event = vm.evil_portal_events()[index];
            for (const auto& field : event.fields) {
                if (!name.empty()) name += " | ";
                name += vm.screen_field(field.name) + "=" + vm.screen_field(field.value);
            }
            meta = std::to_string(event.sequence);
        }
        lv_label_set_text(row.name, name.c_str()); lv_label_set_text(row.meta, meta.c_str());
        lv_obj_set_style_text_color(row.name, colors.text, 0);
        lv_obj_set_style_text_color(row.meta, mode == V::Live ? colors.success : colors.text_disabled, 0);
    }
    set_key_guide(mode == V::Live ? "F/X Browse  Enter Detail  Esc Stop" :
        mode == V::LiveDetail ? "F/X Value pages  Enter/Esc Back" : vm.evil_portal_editing() ?
        "Type  Backspace  Enter Accept  Esc Cancel" : mode == V::Review ?
        "Enter START  Esc Edit" : "F/X Choose  Enter Next  Esc Back");
}
} // namespace screen
