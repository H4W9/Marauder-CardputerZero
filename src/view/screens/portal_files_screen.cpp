// SPDX-License-Identifier: AGPL-3.0-only
#include "portal_files_screen.h"
#include "asset_manager.h"
#include "bindings.h"
#include "theme.h"

#include <algorithm>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace screen {
namespace {
std::string size_label(std::uint64_t bytes) {
    if (bytes >= 1048576) {
        std::ostringstream out;
        out << std::fixed << std::setprecision(1) << static_cast<double>(bytes) / 1048576.0 << " MiB";
        return out.str();
    }
    if (bytes >= 1024) return std::to_string(bytes / 1024) + " KiB";
    return std::to_string(bytes) + " B";
}
std::string clip_name(std::string value) {
    constexpr std::size_t limit = 52;
    if (value.size() <= limit) return value;
    std::size_t cut = limit - 3;
    while (cut && (static_cast<unsigned char>(value[cut]) & 0xC0) == 0x80) --cut;
    value.resize(cut);
    return value + "...";
}
std::string time_label(std::int64_t epoch) {
    const std::time_t value = static_cast<std::time_t>(epoch);
    std::tm time{};
    if (!localtime_r(&value, &time)) return "Unknown date";
    char text[24]{};
    std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M", &time);
    return text;
}
}

PortalFilesScreen::PortalFilesScreen(viewmodel::BaseViewModel& model, app::AssetManager& assets)
    : BaseScreen(model, assets) { init(); }

