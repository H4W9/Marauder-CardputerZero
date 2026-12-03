/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "app.h"
#include <csignal>

#include "asset_manager.h"
#include "help_popup.h"
#include "logger.h"
#include "linux_input.h"
#include "map_packs.h"
#include "screenshot_service.h"
#include "screen_manager.h"
#include "shortcut_policy.h"
#include "base_viewmodel.h"
#include "theme.h"
#include "toast.h"

#include <memory>

#if USE_DESKTOP
#include "desktop_simulator_frame.h"
#endif

#if !USE_DESKTOP
#if APP_USE_DRM
#include "src/drivers/display/drm/lv_linux_drm.h"
#else
#include "src/drivers/display/fb/lv_linux_fbdev.h"
#endif
#endif

#ifndef APP_FRAMEBUFFER_DEVICE
#define APP_FRAMEBUFFER_DEVICE "/dev/fb0"
#endif

#ifndef APP_DRM_DEVICE
#define APP_DRM_DEVICE "/dev/dri/card0"
#endif

#ifndef APP_DRM_CONNECTOR_ID
#define APP_DRM_CONNECTOR_ID -1
#endif

namespace app {
namespace {

volatile std::sig_atomic_t stopping = 0;
void stop_signal(int) { stopping = 1; }

void quit_requested_observer(lv_observer_t* observer, lv_subject_t* subject) {
    auto* running = static_cast<bool*>(lv_observer_get_user_data(observer));
    if (running && lv_subject_get_int(subject)) {
        *running = false;
    }
}

class ShortcutController {
public:
    ShortcutController(viewmodel::BaseViewModel& view_model, AssetManager& assets)
        : view_model_(view_model), assets_(assets),
          toast_(std::make_unique<view::widgets::Toast>(lv_layer_top(), view_model, assets)),
          help_popup_(std::make_unique<view::widgets::HelpPopup>(lv_layer_top(), view_model, assets)) {
        toast_->build();
        help_popup_->build();
        platform::set_global_key_listener(global_key_listener, this);
    }

