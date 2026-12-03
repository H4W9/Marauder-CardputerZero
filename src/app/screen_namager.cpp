/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "screen_manager.h"

#include "dashboard_screen.h"
#include "adapters_screen.h"
#include "radio_setup_screen.h"
#include "diagnostics_screen.h"
#include "activity_screen.h"
#include "wifi_scan_screen.h"
#include "traffic_screen.h"
#include "wifi_channel_screen.h"
#include "pwnagotchi_screen.h"
#include "bluetooth_activity_screen.h"
#include "pcap_files_screen.h"
#include "recon_sessions_screen.h"
#include "portal_files_screen.h"
#include "evil_portal_screen.h"
#include "portal_credentials_screen.h"
#include "remote_id_screen.h"
#include "map_packs_screen.h"
#include "gps_tool_screen.h"
#include "geofence_screen.h"
#include "bluetooth_capture_screen.h"
#include "credential_import_screen.h"
#include "updates_screen.h"

namespace app {
namespace {

void flush_requested_page_async(void* user_data) {
    auto* manager = static_cast<ScreenManager*>(user_data);
    if (manager) {
        manager->flush_requested_page();
    }
}

void current_page_observer(lv_observer_t* observer, lv_subject_t* subject) {
    auto* manager = static_cast<ScreenManager*>(lv_observer_get_target(observer));
    if (!manager) {
        return;
    }

    manager->request_page(static_cast<model::AppPage>(lv_subject_get_int(subject)));
}

} // namespace

ScreenManager::ScreenManager(viewmodel::BaseViewModel& view_model, AssetManager& assets)
    : view_model_(view_model), assets_(assets) {}

ScreenManager::~ScreenManager() {
    lv_async_call_cancel(flush_requested_page_async, this);

    if (page_observer_) {
        lv_observer_remove(page_observer_);
        page_observer_ = nullptr;
    }
}

void ScreenManager::start() {
    if (page_observer_) {
        return;
    }

    page_observer_ = lv_subject_add_observer_with_target(view_model_.current_page_subject(),
                                                         current_page_observer,
                                                         this,
                                                         nullptr);
}

void ScreenManager::show_dashboard_screen() {
    load_screen(std::make_unique<screen::DashboardScreen>(view_model_, assets_));
    loaded_page_ = model::AppPage::Dashboard;
    has_loaded_page_ = true;
}

void ScreenManager::show_adapters_screen() {
    load_screen(std::make_unique<screen::AdaptersScreen>(view_model_, assets_));
    loaded_page_ = requested_page_;
    has_loaded_page_ = true;
}

void ScreenManager::show_wifi_scan_screen() {
    load_screen(std::make_unique<screen::WifiScanScreen>(view_model_, assets_));
    loaded_page_ = model::AppPage::WifiScan;
    has_loaded_page_ = true;
}

void ScreenManager::show_diagnostics_screen() {
    load_screen(std::make_unique<screen::DiagnosticsScreen>(view_model_, assets_));
    loaded_page_ = model::AppPage::Diagnostics;
    has_loaded_page_ = true;
}

void ScreenManager::request_page(model::AppPage page) {
    requested_page_ = page;

    if (page_switch_scheduled_) {
        return;
    }

    page_switch_scheduled_ = lv_async_call(flush_requested_page_async, this) == LV_RESULT_OK;
}

void ScreenManager::flush_requested_page() {
    page_switch_scheduled_ = false;

    if (has_loaded_page_ && requested_page_ == loaded_page_) {
        return;
    }

    switch (requested_page_) {
        case model::AppPage::EvilPortal:
            load_screen(std::make_unique<screen::EvilPortalScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::PortalCredentials:
            load_screen(std::make_unique<screen::PortalCredentialsScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::Updates:
            load_screen(std::make_unique<screen::UpdatesScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::Activity:
            load_screen(std::make_unique<screen::ActivityScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::CredentialImport:
            load_screen(std::make_unique<screen::CredentialImportScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::BluetoothCapture:
            load_screen(std::make_unique<screen::BluetoothCaptureScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::BluetoothActivity:
            load_screen(std::make_unique<screen::BluetoothActivityScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::WifiChannels:
            load_screen(std::make_unique<screen::WifiChannelScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::Pwnagotchi:
            load_screen(std::make_unique<screen::PwnagotchiScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::MapPacks:
            load_screen(std::make_unique<screen::MapPacksScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::GpsTool:
            load_screen(std::make_unique<screen::GpsToolScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::Geofences:
            load_screen(std::make_unique<screen::GeofenceScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::RemoteId:
            load_screen(std::make_unique<screen::RemoteIdScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::PortalFiles:
            load_screen(std::make_unique<screen::PortalFilesScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::PcapFiles:
        case model::AppPage::WardriveFiles:
            load_screen(std::make_unique<screen::PcapFilesScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::ReconSessions:
            load_screen(std::make_unique<screen::ReconSessionsScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::Traffic:
            load_screen(std::make_unique<screen::TrafficScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::RadioSetup:
            load_screen(std::make_unique<screen::RadioSetupScreen>(view_model_, assets_));
            loaded_page_ = requested_page_;
            has_loaded_page_ = true;
            return;
        case model::AppPage::Adapters:
        case model::AppPage::BluetoothAdapters:
            show_adapters_screen();
            return;
        case model::AppPage::WifiScan:
            show_wifi_scan_screen();
            return;
        case model::AppPage::Diagnostics:
            show_diagnostics_screen();
            return;
        case model::AppPage::Dashboard:
            show_dashboard_screen();
            return;
    }
}

lv_obj_t* ScreenManager::current_screen() const {
    return current_screen_ ? current_screen_->root() : nullptr;
}

void ScreenManager::load_screen(std::unique_ptr<screen::BaseScreen> next_screen) {
    if (!next_screen || !next_screen->root()) {
        return;
    }

    lv_screen_load(next_screen->root());
    current_screen_ = std::move(next_screen);
}

} // namespace app
