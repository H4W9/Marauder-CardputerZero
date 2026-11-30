// SPDX-License-Identifier: AGPL-3.0-only
#include "recon_sessions_screen.h"
#include "asset_manager.h"
#include "bindings.h"
#include "theme.h"
#include <algorithm>
#include <ctime>

namespace screen {
namespace {
std::string date_label(std::int64_t epoch) {
    const std::time_t value = static_cast<std::time_t>(epoch);
    std::tm time{};
#if defined(_WIN32)
    if (localtime_s(&time, &value) != 0) return "Unknown time";
#else
    if (!localtime_r(&value, &time)) return "Unknown time";
#endif
    char text[24]{};
    std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M", &time);
    return text;
}
std::string size_label(std::uintmax_t bytes) {
    if (bytes >= 1048576) return std::to_string(bytes / 1048576) + " MiB";
    if (bytes >= 1024) return std::to_string(bytes / 1024) + " KiB";
    return std::to_string(bytes) + " B";
}
}
ReconSessionsScreen::ReconSessionsScreen(viewmodel::BaseViewModel& model, app::AssetManager& assets)
    : BaseScreen(model, assets) { init(); }
void ReconSessionsScreen::build_content(lv_obj_t* content) {
    auto* regular = assets().load_standard_font(11);
    auto* small = assets().load_standard_font(10);
    title_ = lv_label_create(content);
    lv_obj_set_pos(title_, 8, 2);
    lv_obj_set_width(title_, 230);
    lv_label_set_long_mode(title_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(title_, regular ? regular : LV_FONT_DEFAULT, 0);
    count_ = lv_label_create(content);
    lv_obj_align(count_, LV_ALIGN_TOP_RIGHT, -8, 3);
    lv_obj_set_style_text_font(count_, small ? small : LV_FONT_DEFAULT, 0);
    message_ = lv_label_create(content);
    lv_obj_set_pos(message_, 9, 24);
    lv_obj_set_width(message_, 300);
    lv_label_set_long_mode(message_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(message_, regular ? regular : LV_FONT_DEFAULT, 0);
    progress_ = lv_bar_create(content);
    lv_obj_set_pos(progress_, 9, 68);
    lv_obj_set_size(progress_, 300, 10);
    lv_bar_set_range(progress_, 0, 100);
    lv_obj_add_flag(progress_, LV_OBJ_FLAG_HIDDEN);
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
    reactive::observe_obj(content, view_model().recon_subject(),
        [](lv_observer_t* observer, lv_subject_t*) {
            static_cast<ReconSessionsScreen*>(lv_observer_get_user_data(observer))->render();
        }, this);
}
void ReconSessionsScreen::render() {
    auto& vm = view_model();
    const auto colors = view::palette(vm.is_dark_mode());
    const auto view = vm.recon_view();
    if (view != last_view_) { first_ = 0; last_view_ = view; }
    const auto& session = vm.recon_session();
    const auto category = vm.recon_category();
    const auto cursor = vm.recon_cursor();
    const auto count = view == viewmodel::BaseViewModel::ReconView::Sessions ? vm.recon_files().size() :
                       view == viewmodel::BaseViewModel::ReconView::Categories ? 4u :
                       view == viewmodel::BaseViewModel::ReconView::Drives ? vm.recon_usb_devices().size() :
                       view == viewmodel::BaseViewModel::ReconView::UsbFiles ? vm.recon_usb_files().size() :
                       category == 0 ? session.access_points.size() :
                       category == 1 ? session.stations.size() :
                       category == 2 ? session.probes.size() : session.bluetooth.size();
    const bool info = view == viewmodel::BaseViewModel::ReconView::Information;
    const char* category_title[] = {"Access points", "Stations", "Probe requests", "Bluetooth"};
    lv_label_set_text(title_, view == viewmodel::BaseViewModel::ReconView::Sessions ? "Recon sessions" :
                              view == viewmodel::BaseViewModel::ReconView::Categories ? "Session contents" :
                              view == viewmodel::BaseViewModel::ReconView::Drives ? "Import from USB" :
                              view == viewmodel::BaseViewModel::ReconView::UsbFiles ? "USB PCAP files" :
                              info ? "Recorded device" : category_title[category]);
    const auto phase = vm.recon_import_phase();
    const auto percent = vm.recon_import_percent();
    const auto busy_label = phase == 1 ? "COPY " + std::to_string(percent) + "%" :
                            phase == 2 ? "READ " + std::to_string(percent) + "%" : "WORKING";
    lv_label_set_text(count_, vm.recon_busy() ? busy_label.c_str() :
                              info ? "OFFLINE" : (std::to_string(count) + " items").c_str());
    lv_obj_set_style_text_color(title_, colors.text, 0);
    lv_obj_set_style_text_color(count_, vm.recon_busy() ? colors.warning : colors.info, 0);
    if (vm.recon_busy() && phase) {
        lv_obj_remove_flag(progress_, LV_OBJ_FLAG_HIDDEN);
        lv_bar_set_value(progress_, percent, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(progress_, colors.surface, LV_PART_MAIN);
        lv_obj_set_style_bg_color(progress_, colors.info, LV_PART_INDICATOR);
    } else lv_obj_add_flag(progress_, LV_OBJ_FLAG_HIDDEN);
    if (info || view == viewmodel::BaseViewModel::ReconView::Categories ||
        vm.recon_busy() || count == 0 || !vm.recon_message().empty()) {
        lv_obj_remove_flag(message_, LV_OBJ_FLAG_HIDDEN);
    } else lv_obj_add_flag(message_, LV_OBJ_FLAG_HIDDEN);
    std::string detail = vm.recon_message();
    if (info && vm.recon_item_cursor() < count) {
        const auto index = vm.recon_item_cursor();
        if (category == 0) {
            const auto& ap = session.access_points[index];
            const auto clients = std::count_if(session.stations.begin(), session.stations.end(),
                [&](const auto& sta) { return sta.bssid == ap.bssid; });
            detail = vm.screen_name(ap.ssid) + "\n" + vm.screen_mac(ap.bssid) +
                     "\nVendor  " + (ap.vendor.empty() ? "Unknown" : ap.vendor) +
                     "\nCH " + std::to_string(ap.channel) + "  " +
                     (ap.has_rssi ? std::to_string(ap.rssi) + " dBm" : "RSSI unknown") +
                     "\n" + ap.security + "  " + std::to_string(ap.frames) + " frames" +
                     "\n" + std::to_string(clients) + " stations observed";
        } else if (category == 1) {
            const auto& sta = session.stations[index];
            detail = vm.screen_mac(sta.mac) +
                     "\nVendor  " + (sta.vendor.empty() ? "Unknown" : sta.vendor) +
                     "\nEvidence  " + platform::wireless::station_evidence_label(sta.evidence) +
                     "\nCH " + std::to_string(platform::wireless::channel_number(sta.frequency_mhz)) +
                     "  " + (sta.has_rssi ? std::to_string(sta.rssi) + " dBm" : "RSSI unknown") +
                     "\n" + std::to_string(sta.frames) + " frames" +
                     "\nAP seen  " + (sta.bssid.empty() ? "None" : vm.screen_mac(sta.bssid));
        } else if (category == 2) {
            const auto& probe = session.probes[index];
            detail = vm.screen_name(probe.ssid) +
                     "\nLast station  " + vm.screen_mac(probe.last_station) +
                     "\n" + std::to_string(probe.requests) + " requests" +
                     "\nCH " + std::to_string(platform::wireless::channel_number(probe.frequency_mhz));
        } else {
            const auto& ble = session.bluetooth[index];
            detail = vm.screen_name(ble.name.empty() ? "Unnamed device" : ble.name) +
                     "\n" + vm.screen_mac(ble.address) + "  " + ble.address_type +
                     "\n" + ble.type + "  " + ble.vendor +
                     "\n" + std::to_string(ble.rssi) + " dBm  " +
                     std::to_string(ble.sightings) + " sightings";
        }
        detail += "\nRecorded session; live actions unavailable";
    } else if (view == viewmodel::BaseViewModel::ReconView::Categories) {
        detail = date_label(session.created) + "  " + session.adapter + "\nCH ";
        for (auto channel : session.channels) detail += std::to_string(channel) + " ";
        if (!session.evidence_file.empty()) detail += "  PCAP saved";
    } else if (count == 0 && !vm.recon_busy()) {
        detail = view == viewmodel::BaseViewModel::ReconView::Sessions ?
                 "No saved sessions. Press V in discovery or I to import USB PCAP." :
                 view == viewmodel::BaseViewModel::ReconView::Drives ? "Insert a USB drive, then press R." :
                 view == viewmodel::BaseViewModel::ReconView::UsbFiles ? "No PCAP in USB root or Marauder/pcap." :
                 "No devices in this category.";
    }
    if (view == viewmodel::BaseViewModel::ReconView::Categories) lv_obj_set_pos(message_, 9, 100);
    else lv_obj_set_pos(message_, 9, 24);
    lv_label_set_text(message_, detail.c_str());
    lv_obj_set_style_text_color(message_, colors.text_disabled, 0);
    const std::size_t visible = view == viewmodel::BaseViewModel::ReconView::Categories ? 3 : rows_.size();
    if (cursor < first_) first_ = cursor;
    if (cursor >= first_ + visible) first_ = cursor + 1 - visible;
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i];
        const auto index = first_ + i;
        if (info || vm.recon_busy() || i >= visible || index >= count) {
            lv_obj_add_flag(row.box, LV_OBJ_FLAG_HIDDEN); continue;
        }
        lv_obj_remove_flag(row.box, LV_OBJ_FLAG_HIDDEN);
        const bool focus = index == cursor;
        lv_obj_set_style_bg_color(row.box, focus ? colors.button : colors.surface, 0);
        lv_obj_set_style_border_color(row.box, focus ? colors.info : colors.border, 0);
        std::string name, meta;
        if (view == viewmodel::BaseViewModel::ReconView::Sessions) {
            const auto& file = vm.recon_files()[index];
            name = date_label(file.created) + "  " + file.source;
            meta = file.adapter + "  AP " + std::to_string(file.counts[0]) +
                   " STA " + std::to_string(file.counts[1]) +
                   " BT " + std::to_string(file.counts[3]);
        } else if (view == viewmodel::BaseViewModel::ReconView::Categories) {
            name = category_title[index];
            const auto counts = std::array<std::size_t, 4>{session.access_points.size(),
                session.stations.size(), session.probes.size(), session.bluetooth.size()};
            meta = std::to_string(counts[index]) + " devices";
        } else if (view == viewmodel::BaseViewModel::ReconView::Drives) {
            const auto& drive = vm.recon_usb_devices()[index];
            name = drive.label.empty() ? drive.interface : drive.label;
            meta = drive.mount_path.empty() ? "Enter to mount and browse" : "Enter to browse PCAPs";
        } else if (view == viewmodel::BaseViewModel::ReconView::UsbFiles) {
            const auto& file = vm.recon_usb_files()[index];
            name = file.relative_path;
            meta = size_label(file.bytes) + "  Radiotap or raw 802.11";
        } else if (category == 0) {
            const auto& ap = session.access_points[index];
            name = vm.screen_name(ap.ssid);
            meta = vm.screen_mac(ap.bssid) + "  CH " + std::to_string(ap.channel);
        } else if (category == 1) {
            const auto& sta = session.stations[index];
            name = vm.screen_mac(sta.mac);
            meta = platform::wireless::station_evidence_label(sta.evidence);
            if (!sta.bssid.empty()) meta += "  AP seen";
        } else if (category == 2) {
            const auto& probe = session.probes[index];
            name = vm.screen_name(probe.ssid);
            meta = std::to_string(probe.requests) + " requests  " + vm.screen_mac(probe.last_station);
        } else {
            const auto& ble = session.bluetooth[index];
            name = vm.screen_name(ble.name.empty() ? ble.type : ble.name);
            meta = vm.screen_mac(ble.address) + "  " + ble.type;
        }
        lv_label_set_text(row.name, name.c_str());
        lv_label_set_text(row.meta, meta.c_str());
        lv_obj_set_style_text_color(row.name, colors.text, 0);
        lv_obj_set_style_text_color(row.meta, focus ? colors.info : colors.text_disabled, 0);
    }
    set_key_guide(vm.recon_busy() ? (phase ? "Esc Cancel import" : "Please wait") :
                  view == viewmodel::BaseViewModel::ReconView::Sessions ?
                  "F/X Sessions  Enter Open  I USB PCAP  R Refresh" :
                  view == viewmodel::BaseViewModel::ReconView::Drives ?
                  "F/X Drives  Enter Browse  R Refresh  Esc Back" :
                  info ? "Esc List  Offline evidence" :
                  "F/X Browse  Enter Open  Esc Back");
}
} // namespace screen