void PortalFilesScreen::build_content(lv_obj_t* content) {
    auto* small = assets().load_standard_font(10);
    auto* regular = assets().load_standard_font(11);
    title_ = lv_label_create(content);
    lv_obj_set_pos(title_, 8, 2);
    lv_obj_set_width(title_, 220);
    lv_label_set_long_mode(title_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(title_, regular ? regular : LV_FONT_DEFAULT, 0);
    count_ = lv_label_create(content);
    lv_obj_align(count_, LV_ALIGN_TOP_RIGHT, -8, 3);
    lv_obj_set_style_text_font(count_, small ? small : LV_FONT_DEFAULT, 0);
    message_ = lv_label_create(content);
    lv_obj_set_pos(message_, 9, 26);
    lv_obj_set_width(message_, 300);
    lv_label_set_long_mode(message_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(message_, regular ? regular : LV_FONT_DEFAULT, 0);
    progress_label_ = lv_label_create(content);
    lv_obj_set_pos(progress_label_, 9, 42);
    lv_obj_set_width(progress_label_, 300);
    lv_obj_set_style_text_font(progress_label_, regular ? regular : LV_FONT_DEFAULT, 0);
    progress_ = lv_bar_create(content);
    lv_obj_set_pos(progress_, 9, 72);
    lv_obj_set_size(progress_, 300, 10);
    lv_bar_set_range(progress_, 0, 100);
    for (auto* item : {progress_label_, progress_}) lv_obj_add_flag(item, LV_OBJ_FLAG_HIDDEN);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i];
        row.box = lv_obj_create(content);
        lv_obj_remove_style_all(row.box);
        lv_obj_set_pos(row.box, 6, 21 + static_cast<int>(i) * 25);
        lv_obj_set_size(row.box, 308, 23);
        lv_obj_set_style_radius(row.box, 4, 0);
        lv_obj_set_style_bg_opa(row.box, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(row.box, 1, 0);
        lv_obj_clear_flag(row.box, LV_OBJ_FLAG_SCROLLABLE);
        row.name = lv_label_create(row.box);
        lv_obj_set_pos(row.name, 7, 1);
        lv_obj_set_width(row.name, 294);
        lv_label_set_long_mode(row.name, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(row.name, regular ? regular : LV_FONT_DEFAULT, 0);
        row.meta = lv_label_create(row.box);
        lv_obj_set_pos(row.meta, 7, 12);
        lv_obj_set_width(row.meta, 294);
        lv_label_set_long_mode(row.meta, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(row.meta, small ? small : LV_FONT_DEFAULT, 0);
    }
    reactive::observe_obj(content, view_model().portal_files_subject(), [](lv_observer_t* observer, lv_subject_t*) {
        static_cast<PortalFilesScreen*>(lv_observer_get_user_data(observer))->render();
    }, this);
}

void PortalFilesScreen::render() {
    auto& vm = view_model();
    const auto colors = view::palette(vm.is_dark_mode());
    const auto mode = vm.portal_view();
    const bool local = mode == viewmodel::BaseViewModel::PortalView::Local;
    const bool devices = mode == viewmodel::BaseViewModel::PortalView::Devices;
    const bool details = local && vm.portal_details() && vm.portal_cursor() < vm.portal_local_files().size();
    const bool importing = vm.portal_importing();
    const bool mounting = vm.portal_mounting();
    const bool listing = vm.portal_listing();
    const bool summary = vm.portal_summary() && !importing && !mounting;
    const auto& local_files = vm.portal_local_files();
    const auto& mounts = vm.portal_mounts();
    const auto& external = vm.portal_external_files();
    const std::size_t item_count = local ? local_files.size() : devices ? mounts.size() : external.size();
    const auto marked = static_cast<std::size_t>(std::count(vm.portal_selected().begin(), vm.portal_selected().end(), true));
    const std::string title = details ? "Portal details" : local ? "Portal HTML" :
        devices ? "External storage" : "USB root HTML";
    lv_label_set_text(title_, title.c_str());
    std::string count = local ? std::to_string(item_count) + " local" :
        devices ? std::to_string(item_count) + " drives" :
        std::to_string(marked) + "/" + std::to_string(item_count) + " marked";
    lv_label_set_text(count_, count.c_str());
    lv_obj_set_style_text_color(title_, colors.text, 0);
    lv_obj_set_style_text_color(count_, local ? colors.info : colors.warning, 0);

    const bool empty = item_count == 0;
    lv_obj_set_pos(message_, 9, summary ? 102 : 26);
    lv_label_set_long_mode(message_, summary ? LV_LABEL_LONG_DOT : LV_LABEL_LONG_WRAP);
    if (details || empty || importing || mounting || listing || summary) lv_obj_remove_flag(message_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(message_, LV_OBJ_FLAG_HIDDEN);
    if (details) {
        const auto& file = local_files[vm.portal_cursor()];
        const auto name = clip_name(vm.screen_capture_name(file.name));
        const auto text = name + "\nSize  " + size_label(file.bytes) +
            "\nModified  " + time_label(file.modified) + "\nFolder  ~/Documents/Marauder/portal";
        lv_label_set_text(message_, text.c_str());
    } else if (importing) lv_label_set_text(message_, vm.portal_message().c_str());
    else if (mounting) lv_label_set_text(message_, "Mounting selected USB storage...");
    else if (listing) lv_label_set_text(message_, "Reading HTML files from USB root...");
    else if (summary) lv_label_set_text(message_, vm.portal_message().c_str());
    else if (empty) lv_label_set_text(message_, vm.portal_message().empty() ?
        (local ? "No portal HTML saved.\nPress I to import from USB." :
         devices ? "Insert a mounted USB thumb drive." : "No HTML files in the drive root.") :
        vm.portal_message().c_str());
    lv_obj_set_style_text_color(message_, colors.text_disabled, 0);

    for (auto* item : {progress_label_, progress_}) {
        if (importing) lv_obj_remove_flag(item, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(item, LV_OBJ_FLAG_HIDDEN);
    }
    if (importing) {
        const auto done = vm.portal_import_done();
        const auto total = vm.portal_import_total();
        const auto percent = total ? static_cast<unsigned>(std::min<std::size_t>(100, done * 100 / total)) : 0;
        const auto label = std::to_string(done) + " / " + std::to_string(total);
        lv_label_set_text(progress_label_, label.c_str());
        lv_bar_set_value(progress_, static_cast<int32_t>(percent), LV_ANIM_OFF);
        lv_obj_set_style_bg_color(progress_, colors.surface, LV_PART_MAIN);
        lv_obj_set_style_bg_color(progress_, colors.warning, LV_PART_INDICATOR);
    }

    const auto cursor = vm.portal_cursor();
    const auto visible_rows = rows_.size() - static_cast<std::size_t>(summary);
    if (cursor < first_) first_ = cursor;
    if (cursor >= first_ + visible_rows) first_ = cursor + 1 - visible_rows;
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i];
        const auto index = first_ + i;
        if (details || importing || mounting || listing || (summary && i == rows_.size() - 1) || index >= item_count) {
            lv_obj_add_flag(row.box, LV_OBJ_FLAG_HIDDEN); continue;
        }
        lv_obj_remove_flag(row.box, LV_OBJ_FLAG_HIDDEN);
        const bool focus = index == cursor;
        lv_obj_set_style_bg_color(row.box, focus ? colors.button : colors.surface, 0);
        lv_obj_set_style_border_color(row.box, focus ? colors.warning : colors.border, 0);
        std::string name, meta;
        if (local) {
            name = vm.screen_capture_name(local_files[index].name);
            meta = time_label(local_files[index].modified) + "  " + size_label(local_files[index].bytes);
        } else if (devices) {
            name = mounts[index].label.empty() ? "USB storage" : mounts[index].label;
            meta = mounts[index].interface + "  " + (mounts[index].mount_path.empty() ? "NOT MOUNTED" :
                mounts[index].read_only ? "READ ONLY" : "READ/WRITE");
        } else {
            name = std::string(index < vm.portal_selected().size() && vm.portal_selected()[index] ? "[x] " : "[ ] ") +
                   vm.screen_capture_name(external[index].name);
            meta = time_label(external[index].modified) + "  " + size_label(external[index].bytes);
        }
        lv_label_set_text(row.name, name.c_str());
        lv_label_set_text(row.meta, meta.c_str());
        lv_obj_set_style_text_color(row.name, colors.text, 0);
        lv_obj_set_style_text_color(row.meta, focus ? colors.warning : colors.text_disabled, 0);
    }
    set_key_guide(mounting ? "Mounting USB storage..." :
        listing ? "Reading USB root..." :
        importing ? "Esc Cancel import" :
        details ? "DEL Remove  Esc List  I USB" :
        local ? "F/X Files  Enter Info  I USB  R Refresh" :
        devices ? "F/X Drives  Enter Open  R Refresh  Esc Local" :
                  "F/X Files  Enter Mark  I Import  A All  Esc Drives");
}
} // namespace screen
