/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "help_popup.h"

#include "asset_manager.h"
#include "base_viewmodel.h"
#include "theme.h"

#include <array>
#include <cstddef>
#include <vector>

namespace view::widgets {
namespace {

struct HelpRow {
    const char* key;
    const char* action;
};

constexpr std::array<HelpRow, 5> kDashboardRows = {{
    {"F / X", "Move up / down"},
    {"Z / C", "Move left / right"},
    {"ENTER", "Open selected tile"},
    {"HELP", "Context help"},
    {"ESC", "Back / exit at root"},
}};

constexpr std::array<HelpRow, 5> kListMenuRows = {{
    {"F / X", "Browse items"},
    {"ENTER", "Open or change highlighted item"},
    {"ESC", "Back one menu"},
    {"HELP", "Close help"},
    {"", ""},
}};

constexpr std::array<HelpRow, 5> kRadioRows = {{
    {"F / X", "Browse devices"},
    {"ENTER", "Toggle selected device"},
    {"D", "Refresh inventory"},
    {"ESC", "Return to menu"},
    {"HELP", "Context help"},
}};

constexpr std::array<HelpRow, 5> kAdapterRows = {{
    {"Z / ESC", "Back to originating menu"},
    {"F / X", "Previous / next adapter"},
    {"C / ENTER", "Select adapter"},
    {"D", "More / summary"},
    {"M", "Toggle selected monitor mode"},
}};

constexpr std::array<HelpRow, 5> kWifiScanRows = {{
    {"Z / ESC", "Back to originating menu"},
    {"F / X", "Previous / next result"},
    {"C / ENTER", "Open, toggle, or confirm selection"},
    {"D", "Restart / AP security pages"},
    {"HELP", "Context help"},
}};
constexpr std::array<HelpRow, 5> kTrafficRows = {{
    {"Z / C", "Tune monitor channel"}, {"ESC", "Back to Monitor"}, {"HELP", "Close help"}, {"", ""}, {"", ""}
}};

constexpr std::array<HelpRow, 5> kDiagnosticsRows = {{
    {"Z / ESC", "Back to Device menu"},
    {"F / X", "Previous / next page"},
    {"C / ENTER", "Refresh diagnostics"},
    {"D", "Details / summary"},
    {"HELP", "Context help"},
}};

constexpr std::array<HelpRow, 5> kPcapRows = {{
    {"F / X", "Browse captures"},
    {"ENTER", "File information"},
    {"E / A", "Export one / all to USB"},
    {"DEL", "Remove selected capture"},
    {"P", "Start / stop PCAP"},
}};
constexpr std::array<HelpRow, 5> kPortalRows = {{
    {"F / X", "Browse drives or HTML files"},
    {"Z / C", "Back / open or mark"},
    {"I / A", "Import marked / import all"},
    {"R / DEL", "Refresh / remove local file"},
    {"ESC", "Back or cancel import"},
}};
constexpr std::array<HelpRow, 5> kWardriveFileRows = {{
    {"F / X", "Browse wardrive logs"},
    {"ENTER", "File and upload information"},
    {"U / W / B", "Upload to WiGLE / WDGWars / both"},
    {"A / DEL", "Upload all / remove selected"},
    {"ESC", "Back to Device"},
}};
constexpr std::array<HelpRow, 5> kMapRows = {{
    {"F / X", "Browse map packs"},
    {"Z / C", "Decrease / increase zoom"},
    {"ENTER", "Download, resume, or select"},
    {"DEL", "Remove selected map pack"},
    {"ESC", "Back to Location"},
}};

} // namespace

HelpPopup::HelpPopup(lv_obj_t* parent,
                     viewmodel::BaseViewModel& view_model,
                     app::AssetManager& assets)
    : BaseWidgets(parent), view_model_(view_model), assets_(assets) {}

void HelpPopup::build() {
    if (core_obj_ || !parent_) {
        return;
    }

    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_set_size(core_obj_, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(core_obj_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(core_obj_, LV_OPA_50, 0);
    lv_obj_add_flag(core_obj_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(core_obj_, backdrop_clicked_cb, LV_EVENT_CLICKED, this);

    panel_ = lv_obj_create(core_obj_);
    lv_obj_remove_style_all(panel_);
    lv_obj_set_size(panel_, 292, 146);
    lv_obj_center(panel_);
    lv_obj_set_style_radius(panel_, 6, 0);
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(panel_, 1, 0);
    lv_obj_set_style_shadow_width(panel_, 14, 0);
    lv_obj_set_style_shadow_opa(panel_, LV_OPA_20, 0);
    lv_obj_set_style_pad_all(panel_, 0, 0);
    lv_obj_clear_flag(panel_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_CLICKABLE);

    title_ = lv_label_create(panel_);
    lv_label_set_text(title_, "Keyboard help");
    auto* title_font = assets_.load_standard_font(15);
    lv_obj_set_style_text_font(title_, title_font ? title_font : &lv_font_montserrat_14, 0);
    lv_obj_align(title_, LV_ALIGN_TOP_LEFT, 12, 9);

    page_badge_ = lv_label_create(panel_);
    auto* badge_font = assets_.load_standard_font(11);
    lv_obj_set_style_text_font(page_badge_, badge_font ? badge_font : &lv_font_montserrat_12, 0);
    lv_obj_set_style_radius(page_badge_, 3, 0);
    lv_obj_set_style_pad_hor(page_badge_, 6, 0);
    lv_obj_set_style_pad_ver(page_badge_, 2, 0);
    lv_obj_align(page_badge_, LV_ALIGN_TOP_RIGHT, -10, 7);

    rows_panel_ = lv_obj_create(panel_);
    lv_obj_remove_style_all(rows_panel_);
    lv_obj_set_size(rows_panel_, 268, 88);
    lv_obj_align(rows_panel_, LV_ALIGN_TOP_MID, 0, 35);
    lv_obj_set_flex_flow(rows_panel_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(rows_panel_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(rows_panel_, 1, 0);
    lv_obj_set_scroll_dir(rows_panel_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(rows_panel_, LV_SCROLLBAR_MODE_ACTIVE);

    auto* key_font = assets_.load_standard_font(11);
    auto* action_font = assets_.load_standard_font(12, app::StandardFontWeight::Regular);
    for (auto& widgets : rows_) {
        widgets.row = lv_obj_create(rows_panel_);
        lv_obj_remove_style_all(widgets.row);
        lv_obj_set_size(widgets.row, LV_PCT(100), 16);
        lv_obj_clear_flag(widgets.row, LV_OBJ_FLAG_SCROLLABLE);

        widgets.key = lv_label_create(widgets.row);
        lv_obj_set_width(widgets.key, 82);
        lv_obj_set_style_text_font(widgets.key, key_font ? key_font : &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_align(widgets.key, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_align(widgets.key, LV_ALIGN_LEFT_MID, 0, 0);

        widgets.action = lv_label_create(widgets.row);
        lv_obj_set_width(widgets.action, 176);
        lv_obj_set_style_text_font(widgets.action,
                                   action_font ? action_font : &lv_font_montserrat_12,
                                   0);
        lv_obj_align(widgets.action, LV_ALIGN_RIGHT_MID, 0, 0);
    }

    footer_ = lv_label_create(panel_);
    lv_label_set_text(footer_, "F/X Scroll  I/HELP/ESC Close");
    lv_label_set_long_mode(footer_, LV_LABEL_LONG_CLIP);
    auto* footer_font = assets_.load_standard_font(10);
    lv_obj_set_style_text_font(footer_, footer_font ? footer_font : &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_align(footer_, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_size(footer_, LV_SIZE_CONTENT, 12);
    lv_obj_align(footer_, LV_ALIGN_BOTTOM_LEFT, 12, -7);

    lv_subject_add_observer_obj(view_model_.dark_mode_subject(),
                                theme_observer_cb,
                                core_obj_,
                                this);
    apply_theme();
    hide();
}

void HelpPopup::show(model::AppPage page) {
    if (!core_obj_) {
        build();
    }
    if (!core_obj_) {
        return;
    }
    update_rows(page);
    apply_theme();
    lv_obj_move_foreground(core_obj_);
    lv_obj_remove_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
}

void HelpPopup::hide() {
    if (core_obj_ && lv_obj_is_valid(core_obj_)) {
        lv_obj_add_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
    }
}

void HelpPopup::scroll(int direction) {
    if (visible() && rows_panel_) lv_obj_scroll_by(rows_panel_, 0, direction < 0 ? 34 : -34, LV_ANIM_ON);
}

bool HelpPopup::visible() const {
    return core_obj_ && lv_obj_is_valid(core_obj_) &&
           !lv_obj_has_flag(core_obj_, LV_OBJ_FLAG_HIDDEN);
}

void HelpPopup::update_rows(model::AppPage page) {
    const bool list = page == model::AppPage::Dashboard && view_model_.menu_columns() == 1;
    const bool radios = page == model::AppPage::RadioSetup;
    const bool adapters = page == model::AppPage::Adapters;
    const bool traffic = page == model::AppPage::Traffic;
    const bool wifi_scan = page == model::AppPage::WifiScan;
    const bool raw_capture = wifi_scan && view_model_.raw_session();
    const bool diagnostics = page == model::AppPage::Diagnostics;
    const bool pcap = page == model::AppPage::PcapFiles;
    const bool wardrive_files = page == model::AppPage::WardriveFiles;
    const bool portal_files = page == model::AppPage::PortalFiles;
    const bool evil_portal = page == model::AppPage::EvilPortal;
    const bool portal_credentials = page == model::AppPage::PortalCredentials;
    const bool maps = page == model::AppPage::MapPacks;
    const bool remote = page == model::AppPage::RemoteId;
    const bool bluetooth = page == model::AppPage::BluetoothCapture;
    const char* badge = evil_portal ? "EVIL PORTAL" : portal_credentials ? "PORTAL CAPTURES" :
        bluetooth ? "BLUETOOTH" : remote ? "REMOTE ID" : maps ? "MAPS" :
        portal_files ? "PORTAL HTML" : wardrive_files ? "WARDRIVE LOGS" : pcap ? "CAPTURES" : traffic ? "MONITOR" : list ? "MENU" :
        radios ? "RADIO SETUP" : adapters ? "ADAPTERS" : raw_capture ? "RAW FRAMES" :
        wifi_scan ? "WIFI DISCOVER" : diagnostics ? "SYSTEM INFO" : "MENU";
    std::vector<HelpRow> entries;
    const auto use = [&](const auto& source) { entries.assign(source.begin(), source.end()); };
    if (evil_portal) {
        entries = {{"F / X", "Browse choices"}, {"ENTER", "Select, continue, start, or stop"},
                   {"TYPE", "Enter SSID or WPA2 password"}, {"BACKSPACE", "Remove last character"},
                   {"ESC", "Cancel, stop, or go back"}};
    } else if (portal_credentials) {
        entries = {{"F / X", "Browse captures, fields, or drives"}, {"ENTER", "View capture or export"},
                   {"E", "Export selected capture to USB"}, {"DEL", "Delete with confirmation"},
                   {"R / ESC", "Refresh / back"}};
    } else if (wifi_scan) {
        switch (view_model_.wifi_view()) {
            case 0:
                badge = "ACCESS POINTS";
                entries = {{"F / X", "Browse access points"}, {"ENTER", "Open AP operations"},
                           {"S / O", "Find / sort list"}, {"D", "Start a new scan"},
                           {"V", "Save observed lists"}, {"P", "Start / stop PCAP"},
                           {"ESC", "Back to menu"}};
                if (raw_capture) {
                    entries.push_back({"Z / C", "Tune supported channel"});
                    entries.push_back({"H", "Toggle channel hopping"});
                } else entries.push_back({"C", "Open AP operations"});
                break;
            case 7:
                badge = "RAW FRAMES";
                entries = {{"F / X", "Scroll frame feed"}, {"Z / C", "Tune supported channel"},
                           {"H", "Toggle channel hopping"}, {"B", "Toggle list builder"},
                           {"T", "Frame-type filters"}, {"ENTER", "Observed access points"},
                           {"D", "Observed stations"}, {"V", "Save observed lists"},
                           {"P", "Start / stop PCAP"}, {"ESC", "Back to menu"}};
                break;
            case 8:
                badge = "STATIONS";
                entries = {{"F / X", "Browse stations"}, {"ENTER", "Open station actions"},
                           {"V", "Save observed lists"}, {"P", "Start / stop PCAP"},
                           {"ESC", "Back to feed or menu"}};
                if (raw_capture) {
                    entries.push_back({"Z / C", "Tune supported channel"});
                    entries.push_back({"H", "Toggle channel hopping"});
                } else entries.push_back({"D", "Start a new scan"});
                break;
            case 9:
                badge = "FRAME FILTERS";
                entries = {{"F / X", "Browse frame types"}, {"ENTER", "Toggle highlighted type"},
                           {"T / ESC", "Return to frame feed"}, {"B", "Toggle list builder"},
                           {"V", "Save observed lists"}, {"P", "Start / stop PCAP"}};
                break;
            case 11:
                badge = "PINEAPPLES";
                entries = {{"F / X", "Browse candidates"}, {"ENTER", "Open device actions"},
                           {"D", "Start a new scan"}, {"V", "Save observed lists"},
                           {"P", "Start / stop PCAP"}, {"ESC", "Back to menu"}};
                break;
            case 21:
                badge = "PROBE REQUESTS";
                entries = {{"F / X", "Browse requests"}, {"D", "Start a new scan"},
                           {"V", "Save observed lists"}, {"P", "Start / stop PCAP"},
                           {"ESC", "Back to menu"}};
                break;
            case 1: case 3:
                badge = "DEVICE INFO";
                entries = {{"F / X", "Browse observed devices"}, {"D", "Cycle AP security pages"},
                           {"P", "Start / stop PCAP"}, {"ESC", "Back to actions"}};
                if (view_model_.wifi_view() != 1) entries.erase(entries.begin() + 1);
                break;
            case 13: case 23:
                badge = "DEVICE INFO";
                entries = {{"P", "Start / stop PCAP"}, {"ESC", "Back to actions"}};
                break;
            case 2:
                badge = "AP CLIENTS";
                entries = {{"F / X", "Browse clients"}, {"ENTER", "Open client actions"},
                           {"P", "Start / stop PCAP"}, {"ESC", "Back to AP"}};
                break;
            case 4: case 5: case 12: case 22:
                badge = "DEVICE ACTIONS";
                entries = {{"F / X", "Browse operations"}, {"ENTER", "Open selected action"},
                           {"P", "Start / stop PCAP"}, {"ESC", "Back to device list"}};
                break;
            case 6: case 15:
                badge = "TRAFFIC FEED";
                entries = {{"F / X", "Scroll frames"}, {"P", "Start / stop PCAP"},
                           {"ESC", "Back to operations"}};
                break;
            case 10: case 14:
                badge = "FOX HUNT";
                entries = {{"P", "Start / stop PCAP"}, {"ESC", "Back to operations"}};
                break;
            case 16: case 19:
                badge = "TARGETS";
                entries = {{"F / X", "Browse access points"}, {"ENTER", "Choose targets"},
                           {"ESC", "Back to menu"}};
                if (view_model_.wifi_view() == 19) entries.push_back({"D", "Start a new scan"});
                break;
            case 17: case 20:
                badge = "TARGETS";
                entries = {{"F / X", "Browse targets"}, {"ENTER", "Toggle / confirm"},
                           {"ESC", "Back"}};
                break;
            case 18:
                badge = "CONFIRM";
                entries = {{"ENTER", "Send / return"}, {"ESC", "Back to targets"}};
                break;
            default: use(kWifiScanRows); break;
        }
    } else if (page == model::AppPage::WifiChannels) {
        badge = "WIFI CHANNELS";
        entries = {{"F / X", "Scroll supported channels"}, {"M", "Analyzer / summary view"},
                   {"D", "Restart channel sweep"}, {"ENTER", "Pause / resume collection"},
                   {"P", "Start / stop PCAP"}, {"ESC", "Back to menu"}};
    } else if (page == model::AppPage::Pwnagotchi) {
        badge = "PWNAGOTCHI";
        entries = {{"F / X", "Browse devices or actions"}, {"ENTER", "Open actions / selected action"},
                   {"D", "Start a new scan"}, {"SPACE", "Pause / resume scan"},
                   {"P", "Start / stop PCAP"}, {"ESC", "Back one level"}};
    } else if (page == model::AppPage::BluetoothActivity) {
        badge = "BT ACTIVITY";
        entries = {{"ENTER", "Pause / resume collection"}, {"D", "Start a new scan"},
                   {"ESC", "Back to menu"}};
    } else if (bluetooth) {
        switch (view_model_.bluetooth_view()) {
            case 0:
                badge = "BT FEED";
                entries = {{"F / X", "Scroll advertisements"}, {"ENTER", "Pause / resume collection"},
                           {"T", "Advertisement filters"}, {"B", "Toggle list builder"},
                           {"L", "Observed devices"}, {"D", "Start a new scan"},
                           {"V", "Save observed lists"}, {"ESC", "Back to menu"}};
                break;
            case 1:
                badge = "BT FILTERS";
                entries = {{"F / X", "Browse device types"}, {"ENTER", "Toggle filter"},
                           {"T / ESC", "Return to feed"}, {"B", "Toggle list builder"},
                           {"L", "Observed devices"}, {"V", "Save observed lists"}};
                break;
            case 2:
                badge = "BT DEVICES";
                entries = {{"F / X", "Browse devices"}, {"S / O", "Find / sort list"},
                           {"ENTER", "Open device actions"}, {"D", "Start a new scan"},
                           {"V", "Save observed lists"}, {"ESC", "Back to menu"}};
                break;
            case 3:
                badge = "BT ACTIONS";
                entries = {{"F / X", "Browse actions"}, {"ENTER", "Open selected action"},
                           {"ESC", "Back to devices"}};
                break;
            default:
                badge = view_model_.bluetooth_view() == 5 ? "BT FOX HUNT" : "BT INFO";
                entries = {{"ESC", "Back to actions"}};
                break;
        }
    } else if (page == model::AppPage::GpsTool) {
        if (view_model_.gps_tool() == viewmodel::BaseViewModel::GpsTool::Wardrive) {
            badge = "WARDRIVE";
            entries = {{"M", "Cycle wardrive views"},
                       {"ENTER", "Start / stop log"}, {"ESC", "Back to Location"}};
            if (view_model_.wardrive_view() >= 2) entries.push_back({"F / X", "Scroll channel blocks"});
            if (view_model_.wardrive_view() == 3) entries.push_back({"Z / C", "Choose radio"});
        } else if (view_model_.gps_tool() == viewmodel::BaseViewModel::GpsTool::Track) {
            badge = "GPS TRACK";
            entries = {{"ENTER", "Start / stop track"}, {"ESC", "Save / back"},
                       {"P", "Start / stop PCAP"}};
        } else {
            badge = "GPS STATUS";
            entries = {{"ESC", "Back to Location"}, {"P", "Start / stop PCAP"}};
        }
    } else if (remote) {
        badge = view_model_.remote_view() == 0 ? "REMOTE ID MAP" : "AIRCRAFT";
        if (view_model_.remote_view() == 0)
            entries = {{"F / X", "Select aircraft"}, {"ENTER", "Open aircraft actions"},
                       {"D", "Start a new scan"}, {"P", "Start / stop PCAP"},
                       {"ESC", "Back to Location"}};
        else if (view_model_.remote_view() == 1)
            entries = {{"F / X", "Choose action"}, {"ENTER", "Open selected action"},
                       {"P", "Start / stop PCAP"}, {"ESC", "Back to map"}};
        else if (view_model_.remote_view() == 2)
            entries = {{"F / X", "Cycle information tabs"}, {"P", "Start / stop PCAP"},
                       {"ESC", "Back to actions"}};
        else entries = {{"P", "Start / stop PCAP"}, {"ESC", "Back to actions"}};
    }
    else if (maps) use(kMapRows);
    else if (portal_files) use(kPortalRows);
    else if (wardrive_files) use(kWardriveFileRows);
    else if (pcap) use(kPcapRows);
    else if (traffic) use(kTrafficRows);
    else if (list) use(kListMenuRows);
    else if (radios) use(kRadioRows);
    else if (adapters) use(kAdapterRows);
    else if (diagnostics) use(kDiagnosticsRows);
    else use(kDashboardRows);
    lv_label_set_text(page_badge_, badge);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const bool shown = i < entries.size() && entries[i].key[0];
        if (shown) {
            lv_label_set_text(rows_[i].key, entries[i].key);
            lv_label_set_text(rows_[i].action, entries[i].action);
            lv_obj_remove_flag(rows_[i].row, LV_OBJ_FLAG_HIDDEN);
        } else lv_obj_add_flag(rows_[i].row, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_scroll_to_y(rows_panel_, 0, LV_ANIM_OFF);
}

void HelpPopup::apply_theme() {
    if (!panel_) {
        return;
    }
    const auto colors = view::palette(view_model_.is_dark_mode());
    lv_obj_set_style_bg_color(panel_, colors.surface, 0);
    lv_obj_set_style_border_color(panel_, colors.border, 0);
    lv_obj_set_style_shadow_color(panel_, lv_color_black(), 0);
    lv_obj_set_style_text_color(title_, colors.text, 0);
    lv_obj_set_style_bg_color(page_badge_, colors.primary, 0);
    lv_obj_set_style_bg_opa(page_badge_, LV_OPA_20, 0);
    lv_obj_set_style_text_color(page_badge_, colors.primary, 0);
    lv_obj_set_style_text_color(footer_, colors.text_disabled, 0);
    for (auto& row : rows_) {
        lv_obj_set_style_text_color(row.key, colors.primary, 0);
        lv_obj_set_style_text_color(row.action, colors.text, 0);
    }
}

void HelpPopup::backdrop_clicked_cb(lv_event_t* event) {
    auto* popup = static_cast<HelpPopup*>(lv_event_get_user_data(event));
    if (popup && lv_event_get_target(event) == popup->core_obj_) {
        popup->hide();
    }
}

void HelpPopup::theme_observer_cb(lv_observer_t* observer, lv_subject_t*) {
    auto* popup = static_cast<HelpPopup*>(lv_observer_get_user_data(observer));
    if (popup) {
        popup->apply_theme();
    }
}

} // namespace view::widgets
