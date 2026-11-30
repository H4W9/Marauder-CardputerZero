// SPDX-License-Identifier: AGPL-3.0-only
#include "wifi_scan_screen.h"
#include "asset_manager.h"
#include "bindings.h"
#include "theme.h"
#include "channel_survey.h"
#include <algorithm>

namespace screen {
namespace {
lv_color_t frame_color(platform::wireless::FrameKind kind) {
    using K = platform::wireless::FrameKind;
    switch (kind) {
        case K::Beacon: return lv_color_hex(0x97BA8D);
        case K::Probe: return lv_color_hex(0x8FBFC9);
        case K::Deauth: return lv_color_hex(0xC68B92);
        case K::Eapol: return lv_color_hex(0xC6A0CB);
        case K::RemoteId: return lv_color_hex(0xD1A8BE);
        case K::Pineapple: return lv_color_hex(0xD1BA8D);
        case K::Sae: return lv_color_hex(0xD4B58E);
        case K::Data: return lv_color_hex(0x91A9CC);
        case K::Association: return lv_color_hex(0xAEC39C);
        case K::Authentication: return lv_color_hex(0xC2AB90);
        case K::Action: return lv_color_hex(0xAAB2C5);
        case K::Control: return lv_color_hex(0x9CAEB7);
        default: return lv_color_hex(0xA1A2A8);
    }
}
}
WifiScanScreen::WifiScanScreen(viewmodel::BaseViewModel& vm, app::AssetManager& assets)
    : BaseScreen(vm, assets) { init(); }

void WifiScanScreen::build_content(lv_obj_t* content) {
    auto label = [&](lv_obj_t* parent, int x, int y, int width, int size) {
        auto* obj = lv_label_create(parent);
        lv_obj_set_pos(obj, x, y);
        lv_obj_set_width(obj, width);
        auto* font = assets().load_standard_font(size);
        lv_obj_set_style_text_font(obj, font ? font : LV_FONT_DEFAULT, 0);
        lv_label_set_text(obj, "");
        lv_label_set_long_mode(obj, LV_LABEL_LONG_CLIP);
        return obj;
    };
    title_ = label(content, 8, 1, 158, 14);
    channel_ = label(content, 124, 3, 46, 11);
    builder_ = label(content, 171, 3, 38, 11);
    count_ = label(content, 210, 3, 102, 11);
    lv_obj_set_style_text_align(count_, LV_TEXT_ALIGN_RIGHT, 0);
    message_ = label(content, 9, 23, 303, 12);
    lv_label_set_long_mode(message_, LV_LABEL_LONG_WRAP);
    for (size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i];
        row.box = lv_obj_create(content);
        lv_obj_remove_style_all(row.box);
        lv_obj_set_pos(row.box, 5, 21 + i * 25);
        lv_obj_set_size(row.box, 310, 23);
        lv_obj_clear_flag(row.box, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_radius(row.box, 4, 0);
        lv_obj_set_style_bg_opa(row.box, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(row.box, 1, 0);
        row.name = label(row.box, 7, 3, 186, 12);
        lv_label_set_long_mode(row.name, LV_LABEL_LONG_DOT);
        row.metric = label(row.box, 194, 4, 108, 10);
        lv_obj_set_style_text_align(row.metric, LV_TEXT_ALIGN_RIGHT, 0);
        row.detail = label(row.box, 7, 13, 296, 9);
        lv_obj_add_flag(row.detail, LV_OBJ_FLAG_HIDDEN);
    }
    fox_panel_ = std::make_unique<view::widgets::FoxHuntPanel>(content, assets());
    reactive::observe_obj(content, view_model().inventory_subject(), [](lv_observer_t* o, lv_subject_t*) {
        static_cast<WifiScanScreen*>(lv_observer_get_user_data(o))->render();
    }, this);
}

void WifiScanScreen::render() {
    auto& vm = view_model();
    const auto& items = vm.wifi_items();
    const auto cursor = vm.wifi_cursor();
    const int mode = vm.wifi_view();
    const auto& pineapples = vm.pineapple_items();
    const auto pine_cursor = vm.pineapple_cursor();
    const bool pine_list = mode == 11;
    const bool pine_ops = mode == 12;
    const bool pine_info = mode == 13;
    const bool pine_fox = mode == 14;
    const bool pine_feed = mode == 15;
    const bool deauth_ap = mode == 16;
    const bool deauth_targets = mode == 17;
    const bool deauth_confirm = mode == 18;
    const bool csa_targets = mode == 19;
    const bool csa_confirm = mode == 20;
    const bool probe_list = mode == 21;
    const auto visible_aps = mode == 0 ? vm.wifi_visible_indices() : std::vector<std::size_t>{};
    const bool details = (mode == 1 || mode == 3) && cursor < items.size();
    const auto* clients = cursor < items.size() ? &items[cursor].clients : nullptr;
    const auto& deauth_stations = vm.deauth_stations();
    const auto& probe_requests = vm.probe_requests();
    const auto& stations = vm.stations();
    const auto* global_station = vm.station_cursor() < stations.size() ? &stations[vm.station_cursor()] : nullptr;
    const bool station_ops = mode == 22;
    const bool station_info = mode == 23;
    const bool client_list = mode == 2 && clients;
    const bool operations = mode == 4 || mode == 5 || pine_ops || station_ops;
    const bool fox = mode == 10 || pine_fox;
    const bool raw_feed = mode == 7;
    const bool feed = mode == 6 || raw_feed || pine_feed;
    const bool station_list = mode == 8;
    const bool filter_list = mode == 9;
    const auto selected = mode == 0 ? vm.wifi_visible_cursor(visible_aps) :
        pine_list ? pine_cursor : pine_ops ? vm.pineapple_action_cursor() :
        probe_list ? vm.probe_request_cursor() : csa_targets ? vm.csa_cursor() : deauth_targets ? vm.deauth_target_cursor() : filter_list ? vm.raw_filter_cursor() : station_list ? vm.station_cursor() :
        operations ? vm.wifi_operation_cursor() : client_list || mode == 3 ? vm.wifi_client_cursor() : cursor;
    const auto total = probe_list ? probe_requests.size() : pine_list ? pineapples.size() : pine_ops ? size_t{4} :
        csa_targets ? items.size() + 2 : deauth_targets ? deauth_stations.size() + 3 :
        operations ? (station_ops ? size_t{3} : mode == 4 ? size_t{7} : size_t{5}) :
        filter_list ? static_cast<size_t>(platform::wireless::FrameKind::Count) + 1 :
        station_list ? stations.size() :
        (client_list || mode == 3) && clients ? clients->size() : mode == 0 ? visible_aps.size() : items.size();
    const auto colors = view::palette(vm.is_dark_mode());
    auto accent = colors.success;
    lv_label_set_text(title_, fox ? "Fox hunt" : pine_list ? "Pineapples" : pine_ops ? "Device actions" :
                      pine_info ? "Candidate info" : pine_feed ? "Device traffic" :
                      probe_list ? "Probe requests" :
                      csa_targets ? "Channel switch" :
                      csa_confirm ? (vm.csa_sent() ? "CSA result" : "Confirm CSA") :
                      deauth_ap ? "Choose AP" : deauth_targets ? "Deauth targets" :
                      deauth_confirm ? (vm.deauth_sent() ? "Deauth result" : "Confirm deauth") : raw_feed ? "Raw frames" : filter_list ? "Frame filters" : station_list ? "Stations" :
                      station_ops ? "Station actions" : station_info ? "Station info" :
                      feed ? (vm.wifi_feed_station() ? "Station traffic" : "AP traffic") :
                      mode == 5 ? "Station operations" : mode == 4 ? "AP operations" :
                      mode == 3 ? "Client info" : client_list ? "Observed clients" :
                      details ? vm.wifi_info_tab() == 1 ? "AP authentication" :
                                vm.wifi_info_tab() == 2 ? "AP encryption" : "Access point info" :
                      "Access points");
    lv_obj_set_style_text_color(title_, colors.text, 0);
    const bool show_channel = mode == 0 || raw_feed || station_list || station_ops || station_info ||
        filter_list || fox || pine_list || pine_feed || deauth_ap;
    lv_obj_set_width(title_, show_channel ? 112 : 158);
    lv_label_set_text(channel_, show_channel ?
        (vm.wifi_tuned_frequency() ? ("CH " + std::to_string(platform::wireless::channel_number(vm.wifi_tuned_frequency()))).c_str() : "CH --") : "");
    lv_obj_set_style_text_color(channel_, colors.info, 0);
    lv_label_set_text(builder_, vm.scanning() && !fox && !vm.pineapple_session() ?
        (vm.list_builder_active() ? "BUILD" : "B OFF") : "");
    lv_obj_set_style_text_color(builder_, vm.list_builder_active() ? colors.success : colors.text_disabled, 0);
    const auto count = fox ? std::to_string(vm.fox_hunt().frames()) + " frames" :
        csa_confirm ? (vm.csa_sent() ? "RESULT" : "CONFIRM") :
        deauth_confirm ? (vm.deauth_sent() ? "RESULT" : "CONFIRM") : raw_feed ? std::to_string(vm.raw_displayed_count()) + "/" +
                                    std::to_string(vm.raw_feed_count()) :
        (mode == 6 || pine_feed) ? std::to_string(vm.wifi_feed_count()) + " frames" :
        !vm.wifi_error().empty() ? "Needs attention" :
        ((mode == 0 && items.empty()) || (pine_list && pineapples.empty())) ? "Listening" : total == 0 ? "0 seen" :
        std::to_string(selected + 1) + " / " + std::to_string(total);
    lv_label_set_text(count_, count.c_str());
    lv_obj_set_style_text_color(count_, accent, 0);
    fox_panel_->show(fox);
    if (fox) {
        for (auto& row : rows_) lv_obj_add_flag(row.box, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(message_, LV_OBJ_FLAG_HIDDEN);
        const auto signal_color = vm.fox_target() == viewmodel::BaseViewModel::FoxTarget::Station ? colors.info :
            vm.fox_target() == viewmodel::BaseViewModel::FoxTarget::Pineapple ? frame_color(platform::wireless::FrameKind::Pineapple) : colors.success;
        fox_panel_->render(vm.fox_hunt(), vm.fox_label() == "Remote ID aircraft" ? vm.fox_label() :
                           vm.screen_identifier(vm.fox_label()), vm.fox_vendor(), signal_color,
                           vm.is_dark_mode(), vm.wifi_tuned_frequency() == vm.fox_hunt().frequency_mhz(),
                           vm.censor_enabled());
        set_key_guide("Esc Operations  P PCAP");
        return;
    }
    lv_obj_remove_flag(message_, LV_OBJ_FLAG_HIDDEN);
    if (mode != last_mode_) { first_ = 0; last_mode_ = mode; }
    if (!feed) {
        if (selected < first_) first_ = selected;
        if (selected >= first_ + rows_.size()) first_ = selected + 1 - rows_.size();
        first_ = std::min(first_, total > rows_.size() ? total - rows_.size() : size_t{0});
    }
    const auto& frames = raw_feed ? vm.raw_feed_frames() : vm.wifi_feed_frames();
    const auto offset = raw_feed ? vm.raw_feed_offset() : vm.wifi_feed_offset();
    const auto feed_end = frames.size() > offset ? frames.size() - offset : size_t{0};
    const auto feed_start = feed_end > rows_.size() ? feed_end - rows_.size() : size_t{0};
    for (size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i];
        const auto index = feed ? feed_start + i : first_ + i;
        if (details || station_info || pine_info || deauth_confirm || csa_confirm || (feed ? index >= feed_end : index >= total)) { lv_obj_add_flag(row.box, LV_OBJ_FLAG_HIDDEN); continue; }
        const auto item_index = mode == 0 ? visible_aps[index] : index;
        lv_obj_remove_flag(row.box, LV_OBJ_FLAG_HIDDEN);
        const bool compact = mode == 0 || feed || operations || station_list || deauth_targets || csa_targets || probe_list;
        lv_obj_set_y(row.box, (compact ? 36 : 21) + static_cast<int>(i) * (compact ? 21 : 25));
        lv_obj_set_height(row.box, compact ? 20 : 23);
        lv_obj_set_style_bg_color(row.box, !feed && index == selected ? colors.button : colors.surface, 0);
        const auto kind = filter_list && index ? static_cast<platform::wireless::FrameKind>(index - 1) :
            feed ? frames[index].kind : platform::wireless::FrameKind::Other;
        lv_obj_set_style_border_color(row.box, (feed || (filter_list && index)) ? frame_color(kind) :
                                             index == selected ? accent : colors.border, 0);
        if (feed) {
            const auto& frame = frames[index];
            lv_obj_remove_flag(row.detail, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_y(row.name, 0);
            lv_obj_set_y(row.metric, 1);
            lv_obj_set_y(row.detail, 11);
            lv_label_set_text(row.name, frame.type.c_str());
            const auto signal = frame.has_rssi ? std::to_string(frame.rssi) + " dBm" : "";
            lv_label_set_text(row.metric, signal.c_str());
            const auto display_address = [&](const std::string& mac) -> std::string {
                if (mac.empty()) return "?";
                if (pine_feed && pine_cursor < pineapples.size() && mac == pineapples[pine_cursor].mac &&
                    !pineapples[pine_cursor].ssid.empty() && pineapples[pine_cursor].ssid != "[hidden/unknown]")
                    return pineapples[pine_cursor].ssid;
                if (!raw_feed && !pine_feed && cursor < items.size() && mac == items[cursor].bssid &&
                    !items[cursor].ssid.empty() && items[cursor].ssid != "[hidden/unknown]")
                    return items[cursor].ssid;
                return mac;
            };
            const std::string route = vm.screen_identifier(display_address(frame.sender)) + " > " +
                vm.screen_identifier(display_address(frame.receiver));
            lv_label_set_text(row.detail, route.c_str());
            lv_obj_set_style_text_color(row.detail, colors.text_disabled, 0);
            lv_obj_set_style_text_color(row.name, frame_color(frame.kind), 0);
            lv_obj_set_style_text_color(row.metric, colors.text_disabled, 0);
            continue;
        }
        lv_obj_add_flag(row.detail, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_y(row.name, 3);
        lv_obj_set_y(row.metric, 4);
        const bool record = !station_ops && operations && index == (mode == 4 ? 5u : pine_ops ? 3u : 3u);
        const bool hunt_action = operations && index == (station_ops || pine_ops ? 2u : mode == 4 ? 6u : 4u);
        const auto scope = mode == 4 || pine_ops ? platform::pcap::Scope::AccessPoint : platform::pcap::Scope::Station;
        const std::string target = pine_ops && pine_cursor < pineapples.size() ? pineapples[pine_cursor].mac :
            mode == 4 ? items[cursor].bssid :
            clients && vm.wifi_client_cursor() < clients->size() ? (*clients)[vm.wifi_client_cursor()].mac : "";
        const bool recording_target = record && vm.pcap_recording_target(scope, target);
        const auto station = station_list ? stations[index] : platform::wireless::StationRecord{};
        if (station_list) {
            lv_obj_remove_flag(row.detail, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_y(row.name, 0);
            lv_obj_set_y(row.metric, 1);
            lv_obj_set_y(row.detail, 12);
            std::string relation = platform::wireless::station_evidence_label(station.evidence);
            if (!station.bssid.empty()) {
                const auto ap = std::find_if(items.begin(), items.end(), [&](const auto& item) {
                    return item.bssid == station.bssid;
                });
                relation += "  AP " + vm.screen_name(ap != items.end() ? ap->ssid : station.bssid);
            } else relation += "  No AP observed";
            lv_label_set_text(row.detail, relation.c_str());
            lv_obj_set_style_text_color(row.detail, colors.text_disabled, 0);
        }
        std::string csa_identity;
        if (csa_targets && index >= 2) {
            auto mac = vm.screen_mac(items[index - 2].bssid);
            if (mac.size() > 8) mac = mac.substr(mac.size() - 8);
            csa_identity = mac + "  " + vm.screen_name(items[index - 2].ssid);
        }
        const auto& probe_request = probe_list ? probe_requests[index] : platform::wireless::ProbeRequestRecord{};
        const std::string name = probe_list ? vm.screen_name(probe_request.ssid) : pine_list ? (pineapples[index].ssid == "[hidden/unknown]" ?
            vm.screen_mac(pineapples[index].mac) : vm.screen_name(pineapples[index].ssid)) :
            pine_ops ? (index == 0 ? "Information" : index == 1 ? "Traffic filter" :
                         index == 2 ? "Fox hunt" : recording_target ? "Stop device recording" : "Record this device") :
            csa_targets ? (index == 0 ? "Use selected APs" : index == 1 ? "All observed APs" :
                         csa_identity) :
            deauth_targets ? (index < deauth_stations.size() ? vm.screen_mac(deauth_stations[index]) :
                         index == deauth_stations.size() ? "Use selected stations" :
                         index == deauth_stations.size() + 1 ? "All observed stations" : "Broadcast") :
            filter_list ? (index ? platform::wireless::frame_kind_label(kind) : "All frames") :
            station_list ? vm.screen_mac(station.mac) : station_ops ?
            (index == 0 ? "Information" : index == 1 ? "Traffic filter" : "Fox hunt") : operations ?
            (hunt_action ? "Fox hunt" : record ? recording_target ? (mode == 4 ? "Stop AP recording" : "Stop station recording") :
                                       (mode == 4 ? "Record this AP" : "Record this station") :
             mode == 4 ? (index == 0 ? "Information" : index == 1 ? "Observed clients" :
                          index == 2 ? "Traffic filter" : index == 3 ? "Deauthenticate" :
                          "Channel switch") :
                         (index == 0 ? "Information" : index == 1 ? "Traffic filter" : "Deauthenticate")) :
            client_list ? vm.screen_mac((*clients)[index].mac) : vm.screen_name(items[item_index].ssid);
        lv_label_set_text(row.name, name.c_str());
        lv_obj_set_style_text_color(row.name, pine_list ? frame_color(platform::wireless::FrameKind::Pineapple) :
            filter_list && index ? frame_color(kind) : colors.text, 0);
        const auto metric = probe_list ? std::to_string(probe_request.requests) + " REQ" : pine_list ? ("CH " + std::to_string(platform::wireless::channel_number(pineapples[index].frequency_mhz)) + "  " +
            (pineapples[index].has_rssi ? std::to_string(pineapples[index].rssi) + "dBm" : "RSSI ?")) :
            pine_ops ? (index == 2 ? "SIGNAL" : index == 3 ? recording_target ? "REC" : vm.pcap_active() ? "BUSY" : "START" :
                        index == 1 ? "LIVE" : "VIEW") :
            csa_targets ? (index == 0 ? std::to_string(vm.csa_selected_count()) + " SEL" :
                        index == 1 ? std::to_string(items.size()) + " AP" :
                        (index - 2 < vm.csa_selected().size() && vm.csa_selected()[index - 2] ? "ON" :
                         "CH " + std::to_string(items[index - 2].channel))) :
            deauth_targets ? (index < deauth_stations.size() ?
                        (index < vm.deauth_selected().size() && vm.deauth_selected()[index] ? "ON" : "OFF") :
                        index == deauth_stations.size() ? std::to_string(vm.deauth_selected_count()) + " SEL" :
                        index == deauth_stations.size() + 1 ? std::to_string(deauth_stations.size()) + " STA" : "ALL") :
            filter_list ? (index ? (vm.raw_filter_mask() & platform::wireless::frame_kind_bit(kind) ? "ON" : "OFF") :
                                              (vm.raw_filter_mask() ? "OFF" : "ON")) :
            station_list ? std::to_string(station.frames) + " fr  " +
                (station.has_rssi ? std::to_string(station.rssi) + "dBm" : "RSSI ?") :
            station_ops ? (index == 2 ? "SIGNAL" : index == 1 ? "LIVE" : "VIEW") :
            operations ? (hunt_action ? "SIGNAL" : record ? recording_target ? "REC" : vm.pcap_active() ? "BUSY" : "START" :
                                           name == "Traffic filter" ? "LIVE" :
                                           (name == "Deauthenticate" || name == "Channel switch") ? "SELECT" : "VIEW") : client_list ?
            std::to_string((*clients)[index].frames) + " fr  " +
                ((*clients)[index].has_rssi ? std::to_string((*clients)[index].rssi) + "dBm" : "RSSI ?") :
            "CH " + std::to_string(items[item_index].channel) + "  " +
                (items[item_index].has_rssi ? std::to_string(items[item_index].rssi) + "dBm" : "RSSI ?");
        lv_label_set_text(row.metric, metric.c_str());
        lv_obj_set_style_text_color(row.metric, recording_target ? colors.error : index == selected ? accent : colors.text_disabled, 0);
    }
    std::string message;
    if (csa_confirm && !vm.csa_plan().targets.empty()) {
        const auto target_index = std::min(vm.csa_cursor(), vm.csa_plan().targets.size() - 1);
        const auto& first = vm.csa_plan().targets[target_index];
        message = "Target " + std::to_string(target_index + 1) + "/" +
                std::to_string(vm.csa_plan().targets.size()) + "  •  3 rounds" +
            "\n" + vm.screen_name(first.ssid.empty() ? "[hidden]" : first.ssid) + "  " +
                vm.screen_mac(first.bssid) +
            "\nCH " + std::to_string(first.channel) + " > " + std::to_string(first.target_channel) +
                "  •  2 beacons/round" +
            "\nCSA mode 1  •  count 255" +
            "\n" + vm.csa_message();
    } else if (csa_targets) {
        message = !vm.wifi_error().empty() ? vm.wifi_error() : items.empty() ?
            "Listening for access points..." : vm.csa_message();
    } else if (deauth_confirm && cursor < items.size()) {
        const auto& ap = items[cursor];
        const auto scope = vm.deauth_scope() == platform::wireless::DeauthScope::Broadcast ? "Broadcast" :
            vm.deauth_scope() == platform::wireless::DeauthScope::AllStations ? "All observed" :
            vm.deauth_plan().targets.size() == 1 ? vm.screen_mac(vm.deauth_plan().targets.front()) :
            std::to_string(vm.deauth_plan().targets.size()) + " selected";
        message = vm.screen_name(ap.ssid) + "  CH " + std::to_string(ap.channel) +
            "\nScope  " + scope + "  •  3 rounds" +
            "\nPMF  " + (ap.security_info.pmf.empty() ? "Unknown" : ap.security_info.pmf) +
            "\n" + vm.deauth_message();
    } else if (deauth_targets && cursor < items.size()) {
        message = "Toggle stations or choose a scope";
    } else if (deauth_ap) {
        message = !vm.wifi_error().empty() ? vm.wifi_error() : items.empty() ?
            "Listening for access points..." : "";
    } else if (pine_info && pine_cursor < pineapples.size()) {
        const auto& item = pineapples[pine_cursor];
        message = vm.screen_name(item.ssid) + "\n" + vm.screen_mac(item.mac) + "\n" + item.vendor.substr(0, 40) +
            "\n" + item.evidence + "  |  " + item.security +
            "\nCH " + std::to_string(platform::wireless::channel_number(item.frequency_mhz)) +
            "  " + (item.has_rssi ? std::to_string(item.rssi) + " dBm" : "RSSI unknown") +
            "  " + std::to_string(item.beacons) + " beacons\nCandidate only; identity can be spoofed";
    } else if (pine_ops && pine_cursor < pineapples.size()) {
        const auto& item = pineapples[pine_cursor];
        message = !vm.wifi_error().empty() ? vm.wifi_error() : vm.screen_name(item.ssid) + "  CH " +
            std::to_string(platform::wireless::channel_number(item.frequency_mhz)) + "  " + item.evidence;
    } else if (pine_feed && pine_cursor < pineapples.size()) {
        const auto& item = pineapples[pine_cursor];
        message = "CH " + std::to_string(platform::wireless::channel_number(item.frequency_mhz)) + "  " + vm.screen_name(item.ssid) +
            (vm.wifi_tuned_frequency() == static_cast<unsigned>(item.frequency_mhz) ?
             vm.wifi_feed_offset() ? "  HISTORY" : "  LIVE" : "  TUNING");
        if (!vm.wifi_error().empty()) message = vm.wifi_error();
        else if (frames.empty()) message += "  Waiting for frames";
    } else if (pine_list) {
        message = !vm.wifi_error().empty() ? vm.wifi_error() : pineapples.empty() ?
            "Listening for candidate beacons..." : "Fingerprint candidates; confirm before use";
    } else if (raw_feed) {
        const auto channel = platform::wireless::channel_number(static_cast<int>(vm.wifi_tuned_frequency()));
        message = "CH " + std::to_string(channel) + (vm.raw_auto_hop() ? "   AUTO   " : "   MANUAL   ") +
            (vm.raw_filter_mask() ? "FILTERED" : "ALL TYPES") +
            (vm.raw_feed_offset() ? "   HISTORY" : "   LIVE");
        if (!vm.wifi_error().empty()) message = vm.wifi_error();
        else if (frames.empty()) message = "CH " + std::to_string(channel) +
            (vm.raw_auto_hop() ? "   AUTO" : "   MANUAL") + "   Waiting for frames";
    } else if (feed && (vm.station_global_action() ? global_station != nullptr : cursor < items.size())) {
        const auto frequency = vm.station_global_action() ? vm.wifi_feed_frequency() : items[cursor].frequency_mhz;
        const auto channel = platform::wireless::channel_number(frequency);
        message = "CH " + std::to_string(channel) + "   " + vm.screen_mac(vm.wifi_feed_target()) +
            (vm.wifi_tuned_frequency() == static_cast<unsigned>(frequency) ?
                (vm.wifi_feed_offset() ? "   HISTORY" : "   LIVE") : "   TUNING");
        if (!vm.wifi_error().empty()) message = vm.wifi_error();
        if (frames.empty() && vm.wifi_error().empty()) message = "CH " + std::to_string(channel) + "   Waiting for frames";
    } else if (station_ops && global_station) {
        message = !vm.wifi_error().empty() ? vm.wifi_error() :
            vm.screen_mac(global_station->mac) + "  CH " +
            std::to_string(platform::wireless::channel_number(global_station->frequency_mhz));
    } else if (station_info && global_station) {
        message = vm.screen_mac(global_station->mac) + "\nVendor  " + global_station->vendor.substr(0, 36) +
            "\nEvidence  " + platform::wireless::station_evidence_label(global_station->evidence) +
            "\nCH " + std::to_string(platform::wireless::channel_number(global_station->frequency_mhz)) +
            "  RSSI " + (global_station->has_rssi ? std::to_string(global_station->rssi) + " dBm" : "not observed") +
            "\nFrames  " + std::to_string(global_station->frames);
        if (!global_station->bssid.empty()) {
            const auto ap = std::find_if(items.begin(), items.end(), [&](const auto& item) {
                return item.bssid == global_station->bssid;
            });
            message += "\nAP seen  " + vm.screen_name(ap != items.end() ? ap->ssid : global_station->bssid);
        } else message += "\nNo AP observed";
    } else if (operations && cursor < items.size()) {
        message = !vm.wifi_error().empty() ? vm.wifi_error() : mode == 4 ? vm.screen_name(items[cursor].ssid) + "   CH " + std::to_string(items[cursor].channel) :
            clients && vm.wifi_client_cursor() < clients->size() ? vm.screen_mac((*clients)[vm.wifi_client_cursor()].mac) : "";
    } else if (mode == 3 && clients && vm.wifi_client_cursor() < clients->size()) {
        const auto& client = (*clients)[vm.wifi_client_cursor()];
        message = vm.screen_mac(client.mac) + "\n" + client.vendor.substr(0, 40) +
            "\nRSSI  " + (client.has_rssi ? std::to_string(client.rssi) + " dBm" : "Not observed uplink") +
            "\nFrames  " + std::to_string(client.frames) +
            "\nAP  " + vm.screen_name(items[cursor].ssid);
    } else if (mode == 1 && cursor < items.size()) {
        const auto& item = items[cursor];
        const auto& security = item.security_info;
        if (vm.wifi_info_tab() == 1) {
            message = vm.screen_name(item.ssid) + "\n" + (security.summary.empty() ? "Security unknown" : security.summary) +
                "\nAKM  " + (security.akm.empty() ? "Unknown" : security.akm) +
                "\nPMF  " + (security.pmf.empty() ? "Unknown" : security.pmf) +
                "\nRSNXE  " + (security.rsnxe.empty() ? "Unknown" : security.rsnxe);
            if (!security.note.empty()) message += "\nNote  " + security.note;
        } else if (vm.wifi_info_tab() == 2) {
            message = vm.screen_name(item.ssid) + "\nPairwise  " + (security.pairwise.empty() ? "Unknown" : security.pairwise) +
                "\nGroup  " + (security.group.empty() ? "Unknown" : security.group) +
                "\nMgmt  " + (security.group_management.empty() ? "Unknown" : security.group_management);
            if (!security.legacy_wpa.empty()) message += "\nLegacy  " + security.legacy_wpa;
        } else {
            message = vm.screen_name(item.ssid) + "\n" + vm.screen_mac(item.bssid);
            message += "\nVendor  " + item.vendor.substr(0, 40);
            message += "\nCH " + std::to_string(item.channel) + "    " +
                (item.has_rssi ? std::to_string(item.rssi) + " dBm" : "RSSI unknown");
            message += "\n" + (item.security.empty() ? "Security unknown" : item.security) +
                "   " + std::to_string(item.frames) + " frames";
            message += "\n" + std::to_string(item.clients.size()) + " observed clients";
            unsigned complete{}, pmkid{}, progress{};
            for (const auto& client : item.clients) {
                complete += client.handshake.complete;
                pmkid += client.handshake.pmkid_seen;
                progress = std::max(progress, client.handshake.stage);
            }
            message += "\n4-way  " + (complete ? std::to_string(complete) + " observed" :
                progress ? std::to_string(progress) + "/4 observed" : "Not observed");
            message += "\nPMKID  " + (pmkid ? std::to_string(pmkid) + " observed" : "Not observed");
        }
    } else if (probe_list && probe_requests.empty()) {
        message = "No probe requests built yet\nRun Raw Frames with Build enabled";
    } else if (station_list && stations.empty()) {
        message = !vm.wifi_error().empty() ? vm.wifi_error() :
            vm.list_builder_active() && vm.scanning() ? "Listening for station frames..." :
            "No stations built yet\nStart capture with Build enabled";
    } else if (client_list && clients->empty()) {
        message = "No client frames observed yet";
    } else if (mode == 0 && items.empty()) {
        message = !vm.wifi_error().empty() ? vm.wifi_error() :
            vm.raw_session() && !vm.list_builder_active() ? "Press B to build AP list" :
            vm.scanning() ? "Listening on supported channels..." :
            "No access points found";
    }
    if (mode == 0) {
        const auto query = vm.screen_name(vm.wifi_search());
        message = vm.wifi_search_editing() ? "FIND> " + query + "_  Enter Apply  Esc Cancel" :
            !vm.wifi_error().empty() ? vm.wifi_error() :
            visible_aps.empty() && !items.empty() ? "No matches  S Find again" :
            items.empty() ? vm.raw_session() && !vm.list_builder_active() ? "BUILD OFF  Press B to collect APs" :
                vm.scanning() ? "Listening on supported channels..." : "No access points found" :
            "SORT " + std::string(model::recon_sort_label(vm.wifi_sort())) + "  " +
            std::to_string(visible_aps.size()) + "/" + std::to_string(items.size()) +
            (vm.wifi_list_full() ? " FULL" : "") +
            (query.empty() ? "" : "  FIND " + query);
    }
    if (station_list && !stations.empty())
        message = "STATIONS " + std::to_string(stations.size()) + "/512" +
            (stations.size() == 512 ? "  FULL" : "") + "  •  AP link is observed, not confirmed";
    lv_obj_set_style_text_color(message_, colors.text, 0);
    auto* message_font = assets().load_standard_font(mode == 0 || station_list || station_info || feed || pine_info || deauth_confirm || deauth_targets || csa_confirm || csa_targets || mode == 1 ? 10 : 12);
    lv_obj_set_style_text_font(message_, message_font ? message_font : LV_FONT_DEFAULT, 0);
    lv_label_set_text(message_, message.c_str());
    set_key_guide(mode == 0 && vm.wifi_search_editing() ? "Type Query  Backspace Delete  Enter Apply  Esc Cancel" :
                  probe_list ? "F/X Browse  Esc Back" :
                  csa_targets ? "F/X Browse  Enter Choose  D Restart  Esc Back" :
                  csa_confirm ? (vm.csa_sent() ? "Enter Back  Esc Targets" : "F/X Targets  Enter Send  Esc Cancel") :
                  deauth_ap ? "F/X Browse  Enter Targets  Esc Back" :
                  deauth_targets ? "F/X Browse  Enter Toggle/Choose  Esc AP" :
                  deauth_confirm ? (vm.deauth_sent() ? "Enter Back  Esc Targets" : "Enter Send  Esc Cancel") :
                  pine_list ? "F/X Browse  Enter Actions  D Restart  Esc Back" :
                  pine_ops ? "F/X Browse  Enter Open  Esc List" :
                  pine_info ? "Esc Actions  P PCAP" :
                  pine_feed ? "F/X Scroll  Esc Actions  P PCAP" :
                  raw_feed ? "F/X Feed Enter AP D STA B Build T Filter V Save" :
                  filter_list ? "F/X Browse  Enter Toggle  T/Esc Feed" :
                  station_list ? (vm.raw_session() ? "F/X STA Z/C CH H Hop Enter Open Esc Feed" :
                                                     "F/X Browse  Enter Open  V Save  Esc Back") :
                  station_info ? "Esc Actions  P PCAP" :
                  feed ? "F/X Scroll  Esc Operations" : operations ? "F/X Browse  Enter Open  Esc Back" :
                  mode == 3 ? "Esc Operations" : mode == 2 ? "F/X Browse  Enter Operations  Esc AP" :
                  mode == 1 ? "D Security  Esc Operations" :
                  vm.raw_session() ? "F/X APs  S Find  O Sort  V Save  Enter Open" :
                  "F/X APs  S Find  O Sort  V Save  Enter Open");
}
}
