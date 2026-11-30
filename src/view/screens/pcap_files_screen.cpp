// SPDX-License-Identifier: AGPL-3.0-only
#include "pcap_files_screen.h"
#include "asset_manager.h"
#include "bindings.h"
#include "theme.h"

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <string>

namespace screen {
namespace {
std::string size_label(std::uintmax_t bytes) {
    if (bytes >= 1048576) {
        std::ostringstream text;
        text << std::fixed << std::setprecision(1) << static_cast<double>(bytes) / 1048576.0 << " MiB";
        return text.str();
    }
    if (bytes >= 1024) return std::to_string(bytes / 1024) + " KiB";
    return std::to_string(bytes) + " B";
}
}

PcapFilesScreen::PcapFilesScreen(viewmodel::BaseViewModel& model, app::AssetManager& assets)
    : BaseScreen(model, assets) { init(); }

void PcapFilesScreen::build_content(lv_obj_t* content) {
    auto* small = assets().load_standard_font(10);
    auto* regular = assets().load_standard_font(11);
    title_ = lv_label_create(content);
    lv_obj_set_pos(title_, 8, 2);
    lv_obj_set_style_text_font(title_, regular ? regular : LV_FONT_DEFAULT, 0);
    count_ = lv_label_create(content);
    lv_obj_align(count_, LV_ALIGN_TOP_RIGHT, -8, 3);
    lv_obj_set_style_text_font(count_, small ? small : LV_FONT_DEFAULT, 0);
    message_ = lv_label_create(content);
    lv_obj_set_pos(message_, 9, 25);
    lv_obj_set_width(message_, 300);
    lv_label_set_long_mode(message_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(message_, regular ? regular : LV_FONT_DEFAULT, 0);
    upload_label_ = lv_label_create(content);
    lv_obj_set_pos(upload_label_, 9, 29);
    lv_obj_set_width(upload_label_, 300);
    lv_label_set_long_mode(upload_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(upload_label_, regular ? regular : LV_FONT_DEFAULT, 0);
    upload_bar_ = lv_bar_create(content);
    lv_obj_set_pos(upload_bar_, 9, 55);
    lv_obj_set_size(upload_bar_, 300, 10);
    lv_bar_set_range(upload_bar_, 0, 100);
    batch_label_ = lv_label_create(content);
    lv_obj_set_pos(batch_label_, 9, 81);
    lv_obj_set_width(batch_label_, 300);
    lv_label_set_long_mode(batch_label_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(batch_label_, regular ? regular : LV_FONT_DEFAULT, 0);
    batch_bar_ = lv_bar_create(content);
    lv_obj_set_pos(batch_bar_, 9, 107);
    lv_obj_set_size(batch_bar_, 300, 8);
    lv_bar_set_range(batch_bar_, 0, 100);
    for (auto* part : {upload_label_, upload_bar_, batch_label_, batch_bar_})
        lv_obj_add_flag(part, LV_OBJ_FLAG_HIDDEN);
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
        lv_obj_set_style_text_font(row.meta, small ? small : LV_FONT_DEFAULT, 0);
    }
    reactive::observe_obj(content,
        view_model().current_page() == model::AppPage::WardriveFiles ?
            view_model().wardrive_files_subject() : view_model().pcap_files_subject(),
        [](lv_observer_t* observer, lv_subject_t*) {
        static_cast<PcapFilesScreen*>(lv_observer_get_user_data(observer))->render();
    }, this);
}

void PcapFilesScreen::render() {
    const auto colors = view::palette(view_model().is_dark_mode());
    const bool wardrive = view_model().current_page() == model::AppPage::WardriveFiles;
    if (wardrive) {
        const auto& files = view_model().wardrive_files();
        const auto cursor = view_model().wardrive_cursor();
        const bool uploading = view_model().wardrive_uploading();
        const bool details = !uploading && view_model().wardrive_details() && cursor < files.size();
        const bool summary = !uploading && !details && !files.empty() && !view_model().wardrive_message().empty();
        lv_label_set_text(title_, uploading ? "Uploading logs" : details ? "Wardrive details" : "Wardrive logs");
        const auto count = std::to_string(files.size()) + " logs";
        lv_label_set_text(count_, count.c_str());
        lv_obj_set_style_text_color(title_, colors.text, 0);
        lv_obj_set_style_text_color(count_, colors.success, 0);
        lv_obj_set_pos(message_, 9, summary ? 102 : 25);
        lv_label_set_long_mode(message_, summary ? LV_LABEL_LONG_DOT : LV_LABEL_LONG_WRAP);
        if (details || files.empty() || summary) lv_obj_remove_flag(message_, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(message_, LV_OBJ_FLAG_HIDDEN);
        if (details) {
            const auto& item = files[cursor];
            const auto detail = view_model().screen_capture_name(item.name) + "\n" +
                size_label(item.bytes) + "  " + item.modified + "\n" +
                "WiGLE  " + item.wigle + "\nWDGWars  " +
                (item.wdg == "Queued" ? "Queued (unconfirmed)" : item.wdg) +
                "\n" + view_model().wardrive_message();
            lv_label_set_text(message_, detail.c_str());
        } else if (files.empty()) lv_label_set_text(message_, "No wardrive logs saved yet.");
        else lv_label_set_text(message_, view_model().wardrive_message().c_str());
        lv_obj_set_style_text_color(message_, colors.text_disabled, 0);
        for (auto* part : {upload_label_, upload_bar_, batch_label_, batch_bar_}) {
            if (uploading) lv_obj_remove_flag(part, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(part, LV_OBJ_FLAG_HIDDEN);
        }
        if (uploading) {
            const auto sent = view_model().wardrive_upload_percent();
            lv_label_set_text(upload_label_, view_model().wardrive_upload_label().c_str());
            lv_bar_set_value(upload_bar_, static_cast<int32_t>(sent), LV_ANIM_OFF);
            lv_obj_set_style_bg_color(upload_bar_, colors.surface, LV_PART_MAIN);
            lv_obj_set_style_bg_color(upload_bar_, sent == 100 ? colors.warning : colors.success, LV_PART_INDICATOR);
            const auto total = view_model().wardrive_upload_total();
            const auto done = view_model().wardrive_upload_current();
            const auto batch = total ? static_cast<unsigned>(std::min<std::size_t>(100, done * 100 / total)) : 0;
            const auto transfer = "Sent  " + std::to_string(sent) + "%";
            const auto summary = view_model().wardrive_upload_phase_label() + "  " +
                std::to_string(done) + "/" + std::to_string(total);
            lv_label_set_text(count_, transfer.c_str());
            lv_label_set_text(batch_label_, summary.c_str());
            lv_bar_set_value(batch_bar_, static_cast<int32_t>(batch), LV_ANIM_OFF);
            lv_obj_set_style_bg_color(batch_bar_, colors.surface, LV_PART_MAIN);
            lv_obj_set_style_bg_color(batch_bar_, colors.warning, LV_PART_INDICATOR);
        }
        const auto visible = rows_.size() - static_cast<std::size_t>(summary);
        if (cursor < first_) first_ = cursor;
        if (cursor >= first_ + visible) first_ = cursor + 1 - visible;
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            auto& row = rows_[i];
            const auto index = first_ + i;
            if (details || uploading || (summary && i == rows_.size() - 1) || index >= files.size()) {
                lv_obj_add_flag(row.box, LV_OBJ_FLAG_HIDDEN); continue;
            }
            lv_obj_remove_flag(row.box, LV_OBJ_FLAG_HIDDEN);
            const bool focus = index == cursor;
            lv_obj_set_style_bg_color(row.box, focus ? colors.button : colors.surface, 0);
            lv_obj_set_style_border_color(row.box, focus ? colors.success : colors.border, 0);
            const auto name = view_model().screen_capture_name(files[index].name);
            lv_label_set_text(row.name, name.c_str());
            const auto meta = files[index].modified + "  " + size_label(files[index].bytes) +
                "  W:" + (files[index].wigle == "Uploaded" ? "OK" : files[index].wigle == "Queued" ? "QUEUE" : files[index].wigle == "Failed" ? "ERR" : "-") +
                " D:" + (files[index].wdg == "Uploaded" ? "OK" : files[index].wdg == "Queued" ? "QUEUE" : files[index].wdg == "Failed" ? "ERR" : "-");
            lv_label_set_text(row.meta, meta.c_str());
            lv_obj_set_style_text_color(row.name, colors.text, 0);
            lv_obj_set_style_text_color(row.meta, focus ? colors.success : colors.text_disabled, 0);
        }
        set_key_guide(uploading ? "Esc Back  Upload continues" :
            details ? "U WiGLE  W WDG  B Both  A All  DEL Remove  Esc List" :
                      "F/X Move  Enter Info  U WiGLE  W WDG  B Both  A All");
        return;
    }
    for (auto* part : {upload_label_, upload_bar_, batch_label_, batch_bar_})
        lv_obj_add_flag(part, LV_OBJ_FLAG_HIDDEN);
    if (view_model().pcap_view() == viewmodel::BaseViewModel::PcapView::Devices) {
        const auto& devices = view_model().pcap_devices();
        const auto cursor = view_model().pcap_device_cursor();
        const bool busy = view_model().pcap_mounting() || view_model().pcap_exporting() ||
                          (view_model().pcap_discovering() && devices.empty());
        lv_label_set_text(title_, view_model().pcap_exporting() ? "Exporting captures" :
                                  view_model().pcap_mounting() ? "Mounting USB" :
                                  view_model().pcap_export_all() ? "Export all to USB" : "Export to USB");
        const auto count = view_model().pcap_exporting() ?
            std::to_string(view_model().pcap_export_completed()) + "/" +
                std::to_string(view_model().pcap_export_total()) + " files" :
            std::to_string(devices.size()) + " drives";
        lv_label_set_text(count_, count.c_str());
        lv_obj_set_style_text_color(title_, colors.text, 0);
        lv_obj_set_style_text_color(count_, colors.error, 0);
        if (view_model().pcap_exporting()) lv_obj_add_flag(message_, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(message_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(message_, 9, busy ? 28 : 101);
        lv_obj_set_width(message_, 300);
        lv_label_set_long_mode(message_, busy ? LV_LABEL_LONG_WRAP : LV_LABEL_LONG_DOT);
        const auto policy = view_model().pcap_export_conflict();
        const std::string choice = policy == platform::portal::PcapConflict::Skip ? "Skip" :
                                   policy == platform::portal::PcapConflict::Rename ? "Rename" : "Replace";
        const auto status = busy ? view_model().pcap_message() :
            "Existing: " + choice + "  |  " + view_model().pcap_message();
        lv_label_set_text(message_, status.c_str());
        lv_obj_set_style_text_color(message_, colors.text_disabled, 0);
        for (auto* part : {upload_label_, upload_bar_, batch_label_, batch_bar_}) {
            if (view_model().pcap_exporting()) lv_obj_remove_flag(part, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(part, LV_OBJ_FLAG_HIDDEN);
        }
        if (view_model().pcap_exporting()) {
            const auto bytes = view_model().pcap_export_bytes();
            const auto total_bytes = view_model().pcap_export_total_bytes();
            const auto completed = view_model().pcap_export_completed();
            const auto total = view_model().pcap_export_total();
            const auto current = "Copying  " + view_model().screen_capture_name(view_model().pcap_export_current_name());
            const auto copied = "Copied  " + size_label(bytes) + " / " + size_label(total_bytes);
            const auto skipped = "  Skipped  " + std::to_string(view_model().pcap_export_skipped());
            lv_label_set_text(upload_label_, current.c_str());
            lv_bar_set_value(upload_bar_, total_bytes ? static_cast<int32_t>(100.0L * bytes / total_bytes) : 0, LV_ANIM_OFF);
            lv_obj_set_style_bg_color(upload_bar_, colors.surface, LV_PART_MAIN);
            lv_obj_set_style_bg_color(upload_bar_, colors.error, LV_PART_INDICATOR);
            lv_label_set_text(batch_label_, (copied + skipped).c_str());
            lv_bar_set_value(batch_bar_, total ? static_cast<int32_t>(completed * 100 / total) : 0, LV_ANIM_OFF);
            lv_obj_set_style_bg_color(batch_bar_, colors.surface, LV_PART_MAIN);
            lv_obj_set_style_bg_color(batch_bar_, colors.warning, LV_PART_INDICATOR);
        }
        constexpr std::size_t visible = 3;
        if (cursor < first_) first_ = cursor;
        if (cursor >= first_ + visible) first_ = cursor + 1 - visible;
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            auto& row = rows_[i];
            const auto index = first_ + i;
            if (busy || i >= visible || index >= devices.size()) {
                lv_obj_add_flag(row.box, LV_OBJ_FLAG_HIDDEN); continue;
            }
            lv_obj_remove_flag(row.box, LV_OBJ_FLAG_HIDDEN);
            const bool focus = index == cursor;
            lv_obj_set_style_bg_color(row.box, focus ? colors.button : colors.surface, 0);
            lv_obj_set_style_border_color(row.box, focus ? colors.error : colors.border, 0);
            const auto name = devices[index].label.empty() ? devices[index].interface : devices[index].label;
            const auto state = devices[index].mount_path.empty() ? "Unmounted - Enter mounts" :
                               devices[index].read_only ? "Mounted read-only" : "Mounted - ready";
            lv_label_set_text(row.name, name.c_str());
            lv_label_set_text(row.meta, state);
            lv_obj_set_style_text_color(row.name, colors.text, 0);
            lv_obj_set_style_text_color(row.meta, focus ? colors.error : colors.text_disabled, 0);
        }
        set_key_guide(view_model().pcap_exporting() ? "Esc Cancel  USB/Marauder/pcap" :
                      view_model().pcap_mounting() || view_model().pcap_discovering() ? "Please wait" :
                      "F/X Drive  O Conflict  Enter Export  R Refresh  Esc Back");
        return;
    }
    const auto& files = view_model().pcap_files();
    lv_obj_set_pos(message_, 9, 25);
    lv_label_set_long_mode(message_, LV_LABEL_LONG_WRAP);
    const auto cursor = view_model().pcap_cursor();
    const bool details = view_model().pcap_details() && cursor < files.size();
    lv_label_set_text(title_, details ? "Capture details" : "Saved captures");
    const auto count = std::to_string(files.size()) + " files";
    lv_label_set_text(count_, count.c_str());
    lv_obj_set_style_text_color(title_, colors.text, 0);
    lv_obj_set_style_text_color(count_, colors.error, 0);
    if (details || files.empty()) lv_obj_remove_flag(message_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(message_, LV_OBJ_FLAG_HIDDEN);
    if (details) {
        const auto& item = files[cursor];
        const auto text = view_model().screen_capture_name(item.name) + "\n\nSize  " + size_label(item.bytes) +
            "\nSaved  " + item.modified + "\nFolder  ~/Documents/Marauder/pcap" +
            "\nUSB  /Marauder/pcap (choose conflict rule)";
        lv_label_set_text(message_, text.c_str());
    } else if (files.empty()) {
        lv_label_set_text(message_, "No PCAP captures saved yet.\nSelect a monitor adapter and press P to record.");
    } else {
        const auto message = view_model().screen_capture_name(view_model().pcap_message());
        lv_label_set_text(message_, message.c_str());
    }
    lv_obj_set_style_text_color(message_, colors.text_disabled, 0);
    if (cursor < first_) first_ = cursor;
    if (cursor >= first_ + rows_.size()) first_ = cursor + 1 - rows_.size();
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i];
        const auto index = first_ + i;
        if (details || index >= files.size()) { lv_obj_add_flag(row.box, LV_OBJ_FLAG_HIDDEN); continue; }
        lv_obj_remove_flag(row.box, LV_OBJ_FLAG_HIDDEN);
        const bool focus = index == cursor;
        lv_obj_set_style_bg_color(row.box, focus ? colors.button : colors.surface, 0);
        lv_obj_set_style_border_color(row.box, focus ? colors.error : colors.border, 0);
        const auto name = view_model().screen_capture_name(files[index].name);
        lv_label_set_text(row.name, name.c_str());
        const auto meta = files[index].modified + "    " + size_label(files[index].bytes);
        lv_label_set_text(row.meta, meta.c_str());
        lv_obj_set_style_text_color(row.name, colors.text, 0);
        lv_obj_set_style_text_color(row.meta, focus ? colors.error : colors.text_disabled, 0);
    }
    set_key_guide(details ? "E Export  A All  DEL Remove  Esc List" :
                            "F/X Files  E Export  A All  DEL Remove  P Rec");
}
} // namespace screen