    ~ShortcutController() {
        platform::clear_global_key_listener(global_key_listener, this);
        if (confirmation_) lv_obj_delete(confirmation_);
    }

private:
    enum class DialogAction { Exit, SelectAdapter, OpenAdapters, OpenBluetoothAdapters,
                              StartAvailableCollection, RestartRemoteId, DeleteMap, DeletePcap, DeletePortal,
                              DeleteWardrive, DeleteGeofence, DeletePortalCredentials, UploadWigle, UploadWdg, UploadBoth, UploadAll };
    DialogAction dialog_action_{DialogAction::Exit};
    std::string pending_portal_name_;
    void show_confirmation(const std::string& message, const char* accept, DialogAction action) {
        dialog_action_ = action;
        const auto colors = view::palette(view_model_.is_dark_mode());
        confirmation_ = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(confirmation_);
        lv_obj_set_size(confirmation_, LV_PCT(100), LV_PCT(100));
        lv_obj_set_style_bg_color(confirmation_, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(confirmation_, LV_OPA_80, 0);
        lv_obj_clear_flag(confirmation_, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(confirmation_, LV_OBJ_FLAG_CLICKABLE);

        auto* panel = lv_obj_create(confirmation_);
        lv_obj_remove_style_all(panel);
        lv_obj_set_size(panel, 248, action == DialogAction::Exit ? 88 : 112);
        lv_obj_center(panel);
        lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_radius(panel, 6, 0);
        lv_obj_set_style_bg_color(panel, colors.surface, 0);
        lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(panel, 1, 0);
        lv_obj_set_style_border_color(panel, colors.border, 0);

        auto* title = lv_label_create(panel);
        lv_label_set_text(title, message.c_str());
        lv_obj_set_width(title, 228);
        lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
        auto* font = assets_.load_standard_font(16);
        lv_obj_set_style_text_font(title, font ? font : LV_FONT_DEFAULT, 0);
        lv_obj_set_style_text_color(title, colors.text, 0);
        lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 12);

        const auto add_shortcut = [&](const char* text, lv_align_t align, int x, lv_color_t color) {
            auto* label = lv_label_create(panel);
            lv_label_set_text(label, text);
            auto* key_font = assets_.load_standard_font(12);
            lv_obj_set_style_text_font(label, key_font ? key_font : LV_FONT_DEFAULT, 0);
            lv_obj_set_style_text_color(label, color, 0);
            lv_obj_set_style_bg_color(label, color, 0);
            lv_obj_set_style_bg_opa(label, LV_OPA_10, 0);
            lv_obj_set_style_pad_hor(label, 8, 0);
            lv_obj_set_style_pad_ver(label, 4, 0);
            lv_obj_set_style_radius(label, 3, 0);
            lv_obj_align(label, align, x, -12);
        };
        add_shortcut("Esc  Cancel", LV_ALIGN_BOTTOM_LEFT, 12, colors.text);
        add_shortcut(accept, LV_ALIGN_BOTTOM_RIGHT, -12, colors.warning);
    }

    bool handle_key(uint32_t key, bool long_pressed) {
        if (view_model_.wake_display()) return true;
        if (confirmation_) {
            if (!long_pressed && (key == LV_KEY_ENTER || key == LV_KEY_ESC)) {
                if (key == LV_KEY_ENTER) {
                    if (dialog_action_ == DialogAction::Exit) view_model_.request_quit();
                    else if (dialog_action_ == DialogAction::OpenAdapters) view_model_.show_adapters_page();
                    else if (dialog_action_ == DialogAction::OpenBluetoothAdapters) view_model_.show_bluetooth_adapters_page();
                    else if (dialog_action_ == DialogAction::StartAvailableCollection) view_model_.marauder_menu_activate();
                    else if (dialog_action_ == DialogAction::RestartRemoteId) view_model_.restart_remote_id_scan();
                    else if (dialog_action_ == DialogAction::DeleteMap) view_model_.delete_map_pack(pending_map_pack_);
                    else if (dialog_action_ == DialogAction::DeleteGeofence) view_model_.delete_selected_geofence();
                    else if (dialog_action_ == DialogAction::DeletePcap || dialog_action_ == DialogAction::DeletePortal ||
                             dialog_action_ == DialogAction::DeletePortalCredentials || dialog_action_ == DialogAction::DeleteWardrive ||
                             dialog_action_ == DialogAction::UploadWigle || dialog_action_ == DialogAction::UploadWdg ||
                             dialog_action_ == DialogAction::UploadBoth || dialog_action_ == DialogAction::UploadAll) {
                        const auto result = dialog_action_ == DialogAction::DeletePcap ? view_model_.delete_selected_pcap() :
                            dialog_action_ == DialogAction::DeletePortal ? view_model_.delete_portal(pending_portal_name_) :
                            dialog_action_ == DialogAction::DeletePortalCredentials ? view_model_.delete_selected_portal_credentials() :
                            dialog_action_ == DialogAction::DeleteWardrive ? view_model_.delete_selected_wardrive() :
                            dialog_action_ == DialogAction::UploadAll ? view_model_.upload_pending_wardrive() :
                            view_model_.upload_selected_wardrive(dialog_action_ == DialogAction::UploadWigle ? "wigle" :
                                                                 dialog_action_ == DialogAction::UploadWdg ? "wdg" : "both");
                        const bool okay = result == "Capture deleted" || result == "Portal deleted" ||
                            result == "Credential capture deleted" ||
                            result == "Wardrive log deleted" ||
                            result.rfind("Uploading ", 0) == 0;
                        toast_->show(result, okay ? view::widgets::ToastTone::Success : view::widgets::ToastTone::Error, 3200);
                    }
                    else {
                        const auto& radios = view_model_.adapters();
                        const auto cursor = view_model_.adapter_cursor();
                        if (cursor < radios.size() && radios[cursor].stable_id == pending_adapter_)
                            view_model_.select_highlighted_adapter();
                    }
                }
                lv_obj_delete(confirmation_);
                confirmation_ = nullptr;
                pending_adapter_.clear();
                pending_portal_name_.clear();
            }
            return true;
        }
        if (view_model_.editing_credential()) {
            if (!long_pressed) view_model_.credential_key(key);
            return true;
        }
        if (view_model_.current_page() == model::AppPage::Geofences && view_model_.geofence_editing()) {
            if (!long_pressed) view_model_.geofence_key(key);
            return true;
        }
        if (view_model_.current_page() == model::AppPage::EvilPortal && view_model_.evil_portal_editing()) {
            if (!long_pressed) view_model_.evil_portal_key(key);
            return true;
        }
        if (view_model_.current_page() == model::AppPage::WifiScan && view_model_.wifi_search_editing()) {
            if (!long_pressed) view_model_.wifi_search_key(key);
            return true;
        }
        if (view_model_.current_page() == model::AppPage::BluetoothCapture && view_model_.bluetooth_search_editing()) {
            if (!long_pressed) view_model_.bluetooth_search_key(key);
            return true;
        }
        const bool collection_help = view_model_.current_page() == model::AppPage::WifiScan ||
                                     view_model_.current_page() == model::AppPage::BluetoothCapture ||
                                     view_model_.current_page() == model::AppPage::WifiChannels ||
                                     view_model_.current_page() == model::AppPage::Pwnagotchi ||
                                     view_model_.current_page() == model::AppPage::BluetoothActivity ||
                                     view_model_.current_page() == model::AppPage::RemoteId ||
                                     view_model_.current_page() == model::AppPage::GpsTool;
        const bool help_key = key == platform::kKeyHelp ||
                              (collection_help && (key == 'i' || key == 'I'));
        if (help_popup_->visible()) {
            if (!long_pressed && (key == LV_KEY_ESC || help_key)) help_popup_->hide();
            else if (!long_pressed && (key == LV_KEY_UP || key == 'f' || key == 'F')) help_popup_->scroll(-1);
            else if (!long_pressed && (key == LV_KEY_DOWN || key == 'x' || key == 'X')) help_popup_->scroll(1);
            return true;
        }
        if (help_key) {
            if (!long_pressed) { toast_->hide(); help_popup_->show(view_model_.current_page()); }
            return true;
        }
        if (!long_pressed && (key == 'v' || key == 'V') &&
            (view_model_.current_page() == model::AppPage::WifiScan ||
             view_model_.current_page() == model::AppPage::BluetoothCapture)) {
            const auto result = view_model_.save_recon_session();
            toast_->show(result, result == "Recon session saved" ?
                view::widgets::ToastTone::Success : view::widgets::ToastTone::Warning, 3200);
            return true;
        }
        if (!long_pressed && (key == 's' || key == 'S')) {
            if (view_model_.current_page() == model::AppPage::WifiScan && view_model_.wifi_view() == 0) {
                view_model_.wifi_begin_search(); return true;
            }
            if (view_model_.current_page() == model::AppPage::BluetoothCapture && view_model_.bluetooth_view() == 2) {
                view_model_.bluetooth_begin_search(); return true;
            }
        }
        if (!long_pressed && (key == 'o' || key == 'O')) {
            if (view_model_.current_page() == model::AppPage::WifiScan && view_model_.wifi_view() == 0) {
                view_model_.wifi_cycle_sort(); return true;
            }
            if (view_model_.current_page() == model::AppPage::BluetoothCapture && view_model_.bluetooth_view() == 2) {
                view_model_.bluetooth_cycle_sort(); return true;
            }
        }
        if ((key == 'b' || key == 'B') && view_model_.current_page() == model::AppPage::WifiScan) {
            if (!long_pressed && view_model_.scanning()) {
                view_model_.toggle_list_builder();
                toast_->show(view_model_.list_builder_active() ? "List builder on" : "List builder paused",
                             view::widgets::ToastTone::Success, 2200);
            }
            return true;
        }
        if (view_model_.current_page() == model::AppPage::BluetoothCapture && !long_pressed) {
            if (key == 'b' || key == 'B') { view_model_.bluetooth_toggle_builder(); return true; }
            if (key == 't' || key == 'T') { view_model_.bluetooth_show_filters(); return true; }
            if (key == 'l' || key == 'L') { view_model_.bluetooth_show_devices(); return true; }
        }
        if ((key == 't' || key == 'T') && view_model_.current_page() == model::AppPage::WifiScan &&
            view_model_.raw_session() && (view_model_.wifi_view() == 7 || view_model_.wifi_view() == 9)) {
            if (!long_pressed) view_model_.show_raw_filters();
            return true;
        }
        if (key == 'p' || key == 'P') {
            if (!long_pressed) {
                if (view_model_.pcap_storage_busy()) {
                    toast_->show("Wait for PCAP USB operation to finish", view::widgets::ToastTone::Warning, 3200);
                    return true;
                }
                if ((view_model_.current_page() == model::AppPage::BluetoothCapture ||
                     view_model_.current_page() == model::AppPage::BluetoothActivity) && !view_model_.pcap_active()) {
                    toast_->show("BLE PCAP recording is not available", view::widgets::ToastTone::Warning, 3200);
                    return true;
                }
                const bool was_recording = view_model_.pcap_active();
                if (!was_recording) {
                    const auto warning = view_model_.collection_warning(model::RadioRequirement::Monitor);
                    if (!warning.empty()) {
                        show_confirmation(warning, "Enter Adapters", DialogAction::OpenAdapters);
                        return true;
                    }
                }
                const auto result = view_model_.toggle_pcap_capture();
                if (was_recording) toast_->show(view_model_.pcap_message(), view::widgets::ToastTone::Success, 3200);
                else if (view_model_.pcap_active()) toast_->show("PCAP recording started", view::widgets::ToastTone::Success, 3200);
                else toast_->show(result, view::widgets::ToastTone::Error, 3200);
            }
            return true;
        }
        if (key == platform::kKeyPrintScreen) {
            if (!long_pressed) {
                const auto result = platform::screenshot::capture_active_screen(view_model_.screenshots_in_documents(), view_model_.reserve_mib());
                if (result.success) {
                    LOG_INFO("screenshot saved: {}", result.path);
                    toast_->show_highlighted("Saved to ",
                                             result.path,
                                             "",
                                             view::widgets::ToastTone::Success,
                                             5200,
                                             true);
                }
                else {
                    LOG_WARN("screenshot failed: {}", result.error);
                    toast_->show("Screenshot failed: " + result.error,
                                 view::widgets::ToastTone::Error,
                                 3200);
                }
            }
            return true;
        }

        if (key == LV_KEY_ESC && !long_pressed) {
            if (view_model_.current_page() == model::AppPage::Geofences) {
                view_model_.geofence_back();
                return true;
            }
            if (view_model_.current_page() == model::AppPage::ReconSessions) {
                view_model_.recon_back();
                return true;
            }
            if (view_model_.current_page() == model::AppPage::CredentialImport) {
                if (!view_model_.credential_import_busy()) view_model_.credential_import_back();
                return true;
            }
            if (view_model_.current_page() == model::AppPage::BluetoothCapture &&
                view_model_.bluetooth_view() != 0) {
                view_model_.bluetooth_back();
                return true;
            }
            if (view_model_.current_page() == model::AppPage::Pwnagotchi &&
                view_model_.pwnagotchi_view() != 0) {
                view_model_.pwnagotchi_back();
                return true;
            }
            if (view_model_.current_page() == model::AppPage::MapPacks && view_model_.map_installing()) {
                view_model_.cancel_map_download();
                return true;
            }
            if (view_model_.current_page() == model::AppPage::RemoteId && view_model_.remote_details()) {
                view_model_.remote_back();
                return true;
            }
            if (view_model_.current_page() == model::AppPage::PcapFiles &&
                view_model_.pcap_view() == viewmodel::BaseViewModel::PcapView::Devices) {
                view_model_.pcap_export_back();
                return true;
            }
            if (view_model_.current_page() == model::AppPage::PcapFiles && view_model_.pcap_details()) {
                view_model_.toggle_pcap_details();
                return true;
            }
            if (view_model_.current_page() == model::AppPage::WardriveFiles && view_model_.wardrive_details()) {
                view_model_.toggle_wardrive_details();
                return true;
            }
            if (view_model_.current_page() == model::AppPage::PortalFiles && view_model_.portal_importing()) {
                view_model_.portal_cancel_import();
                return true;
            }
            if (view_model_.current_page() == model::AppPage::PortalFiles &&
                (view_model_.portal_mounting() || view_model_.portal_listing())) return true;
            if (view_model_.current_page() == model::AppPage::PortalFiles && view_model_.portal_can_back()) {
                view_model_.portal_back();
                return true;
            }
            if (view_model_.current_page() == model::AppPage::EvilPortal) {
                view_model_.evil_portal_back();
                return true;
            }
            if (view_model_.current_page() == model::AppPage::PortalCredentials) {
                view_model_.portal_credentials_back();
                return true;
            }
            if (view_model_.current_page() == model::AppPage::WifiScan &&
                (view_model_.wifi_details_open() || (view_model_.raw_session() && view_model_.wifi_view() == 0))) {
                view_model_.wifi_back();
                return true;
            }
            switch (escape_action(view_model_.current_page(),
                                  view_model_.marauder_menu_at_root())) {
                case EscapeAction::ExitApplication:
                    toast_->hide();
                    show_confirmation("Exit Marauder?", "Enter  Exit", DialogAction::Exit);
                    break;
                case EscapeAction::BackMenu:
                    view_model_.marauder_menu_back();
                    break;
                case EscapeAction::ShowDashboard:
                    view_model_.show_dashboard_page();
                    break;
            }
            return true;
        }

        if (long_pressed) return false;

        const auto action = key == LV_KEY_UP ? NavigationAction::Previous :
                            key == LV_KEY_DOWN ? NavigationAction::Next :
                            (key == LV_KEY_ENTER || key == LV_KEY_RIGHT) ? NavigationAction::Primary :
                            key == LV_KEY_LEFT ? NavigationAction::Back : navigation_action(key);
        if (view_model_.current_page() == model::AppPage::Dashboard) {
            if (key == LV_KEY_ENTER) {
                const auto index = view_model_.marauder_menu_selected_index();
                const auto& item = view_model_.marauder_menu_item(index);
                using Action = model::MarauderMenuAction;
                uint32_t bluetooth_filter{};
                switch (item.action) {
                    case Action::OpenBluetoothFindMy: bluetooth_filter = platform::ble::bit(platform::ble::Kind::FindMy); break;
                    case Action::OpenBluetoothIBeacon: bluetooth_filter = platform::ble::bit(platform::ble::Kind::IBeacon); break;
                    case Action::OpenBluetoothFlipper: bluetooth_filter = platform::ble::bit(platform::ble::Kind::Flipper); break;
                    case Action::OpenBluetoothFlock: bluetooth_filter = platform::ble::bit(platform::ble::Kind::Flock); break;
                    case Action::OpenBluetoothMeta: bluetooth_filter = platform::ble::bit(platform::ble::Kind::Meta); break;
                    case Action::OpenBluetoothSerial: bluetooth_filter = platform::ble::bit(platform::ble::Kind::SerialModule); break;
                    default: break;
                }
                const bool bluetooth_item = item.radio == model::RadioRequirement::Bluetooth;
                const bool cached = (item.action == Action::OpenWifiScan && !view_model_.wifi_items().empty()) ||
                                    (item.action == Action::OpenStations && !view_model_.stations().empty()) ||
                                    (item.action == Action::OpenProbeRequests && !view_model_.probe_requests().empty()) ||
                                    (item.action == Action::OpenPineapple && !view_model_.pineapple_items().empty()) ||
                                    (item.action == Action::OpenPwnagotchi && !view_model_.pwnagotchi_items().empty()) ||
                                    (item.action == Action::OpenRemoteId && view_model_.remote_count() != 0) ||
                                    (bluetooth_item && view_model_.bluetooth_cached(bluetooth_filter,
                                        item.action == Action::OpenBluetoothDevices));
                if (item.action == Action::OpenRemoteId && !cached) {
                    const auto wifi = view_model_.collection_warning(model::RadioRequirement::Monitor);
                    const auto bluetooth = view_model_.bluetooth_collection_warning();
                    if (wifi.empty() && bluetooth.empty()) view_model_.marauder_menu_activate();
                    else if (wifi.empty() || bluetooth.empty())
                        show_confirmation(wifi.empty() ? bluetooth + "\nScan WiFi only?" :
                            wifi + "\nScan Bluetooth only?",
                            "Enter Continue", DialogAction::StartAvailableCollection);
                    else show_confirmation(wifi + "\nBluetooth also unavailable",
                                           "Enter WiFi Setup", DialogAction::OpenAdapters);
                    return true;
                }
                if (item.action == Action::OpenWardrive) {
                    const auto wifi = view_model_.wardrive_wifi_warning();
                    const auto bluetooth = view_model_.bluetooth_collection_warning();
                    if (wifi.empty() && bluetooth.empty()) view_model_.marauder_menu_activate();
                    else if (wifi.empty() || bluetooth.empty())
                        show_confirmation(wifi.empty() ? bluetooth + "\nWardrive WiFi only?" :
                            wifi + "\nWardrive Bluetooth only?",
                            "Enter Continue", DialogAction::StartAvailableCollection);
                    else show_confirmation(wifi + "\nBluetooth also unavailable",
                                           "Enter WiFi Setup", DialogAction::OpenAdapters);
                    return true;
                }
                if (bluetooth_item) {
                    const auto warning = cached ? std::string{} : view_model_.bluetooth_collection_warning();
                    if (warning.empty()) view_model_.marauder_menu_activate();
                    else show_confirmation(warning, "Enter BT Setup", DialogAction::OpenBluetoothAdapters);
                    return true;
                }
                const auto warning = cached ? std::string{} : view_model_.collection_warning(
                    item.action == Action::OpenTraffic ? view_model_.traffic_requirement() : item.radio);
                if (warning.empty()) view_model_.marauder_menu_activate();
                else show_confirmation(warning, "Enter Adapters", DialogAction::OpenAdapters);
            }
            else if (action == NavigationAction::Previous) view_model_.move_menu_focus(0, -1);
            else if (action == NavigationAction::Next) view_model_.move_menu_focus(0, 1);
            else if (action == NavigationAction::Back) view_model_.move_menu_focus(-1, 0);
            else if (action == NavigationAction::Primary) view_model_.move_menu_focus(1, 0);
            else return false;
            return true;
        }

        if (view_model_.current_page() == model::AppPage::Diagnostics) {
            if (action == NavigationAction::Previous) { view_model_.previous_system_info_page(); return true; }
            if (action == NavigationAction::Next) { view_model_.next_system_info_page(); return true; }
            if (action == NavigationAction::Primary) { view_model_.refresh_diagnostics(); return true; }
            if (action == NavigationAction::Details) { view_model_.toggle_system_info_details(); return true; }
        }
        if (view_model_.current_page() == model::AppPage::Updates) {
            if (action == NavigationAction::Previous) { view_model_.move_update_notes(-1); return true; }
            if (action == NavigationAction::Next) { view_model_.move_update_notes(1); return true; }
            if (key == 'd' || key == 'D') { view_model_.check_updates(); return true; }
            if (key == LV_KEY_ENTER) { view_model_.select_update(); return true; }
        }
        if (view_model_.current_page() == model::AppPage::BluetoothCapture) {
            if ((key == 'd' || key == 'D') &&
                (view_model_.bluetooth_view() == 0 || view_model_.bluetooth_view() == 2)) {
                view_model_.bluetooth_restart_scan(); return true;
            }
            if (action == NavigationAction::Previous) { view_model_.bluetooth_move(-1); return true; }
            if (action == NavigationAction::Next) { view_model_.bluetooth_move(1); return true; }
            if (key == LV_KEY_ENTER) { view_model_.bluetooth_select(); return true; }
        }
        if (view_model_.current_page() == model::AppPage::BluetoothActivity) {
            if (key == LV_KEY_ENTER) view_model_.bluetooth_start_stop();
            else if (key == 'd' || key == 'D') view_model_.bluetooth_restart_scan();
            return true;
        }
        if (view_model_.current_page() == model::AppPage::WifiChannels) {
            if (action == NavigationAction::Previous) view_model_.scroll_channel_rows(-1);
            else if (action == NavigationAction::Next) view_model_.scroll_channel_rows(1);
            else if (key == 'm' || key == 'M') view_model_.toggle_channel_view();
            else if (key == 'd' || key == 'D') view_model_.restart_channel_scan();
            else if (key == LV_KEY_ENTER) view_model_.toggle_channel_scan();
            return true;
        }
        if (view_model_.current_page() == model::AppPage::Pwnagotchi) {
            if (action == NavigationAction::Previous && view_model_.pwnagotchi_view() <= 1)
                view_model_.move_pwnagotchi(-1);
            else if (action == NavigationAction::Next && view_model_.pwnagotchi_view() <= 1)
                view_model_.move_pwnagotchi(1);
            else if (key == LV_KEY_ENTER) view_model_.pwnagotchi_select();
            else if (key == 'd' || key == 'D') view_model_.restart_pwnagotchi_scan();
            else if (key == ' ') view_model_.toggle_pwnagotchi_scan();
            return true;
        }

        if (view_model_.current_page() == model::AppPage::ReconSessions) {
            if (view_model_.recon_busy()) return true;
            if (action == NavigationAction::Previous) { view_model_.recon_move(-1); return true; }
            if (action == NavigationAction::Next) { view_model_.recon_move(1); return true; }
            if (key == LV_KEY_ENTER) { view_model_.recon_activate(); return true; }
            if ((key == 'i' || key == 'I') &&
                view_model_.recon_view() == viewmodel::BaseViewModel::ReconView::Sessions) {
                view_model_.recon_import_from_usb(); return true;
            }
            if ((key == 'r' || key == 'R') &&
                view_model_.recon_view() == viewmodel::BaseViewModel::ReconView::Sessions) {
                view_model_.show_recon_sessions_page(); return true;
            }
            if ((key == 'r' || key == 'R') &&
                view_model_.recon_view() == viewmodel::BaseViewModel::ReconView::Drives) {
                view_model_.recon_import_from_usb(); return true;
            }
            if (action == NavigationAction::Back) { view_model_.recon_back(); return true; }
            return true;
        }

        if (view_model_.current_page() == model::AppPage::PcapFiles) {
            if (view_model_.pcap_view() == viewmodel::BaseViewModel::PcapView::Devices) {
                if (view_model_.pcap_exporting() || view_model_.pcap_mounting() || view_model_.pcap_discovering())
                    return true;
                if (action == NavigationAction::Previous) { view_model_.move_pcap_device(-1); return true; }
                if (action == NavigationAction::Next) { view_model_.move_pcap_device(1); return true; }
                if (key == LV_KEY_ENTER || (action == NavigationAction::Primary && key != LV_KEY_ENTER)) {
                    view_model_.pcap_export_activate(); return true;
                }
                if (key == 'r' || key == 'R') { view_model_.refresh_pcap_devices(); return true; }
                if (key == 'o' || key == 'O') { view_model_.pcap_cycle_export_conflict(); return true; }
                return true;
            }
            if (action == NavigationAction::Previous) { view_model_.move_pcap_file(-1); return true; }
            if (action == NavigationAction::Next) { view_model_.move_pcap_file(1); return true; }
            if (key == LV_KEY_ENTER) { view_model_.toggle_pcap_details(); return true; }
            if (key == 'e' || key == 'E') { view_model_.pcap_show_export_devices(); return true; }
            if (key == 'a' || key == 'A') { view_model_.pcap_show_export_devices(true); return true; }
            if (key == LV_KEY_DEL && !view_model_.selected_pcap_name().empty()) {
                show_confirmation("Delete selected capture?", "Enter  Delete", DialogAction::DeletePcap);
                return true;
            }
        }

        if (view_model_.current_page() == model::AppPage::WardriveFiles) {
            if (view_model_.wardrive_uploading()) return true;
            if (action == NavigationAction::Previous) { view_model_.move_wardrive_file(-1); return true; }
            if (action == NavigationAction::Next) { view_model_.move_wardrive_file(1); return true; }
            if (key == LV_KEY_ENTER) { view_model_.toggle_wardrive_details(); return true; }
            if (key == 'a' || key == 'A') {
                const auto count = view_model_.pending_wardrive_count();
                if (!count) toast_->show("No pending uploads", view::widgets::ToastTone::Success, 2400);
                else show_confirmation("Upload " + std::to_string(count) + " pending items?",
                                       "Enter  Upload", DialogAction::UploadAll);
                return true;
            }
            if (view_model_.selected_wardrive_name().empty()) return true;
            if (key == LV_KEY_DEL) {
                show_confirmation("Delete selected wardrive log?", "Enter  Delete", DialogAction::DeleteWardrive);
                return true;
            }
            if (key == 'u' || key == 'U' || key == 'w' || key == 'W') {
                const bool wigle = key == 'u' || key == 'U';
                show_confirmation(wigle ? "Upload this log to WiGLE?" : "Upload this log to WDGWars?",
                                  "Enter  Upload", wigle ? DialogAction::UploadWigle : DialogAction::UploadWdg);
                return true;
            }
            if (key == 'b' || key == 'B') {
                show_confirmation("Upload this log to both?", "Enter  Upload", DialogAction::UploadBoth);
                return true;
            }
        }

        if (view_model_.current_page() == model::AppPage::PortalFiles) {
            if (view_model_.portal_mounting() || view_model_.portal_listing() || view_model_.portal_importing()) return true;
            if (action == NavigationAction::Previous) { view_model_.portal_move(-1); return true; }
            if (action == NavigationAction::Next) { view_model_.portal_move(1); return true; }
            if (key == LV_KEY_ENTER || (action == NavigationAction::Primary && key != LV_KEY_ENTER)) {
                view_model_.portal_activate(); return true;
            }
            if (action == NavigationAction::Back) {
                if (view_model_.portal_can_back()) view_model_.portal_back();
                else view_model_.show_dashboard_page();
                return true;
            }
            if (key == 'r' || key == 'R') { view_model_.refresh_portal_storage(); return true; }
            if (key == 'i' || key == 'I') {
                if (view_model_.portal_view() == viewmodel::BaseViewModel::PortalView::External)
                    view_model_.portal_import(false);
                else view_model_.portal_show_external();
                return true;
            }
            if ((key == 'a' || key == 'A') &&
                view_model_.portal_view() == viewmodel::BaseViewModel::PortalView::External) {
                view_model_.portal_import(true); return true;
            }
            if (key == LV_KEY_DEL && view_model_.portal_view() == viewmodel::BaseViewModel::PortalView::Local &&
                view_model_.portal_details()) {
                pending_portal_name_ = view_model_.selected_portal_name();
                if (!pending_portal_name_.empty())
                    show_confirmation("Delete selected portal HTML?", "Enter  Delete", DialogAction::DeletePortal);
                return true;
            }
            return true;
        }

        if (view_model_.current_page() == model::AppPage::EvilPortal) {
            if (action == NavigationAction::Previous) view_model_.evil_portal_move(-1);
            else if (action == NavigationAction::Next) view_model_.evil_portal_move(1);
            else if (action == NavigationAction::Primary) view_model_.evil_portal_activate();
            else if (action == NavigationAction::Back) view_model_.evil_portal_back();
            else return false;
            return true;
        }

        if (view_model_.current_page() == model::AppPage::PortalCredentials) {
            if (action == NavigationAction::Previous) view_model_.portal_credentials_move(-1);
            else if (action == NavigationAction::Next) view_model_.portal_credentials_move(1);
            else if (key == LV_KEY_ENTER || (action == NavigationAction::Primary && key != LV_KEY_ENTER))
                view_model_.portal_credentials_activate();
            else if (action == NavigationAction::Back) view_model_.portal_credentials_back();
            else if (key == 'r' || key == 'R') view_model_.refresh_portal_credentials();
            else if (key == 'e' || key == 'E') view_model_.portal_credentials_show_export();
            else if (key == LV_KEY_DEL && !view_model_.selected_portal_credentials_name().empty())
                show_confirmation("Delete selected portal credentials?", "Enter  Delete", DialogAction::DeletePortalCredentials);
            else return false;
            return true;
        }

        if (view_model_.current_page() == model::AppPage::CredentialImport) {
            if (view_model_.credential_import_busy()) return true;
            if (action == NavigationAction::Previous) { view_model_.credential_import_move(-1); return true; }
            if (action == NavigationAction::Next) { view_model_.credential_import_move(1); return true; }
            if (key == LV_KEY_ENTER) { view_model_.credential_import_activate(); return true; }
            if (action == NavigationAction::Back) { view_model_.credential_import_back(); return true; }
            if (key == 'r' || key == 'R') { view_model_.refresh_credential_devices(); return true; }
            if (key == 'i' || key == 'I') { view_model_.credential_import_selected(false); return true; }
            if (key == 'a' || key == 'A') { view_model_.credential_import_selected(true); return true; }
            return true;
        }

        if (view_model_.current_page() == model::AppPage::MapPacks) {
            if (view_model_.map_installing()) return true;
            if (action == NavigationAction::Previous) view_model_.move_map_pack(-1);
            else if (action == NavigationAction::Next) view_model_.move_map_pack(1);
            else if (action == NavigationAction::Back) view_model_.step_map_zoom(-1);
            else if (action == NavigationAction::Primary && key != LV_KEY_ENTER) view_model_.step_map_zoom(1);
            else if (key == LV_KEY_ENTER) view_model_.select_map_pack();
            else if (key == LV_KEY_DEL) {
                pending_map_pack_ = view_model_.map_pack_cursor();
                show_confirmation(std::string("Delete ") + platform::maps::pack(pending_map_pack_).name + " map?",
                                  "Enter  Delete", DialogAction::DeleteMap);
            }
            else return false;
            return true;
        }

        if (view_model_.current_page() == model::AppPage::GpsTool) {
            if (key == 'm' || key == 'M') view_model_.toggle_wardrive_view();
            else if (view_model_.gps_tool() == viewmodel::BaseViewModel::GpsTool::Wardrive &&
                     view_model_.wardrive_view() == 2 && action == NavigationAction::Previous)
                view_model_.scroll_wardrive_channels(-1);
            else if (view_model_.gps_tool() == viewmodel::BaseViewModel::GpsTool::Wardrive &&
                     view_model_.wardrive_view() == 2 && action == NavigationAction::Next)
                view_model_.scroll_wardrive_channels(1);
            else if (view_model_.gps_tool() == viewmodel::BaseViewModel::GpsTool::Wardrive &&
                     view_model_.wardrive_view() == 3 && action == NavigationAction::Previous)
                view_model_.scroll_wardrive_assignment_channels(-1);
            else if (view_model_.gps_tool() == viewmodel::BaseViewModel::GpsTool::Wardrive &&
                     view_model_.wardrive_view() == 3 && action == NavigationAction::Next)
                view_model_.scroll_wardrive_assignment_channels(1);
            else if (view_model_.gps_tool() == viewmodel::BaseViewModel::GpsTool::Wardrive &&
                     view_model_.wardrive_view() == 3 && action == NavigationAction::Back)
                view_model_.scroll_wardrive_assignment(-1);
            else if (view_model_.gps_tool() == viewmodel::BaseViewModel::GpsTool::Wardrive &&
                     view_model_.wardrive_view() == 3 && action == NavigationAction::Primary && key != LV_KEY_ENTER)
                view_model_.scroll_wardrive_assignment(1);
            else if (key == LV_KEY_ENTER) view_model_.toggle_gps_recording();
            return true;
        }

        if (view_model_.current_page() == model::AppPage::Geofences) {
            if (action == NavigationAction::Previous) view_model_.move_geofence(-1);
            else if (action == NavigationAction::Next) view_model_.move_geofence(1);
            else if (key == LV_KEY_ENTER) view_model_.select_geofence();
            else if (key == 'm' || key == 'M') view_model_.mark_geofence_here();
            else if (key == LV_KEY_DEL && !view_model_.geofence_details() &&
                     !view_model_.geofences()[view_model_.geofence_cursor()].name.empty())
                show_confirmation("Delete this wardrive geofence?", "Enter  Delete", DialogAction::DeleteGeofence);
            return true;
        }

        if (view_model_.current_page() == model::AppPage::RemoteId) {
            if ((key == 'd' || key == 'D') && view_model_.remote_view() == 0) {
                const auto wifi = view_model_.collection_warning(model::RadioRequirement::Monitor);
                const auto bluetooth = view_model_.bluetooth_collection_warning();
                if (wifi.empty() && bluetooth.empty()) view_model_.restart_remote_id_scan();
                else if (wifi.empty() || bluetooth.empty())
                    show_confirmation(wifi.empty() ? bluetooth + "\nRestart WiFi only?" :
                        wifi + "\nRestart Bluetooth only?",
                        "Enter Continue", DialogAction::RestartRemoteId);
                else show_confirmation(wifi + "\nBluetooth also unavailable",
                                       "Enter WiFi Setup", DialogAction::OpenAdapters);
                return true;
            }
            if (action == NavigationAction::Previous) { view_model_.remote_move(-1); return true; }
            if (action == NavigationAction::Next) { view_model_.remote_move(1); return true; }
            if (action == NavigationAction::Primary) { view_model_.remote_open_details(); return true; }
        }

        if (view_model_.current_page() == model::AppPage::RadioSetup) {
            if (action == NavigationAction::Previous) { view_model_.move_radio(-1); return true; }
            if (action == NavigationAction::Next) { view_model_.move_radio(1); return true; }
            if (key == LV_KEY_ENTER) { view_model_.toggle_radio(); return true; }
            if (action == NavigationAction::Details) { view_model_.refresh_radios(); return true; }
        }
        if (view_model_.current_page() == model::AppPage::BluetoothAdapters) {
            if (action == NavigationAction::Previous) { view_model_.move_bluetooth_adapter(-1); return true; }
            if (action == NavigationAction::Next) { view_model_.move_bluetooth_adapter(1); return true; }
            if (key == LV_KEY_ENTER) { view_model_.select_bluetooth_adapter(); return true; }
            if (action == NavigationAction::Details) { view_model_.toggle_bluetooth_adapter_details(); return true; }
        }

        if (view_model_.current_page() == model::AppPage::Adapters) {
            if (key == 'm' || key == 'M') { view_model_.toggle_monitor(); return true; }
            if (action == NavigationAction::Previous) { view_model_.previous_adapter(); return true; }
            if (action == NavigationAction::Next) { view_model_.next_adapter(); return true; }
            if (action == NavigationAction::Primary) {
                const auto& radios = view_model_.adapters();
                const auto index = view_model_.adapter_cursor();
                if (index >= radios.size()) return true;
                const auto& radio = radios[index];
                using platform::wireless::ConnectionUse;
                const auto use = platform::wireless::connection_use(radio.interface_name);
                if (use == ConnectionUse::Idle) view_model_.select_highlighted_adapter();
                else {
                    pending_adapter_ = radio.stable_id;
                    const auto message = use == ConnectionUse::Connected ? " carries WiFi" :
                        use == ConnectionUse::Hotspot ? " hosts a hotspot" : " link unknown";
                    show_confirmation(radio.interface_name + message + "\nUse this adapter?", "Enter  Use", DialogAction::SelectAdapter);
                }
                return true;
            }
            if (action == NavigationAction::Details) { view_model_.toggle_adapter_details(); return true; }
        }

        if (view_model_.current_page() == model::AppPage::Traffic &&
            (action == NavigationAction::Back || action == NavigationAction::Primary) && key != LV_KEY_ENTER) {
            if (view_model_.traffic_can_tune()) view_model_.step_traffic_channel(action == NavigationAction::Back ? -1 : 1);
            else if (view_model_.pcap_pinned_frequency())
                toast_->show("Stop target PCAP to tune", view::widgets::ToastTone::Warning, 3200);
            else {
                const auto warning = view_model_.collection_warning(model::RadioRequirement::Monitor);
                show_confirmation(warning.empty() ? "Enable monitor mode to tune channels" : warning,
                                  "Enter Adapters", DialogAction::OpenAdapters);
            }
            return true;
        }
        if (view_model_.current_page() == model::AppPage::WifiScan) {
            const auto wifi_view = view_model_.wifi_view();
            const bool raw_browsing = view_model_.raw_session() &&
                (wifi_view == 0 || wifi_view == 7 || wifi_view == 8 || wifi_view == 9);
            if (raw_browsing && (key == 'h' || key == 'H')) {
                view_model_.toggle_raw_auto_hop(); return true;
            }
            if (raw_browsing && key != LV_KEY_ENTER &&
                (action == NavigationAction::Back || action == NavigationAction::Primary)) {
                view_model_.step_raw_channel(action == NavigationAction::Back ? -1 : 1);
                return true;
            }
            if (action == NavigationAction::Previous) { view_model_.previous_wifi_scan_page(); return true; }
            if (action == NavigationAction::Next) { view_model_.next_wifi_scan_page(); return true; }
            if (action == NavigationAction::Primary && view_model_.pcap_action_selected()) {
                const bool was_recording = view_model_.pcap_active();
                const auto result = view_model_.toggle_selected_pcap_capture();
                const bool recording = view_model_.pcap_active();
                if ((!was_recording && recording) || (was_recording && !recording))
                    toast_->show(recording ? "Target PCAP recording started" : view_model_.pcap_message(),
                                 view::widgets::ToastTone::Success, 3200);
                else toast_->show(result, view::widgets::ToastTone::Error, 3200);
                return true;
            }
            if (action == NavigationAction::Primary) { view_model_.toggle_wifi_scan_details(); return true; }
            if (action == NavigationAction::Details) {
                if (view_model_.raw_session() && view_model_.wifi_view() == 7) {
                    view_model_.show_station_list(); return true;
                }
                if (view_model_.wifi_view() == 1) view_model_.advance_wifi_info_tab();
                else if (view_model_.wifi_view() == 0 || view_model_.wifi_view() == 11 || view_model_.wifi_view() == 19 ||
                         view_model_.wifi_view() == 21 ||
                         (view_model_.wifi_view() == 8 && !view_model_.raw_session())) {
                    const auto warning = view_model_.collection_warning(model::RadioRequirement::Monitor);
                    if (warning.empty()) view_model_.restart_wifi_scan();
                    else show_confirmation(warning, "Enter Adapters", DialogAction::OpenAdapters);
                }
                return true;
            }
            if (action == NavigationAction::Back) { view_model_.wifi_back(); return true; }
        }

        if (view_model_.current_page() != model::AppPage::Dashboard && action == NavigationAction::Back) {
            view_model_.show_dashboard_page();
            return true;
        }

        return false;
    }

    static bool global_key_listener(uint32_t key,
                                    const char*,
                                    bool long_pressed,
                                    void* user_data) {
        auto* controller = static_cast<ShortcutController*>(user_data);
        return controller && controller->handle_key(key, long_pressed);
    }

    viewmodel::BaseViewModel& view_model_;
    AssetManager& assets_;
    std::string pending_adapter_;
    unsigned pending_map_pack_{};
    lv_obj_t* confirmation_ = nullptr;
    std::unique_ptr<view::widgets::Toast> toast_;
    std::unique_ptr<view::widgets::HelpPopup> help_popup_;
};

#if !USE_DESKTOP
lv_display_t* init_device_display() {
#if APP_USE_DRM
    auto* display = lv_linux_drm_create();
    if (!display) {
        return nullptr;
    }

    if (lv_linux_drm_set_file(display, APP_DRM_DEVICE, APP_DRM_CONNECTOR_ID) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }

    platform::init_key_input(display);
    return display;
#else
    auto* display = lv_linux_fbdev_create();
    if (!display) {
        return nullptr;
    }

    if (lv_linux_fbdev_set_file(display, APP_FRAMEBUFFER_DEVICE) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }

    platform::init_key_input(display);
    return display;
#endif
}
#endif

} // namespace

int Application::run() {
    logger::Logger::init();
    logger::Logger::set_tag("template");

    stopping = 0;
    std::signal(SIGTERM, stop_signal);
    std::signal(SIGINT, stop_signal);
    lv_init();

    AssetManager assets;
    for (const auto& root : assets.roots()) {
        LOG_INFO("asset root: {}", root.string());
    }

    viewmodel::BaseViewModel view_model;
#if USE_DESKTOP
    DesktopSimulatorFrame simulator_frame(assets);
    auto* display = simulator_frame.display();
#else
    auto* display = init_device_display();
#endif
    if (!display) {
        LOG_ERROR("failed to initialize display");
        return 1;
    }

    auto* standard_font = assets.load_standard_font(14);
    view::apply_lvgl_theme(display,
                           true,
                           standard_font ? standard_font : LV_FONT_DEFAULT);

#if USE_DESKTOP
    simulator_frame.bind_dark_mode(view_model.dark_mode_subject());
#endif

    ScreenManager screen_manager(view_model, assets);
    screen_manager.start();
    ShortcutController shortcuts(view_model, assets);

    bool running = true;
    auto* quit_observer = lv_subject_add_observer(view_model.quit_requested_subject(),
                                                  quit_requested_observer,
                                                  &running);

    LOG_INFO("LVGL app started at {}x{}", lv_display_get_horizontal_resolution(display),
             lv_display_get_vertical_resolution(display));
    while (running && !stopping
#if USE_DESKTOP
           && simulator_frame.process_events()
#endif
    ) {
        lv_timer_handler();
        lv_delay_ms(5);
    }

    platform::reset_key_input_state();

    if (quit_observer) {
        lv_observer_remove(quit_observer);
    }
    return 0;
}

} // namespace app
