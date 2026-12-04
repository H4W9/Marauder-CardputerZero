/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "base_model.h"
#include "censor_text.h"
#include "fox_hunt.h"
#include "marauder_menu.h"
#include "display_format.h"
#include "system_info_model.h"
#include "system_diagnostics.h"
#include "subjects.h"

#include "lvgl.h"

#include "wireless_adapters.h"
#include "wardrive_channels.h"
#include "wireless_scan.h"
#include "radio_power.h"
#include "ble_classify.h"
#include "raw_wifi.h"
#include "channel_activity.h"
#include "pwnagotchi_wifi.h"
#include "pineapple_wifi.h"
#include "deauth_attack.h"
#include "csa_attack.h"
#include "remote_id_wifi.h"
#include "remote_id_ble.h"
#include "pcap_capture.h"
#include "gps_log.h"
#include "wardrive_files.h"
#include "map_packs.h"
#include "portal_storage.h"
#include "evil_portal.h"
#include "recon_session.h"
#include "app_update.h"

#include <algorithm>
#include <atomic>
#include <array>
#include <cstddef>
#include <mutex>
#include <future>
#include "recon_list.h"
#include <chrono>
#include <thread>
#include <unordered_set>
#include <unordered_map>
#include <memory>
#include <set>
#include <vector>
#include <deque>

namespace viewmodel {

class BaseViewModel {
public:
    enum class FoxTarget { None, AccessPoint, Station, Aircraft, Pineapple };
    struct WardriveSighting {
        bool bluetooth{};
        std::string name, address;
    };
    struct WardriveMapPoint {
        int32_t latitude_e7{}, longitude_e7{};
        bool bluetooth{};
        bool break_before{};
    };
    struct WardriveRadioAssignment {
        std::string interface_name;
        std::string product;
        std::vector<unsigned> frequencies;
    };
    BaseViewModel();
    ~BaseViewModel();

    BaseViewModel(const BaseViewModel&) = delete;
    BaseViewModel& operator=(const BaseViewModel&) = delete;

    lv_subject_t* title_subject();
    lv_subject_t* dark_mode_subject();
    lv_subject_t* current_page_subject();
    lv_subject_t* marauder_menu_generation_subject();
    lv_subject_t* dashboard_summary_subject();
    lv_subject_t* diagnostics_detail_subject();
    lv_subject_t* diagnostics_generation_subject();
    lv_subject_t* adapter_detail_subject();
    lv_subject_t* wifi_scan_subject();
    lv_subject_t* quit_requested_subject();
    lv_subject_t* pcap_status_subject() { return pcap_status_.native(); }
    bool pcap_active() const { return pcap_capture_.active(); }
    std::string toggle_pcap_capture();
    std::string toggle_selected_pcap_capture();
    bool pcap_action_selected() const {
        return (wifi_view_ == 4 && wifi_operation_index_ == 5) ||
               (wifi_view_ == 5 && wifi_operation_index_ == 3) ||
               (wifi_view_ == 12 && pineapple_action_cursor_ == 3);
    }
    bool pcap_recording_target(platform::pcap::Scope scope, const std::string& mac) const {
        const auto& filter = pcap_capture_.filter();
        return pcap_capture_.active() && filter.scope == scope && filter.mac == mac;
    }
    void show_pcap_files_page();
    enum class ReconView { Sessions, Categories, Items, Information, Drives, UsbFiles };
    void show_recon_sessions_page();
    std::string save_recon_session();
    void recon_import_from_usb();
    void recon_move(int direction);
    void recon_activate();
    void recon_back();
    bool recon_busy() const { return recon_job_.valid(); }
    int recon_import_phase() const { return recon_progress_->phase; }
    unsigned recon_import_percent() const {
        const auto total = recon_progress_->total.load();
        return total ? static_cast<unsigned>(std::min<std::uint64_t>(100,
            recon_progress_->done.load() * 100 / total)) : 0;
    }
    ReconView recon_view() const { return recon_view_; }
    lv_subject_t* recon_subject() { return recon_generation_.native(); }
    const auto& recon_files() const { return recon_files_; }
    const auto& recon_session() const { return recon_session_; }
    const auto& recon_usb_devices() const { return recon_usb_devices_; }
    const auto& recon_usb_files() const { return recon_usb_files_; }
    const auto& recon_message() const { return recon_message_; }
    std::size_t recon_cursor() const { return recon_cursor_; }
    std::size_t recon_category() const { return recon_category_; }
    std::size_t recon_item_cursor() const { return recon_item_cursor_; }
    void refresh_pcap_files();
    void move_pcap_file(int direction);
    void toggle_pcap_details();
    const auto& pcap_files() const { return pcap_files_; }
    std::size_t pcap_cursor() const { return pcap_cursor_; }
    bool pcap_details() const { return pcap_details_; }
    const auto& pcap_message() const { return pcap_message_; }
    lv_subject_t* pcap_files_subject() { return pcap_files_generation_.native(); }
    std::string selected_pcap_name() const;
    std::string delete_selected_pcap();
    enum class PcapView { Files, Devices };
    void pcap_show_export_devices(bool all = false);
    void pcap_cycle_export_conflict();
    void refresh_pcap_devices(bool clear_message = true);
    void move_pcap_device(int direction);
    void pcap_export_activate();
    void pcap_export_back();
    void pcap_cancel_export();
    PcapView pcap_view() const { return pcap_view_; }
    const auto& pcap_devices() const { return pcap_devices_; }
    std::size_t pcap_device_cursor() const { return pcap_device_cursor_; }
    bool pcap_exporting() const { return pcap_export_job_.valid(); }
    bool pcap_export_all() const { return pcap_export_all_; }
    platform::portal::PcapConflict pcap_export_conflict() const { return pcap_export_conflict_; }
    std::size_t pcap_export_total() const { return pcap_export_files_.size(); }
    std::size_t pcap_export_completed() const { return pcap_export_progress_.completed.load(); }
    std::size_t pcap_export_skipped() const { return pcap_export_progress_.skipped.load(); }
    std::uint64_t pcap_export_bytes() const {
        return pcap_export_progress_.bytes.load() + pcap_export_progress_.inflight_bytes.load();
    }
    std::uint64_t pcap_export_total_bytes() const;
    std::string pcap_export_current_name() const;
    bool pcap_mounting() const { return pcap_mount_job_.valid(); }
    bool pcap_discovering() const { return pcap_devices_job_.valid(); }
    bool pcap_storage_busy() const {
        return pcap_devices_job_.valid() || pcap_mount_job_.valid() || pcap_export_job_.valid();
    }
    void show_wardrive_files_page();
    void refresh_wardrive_files();
    void move_wardrive_file(int direction);
    void toggle_wardrive_details();
    std::string selected_wardrive_name() const;
    std::string delete_selected_wardrive();
    std::string upload_selected_wardrive(const std::string& service);
    std::string upload_pending_wardrive();
    std::size_t pending_wardrive_count() const;
    bool wardrive_uploading() const { return wardrive_upload_job_.valid(); }
    bool export_activity_running() const { return pcap_mount_job_.valid() || pcap_export_job_.valid(); }
    unsigned activity_count() const { return unsigned(wardrive_uploading()) + unsigned(export_activity_running()) + unsigned(map_installing()); }
    const std::string& last_upload_result() const { return last_upload_result_; }
    const std::string& last_export_result() const { return last_export_result_; }
    const std::string& last_map_result() const { return last_map_result_; }
    std::size_t wardrive_upload_current() const { return wardrive_upload_index_.load(); }
    std::size_t wardrive_upload_total() const { return wardrive_upload_tasks_.size(); }
    unsigned wardrive_upload_percent() const;
    std::string wardrive_upload_label() const;
    std::string wardrive_upload_phase_label() const;
    const auto& wardrive_files() const { return wardrive_files_; }
    std::size_t wardrive_cursor() const { return wardrive_cursor_; }
    bool wardrive_details() const { return wardrive_details_; }
    const auto& wardrive_message() const { return wardrive_message_; }
    lv_subject_t* wardrive_files_subject() { return wardrive_files_generation_.native(); }

    enum class PortalView { Local, Devices, External };
    void show_portal_files_page();
    void refresh_portal_storage();
    void portal_move(int direction);
    void portal_activate();
    void portal_back();
    void portal_show_external();
    void portal_import(bool all);
    void portal_cancel_import();
    std::string selected_portal_name() const;
    std::string delete_portal(const std::string& name);
    PortalView portal_view() const { return portal_view_; }
    bool portal_details() const { return portal_details_; }
    bool portal_can_back() const { return portal_details_ || portal_view_ != PortalView::Local; }
    const auto& portal_local_files() const { return portal_local_files_; }
    const auto& portal_mounts() const { return portal_mounts_; }
    const auto& portal_external_files() const { return portal_external_files_; }
    const auto& portal_selected() const { return portal_selected_; }
    std::size_t portal_cursor() const { return portal_cursor_; }
    const std::string& portal_message() const { return portal_message_; }
    bool portal_summary() const { return portal_summary_; }
    bool portal_importing() const { return portal_import_job_.valid(); }
    bool portal_mounting() const { return portal_mount_job_.valid(); }
    bool portal_listing() const { return portal_list_job_.valid(); }
    std::size_t portal_import_done() const { return portal_import_done_.load(); }
    std::size_t portal_import_total() const { return portal_import_total_; }
    lv_subject_t* portal_files_subject() { return portal_files_generation_.native(); }

    enum class EvilPortalView { Source, Ssid, Security, Channel, Html, Review, Live, LiveDetail };
    void show_evil_portal_page(std::size_t target = static_cast<std::size_t>(-1));
    void evil_portal_move(int direction);
    void evil_portal_activate();
    void evil_portal_back();
    void evil_portal_key(uint32_t key);
    bool evil_portal_editing() const { return evil_portal_editing_; }
    EvilPortalView evil_portal_view() const { return evil_portal_view_; }
    std::size_t evil_portal_cursor() const { return evil_portal_cursor_; }
    const std::string& evil_portal_ssid() const { return evil_portal_ssid_; }
    const std::string& evil_portal_password() const { return evil_portal_password_; }
    int evil_portal_channel() const { return evil_portal_channel_; }
    const auto& evil_portal_html() const { return evil_portal_html_; }
    const auto& evil_portal_networks() const { return evil_portal_networks_; }
    std::string evil_portal_html_name() const { return evil_portal_html_path_.filename().string(); }
    const auto& evil_portal_channels() const { return evil_portal_channels_; }
    const auto& evil_portal_events() const { return evil_portal_events_; }
    std::size_t evil_portal_capture_count() const { return evil_portal_capture_count_; }
    std::size_t evil_portal_connected_clients() const { return evil_portal_connected_clients_; }
    std::size_t evil_portal_detail_page() const { return evil_portal_detail_page_; }
    std::string evil_portal_submission_detail() const;
    const std::string& evil_portal_message() const { return evil_portal_message_; }
    bool evil_portal_active() const { return evil_portal_session_.active(); }
    lv_subject_t* evil_portal_subject() { return evil_portal_generation_.native(); }

    enum class PortalCredentialView { Files, Entries, Detail, Devices };
    void show_portal_credentials_page();
    void refresh_portal_credentials();
    void portal_credentials_move(int direction);
    void portal_credentials_activate();
    void portal_credentials_back();
    void portal_credentials_show_export();
    std::string delete_selected_portal_credentials();
    std::string selected_portal_credentials_name() const;
    PortalCredentialView portal_credentials_view() const { return portal_credentials_view_; }
    const auto& portal_credential_files() const { return portal_credential_files_; }
    const auto& portal_credential_entries() const { return portal_credential_entries_; }
    const auto& portal_credential_mounts() const { return portal_credential_mounts_; }
    std::size_t portal_credentials_cursor() const { return portal_credentials_cursor_; }
    std::size_t portal_credentials_detail_page() const { return portal_credentials_detail_page_; }
    std::string portal_credentials_submission_detail() const;
    bool portal_credentials_busy() const {
        return portal_credentials_read_job_.valid() || portal_credentials_export_job_.valid();
    }
    const std::string& portal_credentials_message() const { return portal_credentials_message_; }
    lv_subject_t* portal_credentials_subject() { return portal_credentials_generation_.native(); }

    enum class CredentialImportView { Instructions, Devices, Fields };
    void show_credential_import_page();
    void refresh_credential_devices();
    void credential_import_move(int direction);
    void credential_import_activate();
    void credential_import_back();
    void credential_import_selected(bool all);
    CredentialImportView credential_import_view() const { return credential_import_view_; }
    const auto& credential_import_devices() const { return credential_import_devices_; }
    const auto& credential_import_fields() const { return credential_import_fields_; }
    const auto& credential_import_marked() const { return credential_import_marked_; }
    std::size_t credential_import_cursor() const { return credential_import_cursor_; }
    const std::string& credential_import_message() const { return credential_import_message_; }
    bool credential_import_busy() const {
        return credential_devices_job_.valid() || credential_mount_job_.valid() ||
               credential_inspect_job_.valid() || credential_import_job_.valid();
    }
    lv_subject_t* credential_import_subject() { return credential_import_generation_.native(); }

    bool is_dark_mode() const;
    bool censor_enabled() const { return model_.censor_enabled(); }
    std::string screen_name(const std::string& value) const {
        return censor_enabled() ? model::censor::name(value) : value;
    }
    std::string screen_ssid(const std::string& raw) const {
        return format::escape_bytes_for_display(censor_enabled() ? model::censor::name(raw) : raw);
    }
    std::string screen_mac(const std::string& value) const {
        return censor_enabled() ? model::censor::mac(value) : value;
    }
    std::string screen_identifier(const std::string& value) const {
        return format::escape_bytes_for_display(
            censor_enabled() ? model::censor::identifier(value) : value);
    }
    std::string screen_coordinate(const std::string& value) const {
        return censor_enabled() ? model::censor::coordinate(value) : value;
    }
    std::string screen_capture_name(const std::string& value) const {
        return format::escape_bytes_for_display(
            censor_enabled() ? model::censor::capture_name(value) : value);
    }
    std::string screen_text(const std::string& value) const {
        return censor_enabled() ? model::censor::macs_in_text(value) : value;
    }
    std::string screen_secret(const std::string& value) const {
        if (censor_enabled() && !value.empty()) return "********";
        std::string safe = value;
        for (auto& byte : safe)
            if (static_cast<unsigned char>(byte) < 32 || byte == 127) byte = ' ';
        return safe;
    }
    std::string screen_secret_bytes(const std::string& value) const {
        return censor_enabled() && !value.empty() ? "********" : format::escape_bytes_for_display(value);
    }
    std::string screen_field(const std::string& value) const {
        return format::escape_bytes_for_display(value);
    }
    model::AppPage current_page() const;
    void show_dashboard_page();
    void show_diagnostics_page();
    void show_adapters_page();
    void show_wifi_scan_page();
    void show_raw_capture_page();
    void show_channel_page(bool summary);
    void toggle_channel_view();
    bool channel_summary() const { return channel_summary_; }
    void scroll_channel_rows(int direction);
    std::size_t channel_row_offset() const { return channel_row_offset_; }
    std::vector<platform::wireless::ChannelActivity> channel_activity() const {
        return channel_activity_.snapshot(lv_tick_get());
    }
    void restart_channel_scan();
    void toggle_channel_scan();
    void show_pwnagotchi_page();
    void move_pwnagotchi(int direction);
    void pwnagotchi_select();
    void pwnagotchi_back();
    void restart_pwnagotchi_scan();
    void toggle_pwnagotchi_scan();
    bool pwnagotchi_detail() const { return pwnagotchi_view_ == 2; }
    unsigned pwnagotchi_view() const { return pwnagotchi_view_; }
    std::size_t pwnagotchi_action_cursor() const { return pwnagotchi_action_cursor_; }
    const model::FoxHunt& pwnagotchi_fox() const { return pwnagotchi_fox_; }
    std::size_t pwnagotchi_cursor() const { return pwnagotchi_cursor_; }
    const auto& pwnagotchi_items() const { return pwnagotchi_items_; }
    void show_bluetooth_activity_page();
    struct BluetoothRecord {
        platform::BluetoothObservation observation;
        platform::ble::Classification classification;
        uint64_t sightings{};
        uint32_t last_seen{};
    };
    void show_bluetooth_page(uint32_t filter, bool device_list = false);
    void show_bluetooth_adapters_page();
    void move_bluetooth_adapter(int direction);
    void select_bluetooth_adapter();
    std::vector<std::size_t> bluetooth_adapter_indices() const;
    std::size_t bluetooth_adapter_cursor() const { return bluetooth_radio_cursor_; }
    bool bluetooth_adapter_details_open() const { return bluetooth_adapter_details_expanded_; }
    void toggle_bluetooth_adapter_details();
    const std::string& selected_bluetooth_id() const { return model_.selected_bluetooth_id(); }
    void bluetooth_start_stop();
    void bluetooth_restart_scan();
    void bluetooth_toggle_builder();
    void bluetooth_show_filters();
    void bluetooth_show_devices();
    void bluetooth_move(int direction);
    void bluetooth_select();
    void bluetooth_back();
    unsigned bluetooth_view() const { return bluetooth_view_; }
    bool bluetooth_running() const { return bluetooth_hci_session_.ready() && bluetooth_session_.active(); }
    bool bluetooth_starting() const { return bluetooth_hci_session_.active() && !bluetooth_hci_session_.ready(); }
    const std::string& bluetooth_adapter_name() const { return bluetooth_adapter_name_; }
    bool bluetooth_builder() const { return bluetooth_builder_; }
    uint32_t bluetooth_filter() const { return bluetooth_filter_; }
    std::size_t bluetooth_cursor() const { return bluetooth_cursor_; }
    std::size_t bluetooth_filter_cursor() const { return bluetooth_filter_cursor_; }
    std::size_t bluetooth_action_cursor() const { return bluetooth_action_cursor_; }
    uint64_t bluetooth_total() const { return bluetooth_total_; }
    std::size_t bluetooth_feed_offset() const { return bluetooth_feed_offset_; }
    const std::string& bluetooth_status() const { return bluetooth_status_; }
    const std::deque<BluetoothRecord>& bluetooth_feed() const { return bluetooth_feed_; }
    const std::vector<BluetoothRecord>& bluetooth_devices() const { return bluetooth_devices_; }
    const std::string& bluetooth_search() const { return bluetooth_search_; }
    bool bluetooth_search_editing() const { return bluetooth_search_editing_; }
    model::ReconSort bluetooth_sort() const { return bluetooth_sort_; }
    bool bluetooth_list_full() const { return bluetooth_devices_.size() == 512; }
    void bluetooth_begin_search();
    void bluetooth_search_key(uint32_t key);
    void bluetooth_cycle_sort();
    std::vector<std::size_t> bluetooth_visible_indices() const;
    const BluetoothRecord* bluetooth_selected() const;
    const model::FoxHunt& bluetooth_fox() const { return bluetooth_fox_; }
    lv_subject_t* bluetooth_subject() { return bluetooth_generation_.native(); }
    void show_remote_id_page();
    void restart_remote_id_scan();
    void show_map_packs_page();
    void move_map_pack(int direction);
    void select_map_pack();
    void step_map_zoom(int direction);
    void cancel_map_download();
    void delete_map_pack(unsigned index);
    unsigned map_pack_cursor() const { return map_pack_cursor_; }
    unsigned map_pack() const { return model_.map_pack(); }
    unsigned map_zoom() const { return model_.current_page() == model::AppPage::MapPacks ? map_preview_zoom_ : model_.map_zoom(); }
    std::uint64_t map_local_estimate() const {
        int32_t lat{}, lon{};
        return remote_position(lat, lon) ? platform::maps::local_estimate(lat, lon, map_preview_zoom_) : 0;
    }
    std::uint64_t map_area_estimate() const { return platform::maps::area_estimate(map_pack_cursor_, map_preview_zoom_); }
    bool map_installing() const { return map_job_.valid(); }
    bool map_deleting() const { return map_deleting_; }
    std::uint64_t map_progress_done() const { return map_progress_.done.load(); }
    std::uint64_t map_progress_total() const { return map_progress_.total.load(); }
    bool map_progress_bytes() const { return map_download_pack_ < 2; }
    unsigned map_storage_revision() const { return map_storage_revision_; }
    const std::string& map_message() const { return map_message_; }
    lv_subject_t* map_subject() { return map_generation_.native(); }
    void show_pineapple_page();
    enum class GpsTool { Info, Wardrive, Track };
    void show_geofences_page();
    void move_geofence(int direction);
    void select_geofence();
    void mark_geofence_here();
    void geofence_key(uint32_t key);
    void geofence_back();
    bool delete_selected_geofence();
    bool geofence_editing() const { return geofence_editing_; }
    bool geofence_details() const { return geofence_details_; }
    std::size_t geofence_cursor() const { return geofence_cursor_; }
    std::size_t geofence_field() const { return geofence_field_; }
    const auto& geofences() const { return model_.geofences(); }
    const auto& geofence_fields() const { return geofence_fields_; }
    bool geofence_enabled_draft() const { return geofence_enabled_draft_; }
    const std::string& geofence_message() const { return geofence_message_; }
    lv_subject_t* geofence_subject() { return geofence_generation_.native(); }
    std::optional<model::GeofenceHit> current_geofence() const;
    std::string geofence_status_label() const;
    void show_gps_tool(GpsTool tool);
    void toggle_gps_recording();
    GpsTool gps_tool() const { return gps_tool_; }
    bool gps_recording() const { return gps_log_.active(); }
    std::size_t gps_record_count() const { return gps_log_.count(); }
    std::size_t bluetooth_record_count() const { return gps_log_.bluetooth_count(); }
    std::size_t bluetooth_observed_count() const { return bluetooth_seen_.size(); }
    std::size_t wardrive_wifi_count() const { return wardrive_channels_.size(); }
    std::vector<platform::wireless::WardriveChannel> wardrive_channel_distribution() const {
        return wardrive_channels_.distribution();
    }
    const std::deque<WardriveSighting>& wardrive_sightings() const { return wardrive_sightings_; }
    const std::deque<WardriveMapPoint>& wardrive_route() const { return wardrive_route_; }
    const std::deque<WardriveMapPoint>& wardrive_map_points() const { return wardrive_map_points_; }
    unsigned wardrive_view() const { return wardrive_view_; }
    void toggle_wardrive_view();
    void scroll_wardrive_channels(int direction);
    std::size_t wardrive_channel_offset() const { return wardrive_channel_offset_; }
    std::vector<WardriveRadioAssignment> wardrive_radio_assignments() const;
    void scroll_wardrive_assignment(int direction);
    void scroll_wardrive_assignment_channels(int direction);
    std::size_t wardrive_assignment_index() const;
    std::size_t wardrive_assignment_channel_page() const;
    bool bluetooth_scanning() const { return bluetooth_session_.active(); }
    const std::string& gps_tool_message() const { return gps_tool_message_; }
    const std::string& gps_file_name() const { return gps_file_name_; }
    const std::string& gps_receiver_id() const { return gps_id_; }
    std::string gps_receiver_name() const;
    lv_subject_t* gps_tool_subject() { return gps_tool_generation_.native(); }
    const auto& pineapple_items() const { return pineapple_items_; }
    std::size_t pineapple_cursor() const { return pineapple_cursor_; }
    std::size_t pineapple_action_cursor() const { return pineapple_action_cursor_; }
    bool pineapple_session() const { return pineapple_session_; }
    std::size_t remote_count() const { return remote_store_.size(); }
    const RemoteIdRecord* remote_record(std::size_t index) const { return remote_store_.at(index); }
    std::size_t remote_cursor() const { return remote_cursor_; }
    bool remote_details() const { return remote_view_ != 0; }
    int remote_view() const { return remote_view_; }
    std::size_t remote_operation_cursor() const { return remote_operation_cursor_; }
    const std::string& remote_message() const { return remote_message_; }
    bool remote_ble_active() const { return bluetooth_session_.active() && bluetooth_hci_session_.active(); }
    bool remote_wifi_active() const { return wifi_scan_running_; }
    unsigned remote_detail_tab() const { return remote_detail_tab_; }
    bool remote_position(int32_t& lat_e7, int32_t& lon_e7) const { return gps_session_.position(lat_e7, lon_e7); }
    void remote_move(int direction);
    void remote_open_details();
    void remote_back();
    const model::FoxHunt& fox_hunt() const { return fox_hunt_; }
    FoxTarget fox_target() const { return fox_target_; }
    const std::string& fox_label() const { return fox_label_; }
    const std::string& fox_vendor() const { return fox_vendor_; }
    const auto& wifi_items() const { return wifi_networks_; }
    size_t wifi_cursor() const { return wifi_scan_detail_index_; }
    std::vector<std::size_t> wifi_visible_indices() const;
    std::size_t wifi_visible_cursor(const std::vector<std::size_t>& order) const;
    const std::string& wifi_search() const { return wifi_search_; }
    bool wifi_search_editing() const { return wifi_search_editing_; }
    model::ReconSort wifi_sort() const { return wifi_sort_; }
    bool wifi_list_full() const { return wifi_networks_.size() == 512; }
    void wifi_begin_search();
    void wifi_search_key(uint32_t key);
    void wifi_cycle_sort();
    const auto& wifi_error() const { return wifi_scan_error_; }
    void step_traffic_channel(int direction) { traffic_step_ += direction; }
    model::RadioRequirement traffic_requirement() const {
        return model_.traffic_monitor_source() ? model::RadioRequirement::Monitor : model::RadioRequirement::Selected;
    }
    bool traffic_monitor_source() const { return model_.traffic_monitor_source(); }
    bool traffic_can_tune() const {
        return !pcap_pinned_frequency() && !monitor_job_.valid() && !monitor_owner_.empty() &&
               monitor_owner_ == model_.selected_adapter_id() &&
               collection_warning(model::RadioRequirement::Monitor).empty();
    }
    unsigned pcap_pinned_frequency() const {
        const auto& filter = pcap_capture_.filter();
        return pcap_capture_.active() && filter.scope != platform::pcap::Scope::All ?
            static_cast<unsigned>(filter.frequency_mhz) : 0;
    }
    std::string tune_traffic_channel(unsigned mhz) {
        const auto warning = collection_warning(model::RadioRequirement::Monitor);
        if (!warning.empty()) return warning;
        return monitor_session_for(model_.selected_adapter_id()).tune(mhz);
    }
    int take_traffic_step() { int step = traffic_step_; traffic_step_ = 0; return step; }
    bool scanning() const { return wifi_scan_running_; }
    lv_subject_t* inventory_subject() { return inventory_generation_.native(); }
    void toggle_page();
    const char* marauder_menu_title() const;
    std::size_t marauder_menu_item_count() const;
    const model::MarauderMenuItem& marauder_menu_item(std::size_t index) const;
    std::size_t marauder_menu_selected_index() const;
    bool marauder_menu_at_root() const;
    bool marauder_menu_can_go_back() const;
    void move_menu_focus(int dx, int dy);
    std::size_t menu_columns() const { return marauder_menu_.columns(); }
    model::BatteryDisplay battery_display() const { return model_.battery_display(); }
    lv_subject_t* battery_display_subject() { return battery_display_subject_.native(); }
    bool editing_credential() const { return credential_open_; }
    const auto& credential_prompt() const { return credential_prompt_; }
    std::size_t credential_length() const { return credential_input_.size(); }
    void credential_key(uint32_t key);
    std::string collection_warning(model::RadioRequirement requirement) const;
    std::string bluetooth_collection_warning() const;
    std::string wardrive_wifi_warning() const;
    bool bluetooth_cached(uint32_t filter, bool device_list) const;
    void marauder_menu_activate();
    bool marauder_menu_back();
    void refresh_diagnostics();
    void previous_system_info_page();
    void next_system_info_page();
    void toggle_system_info_details();
    void show_updates_page();
    void check_updates();
    void select_update();
    void move_update_notes(int direction);
    bool update_busy() const { return update_job_.valid(); }
    bool update_confirming() const { return update_confirm_; }
    const platform::update::Result& update_result() const { return update_result_; }
    std::string update_notes_window() const;
    lv_subject_t* update_subject() { return update_generation_.native(); }
    const auto& adapter_error() const { return adapter_error_; }
    const auto& adapters() const { return adapters_; }
    std::size_t adapter_cursor() const { return highlighted_adapter_; }
    bool adapter_details_open() const { return adapter_details_expanded_; }
    const std::string& selected_radio_id() const { return model_.selected_adapter_id(); }
    bool screenshots_in_documents() const { return model_.screenshots_in_documents(); }
    std::string setting_value(model::MarauderMenuAction action) const;
    const char* settings_message() const;
    lv_subject_t* gps_status_subject() { return gps_status_.native(); }
    void refresh_radios();
    void move_radio(int direction);
    void toggle_radio();
    const auto& radios() const { return radio_list_.devices; }
    const auto& radio_message() const { return radio_list_.message; }
    std::size_t radio_cursor() const { return radio_cursor_; }
    bool radio_busy() const { return radio_job_.valid(); }
    void refresh_adapters();
    void toggle_monitor();
    bool monitor_busy() const { return monitor_job_.valid() || monitor_restore_job_.valid(); }
    void previous_adapter();
    void next_adapter();
    void select_highlighted_adapter();
    void toggle_adapter_details();
    bool wifi_details_open() const { return wifi_scan_details_expanded_; }
    int wifi_view() const { return wifi_view_; }
    int wifi_info_tab() const { return wifi_info_tab_; }
    size_t wifi_client_cursor() const { return wifi_client_index_; }
    size_t wifi_operation_cursor() const { return wifi_operation_index_; }
    size_t deauth_target_cursor() const { return deauth_target_cursor_; }
    const auto& deauth_selected() const { return deauth_selected_; }
    const auto& deauth_stations() const { return deauth_station_macs_; }
    auto deauth_scope() const { return deauth_scope_; }
    size_t deauth_selected_count() const {
        return static_cast<size_t>(std::count(deauth_selected_.begin(), deauth_selected_.end(), true));
    }
    const auto& deauth_message() const { return deauth_message_; }
    const auto& deauth_plan() const { return deauth_plan_; }
    bool deauth_sent() const { return deauth_sent_; }
    size_t csa_cursor() const { return csa_cursor_; }
    const auto& csa_selected() const { return csa_selected_; }
    size_t csa_selected_count() const {
        return static_cast<size_t>(std::count(csa_selected_.begin(), csa_selected_.end(), true));
    }
    const auto& csa_plan() const { return csa_plan_; }
    const auto& csa_message() const { return csa_message_; }
    bool csa_sent() const { return csa_sent_; }
    const auto& wifi_feed_frames() const { return wifi_feed_frames_; }
    size_t wifi_feed_offset() const { return wifi_feed_offset_; }
    uint64_t wifi_feed_count() const { return wifi_feed_count_; }
    const auto& raw_feed_frames() const { return raw_feed_frames_; }
    size_t raw_feed_offset() const { return raw_feed_offset_; }
    uint64_t raw_feed_count() const { return raw_frames_seen_; }
    bool list_builder_active() const { return wifi_list_builder_; }
    bool raw_session() const { return raw_session_; }
    bool raw_auto_hop() const { return raw_auto_hop_; }
    const auto& stations() const { return stations_; }
    size_t station_cursor() const { return station_cursor_; }
    bool station_global_action() const { return station_global_action_; }
    int wifi_feed_frequency() const { return wifi_feed_frequency_; }
    const auto& probe_requests() const { return probe_requests_; }
    size_t probe_request_cursor() const { return probe_request_cursor_; }
    uint32_t raw_filter_mask() const { return raw_filter_mask_; }
    size_t raw_filter_cursor() const { return raw_filter_cursor_; }
    uint64_t raw_displayed_count() const { return raw_displayed_count_; }
    void toggle_list_builder();
    void toggle_raw_auto_hop();
    void step_raw_channel(int direction);
    void show_station_list();
    void show_station_inventory_page();
    void show_probe_requests_page();
    void show_raw_filters();
    const auto& wifi_feed_target() const { return wifi_feed_target_; }
    bool wifi_feed_station() const { return wifi_feed_station_; }
    unsigned wifi_tuned_frequency() const {
        return wardrive_session_ ? wardrive_tuned_frequency_.load() : wifi_tuned_frequency_;
    }
    unsigned wardrive_active_radios() const { return wardrive_active_radios_.load(); }
    void wifi_back();
    void advance_wifi_info_tab();
    bool system_details_open() const { return system_info_.details_expanded(); }
    void start_wifi_scan(bool clear_results = false);
    void restart_wifi_scan();
    void previous_wifi_scan_page();
    void next_wifi_scan_page();
    void toggle_wifi_scan_details();
    unsigned reserve_mib() const { return model_.reserve_mib(); }
    bool wake_display();
    void request_quit();

private:
    bool credential_open_{false};
    bool clear_credential_{false};
    model::Credential credential_field_{};
    std::string credential_input_, credential_prompt_;
    void publish_navigation();
    void publish_adapter_detail();
    void refresh_pending_monitor_status();
    void publish_diagnostics();
    void publish_wifi_scan();
    void publish_remote();
    void show_deauth_page();
    void open_deauth_targets();
    void prepare_deauth(platform::wireless::DeauthScope scope, std::size_t station = static_cast<std::size_t>(-1));
    void execute_deauth();
    void show_csa_page();
    void prepare_csa(bool all_observed);
    void prepare_csa_target();
    void execute_csa();
    void finish_remote_observations(std::vector<platform::remote_id::Packet>& incoming);
    void finish_pineapple_observations(std::vector<platform::wireless::PineappleObservation>& incoming);
    void finish_wifi_scan_if_ready();
    bool resume_wifi_capture_for_target(int return_view);
    bool begin_wifi_fox_hunt(bool station);
    bool begin_global_station_fox_hunt();
    bool begin_pineapple_fox_hunt();
    void begin_remote_fox_hunt();
    void stop_wifi_capture();
    void start_wardrive_capture(bool clear_results);
    void run_wardrive_capture(std::vector<platform::wireless::AdapterInfo> adapters,
                              std::string selected_id,
                              std::unordered_map<std::string, platform::MonitorSession*> active_sessions,
                              bool all_idle, unsigned dwell_ms, unsigned priority);
    std::string start_pcap_capture(platform::pcap::Filter filter);
    void advance_wifi_channel();
    static void wifi_scan_timer_cb(lv_timer_t* timer);

    void update_gps_status();
    void sync_gps_rows();
    reactive::StringSubject<16> gps_status_{"Off"};
    platform::MonitorSession& monitor_session_for(const std::string& stable_id);
    std::unordered_map<std::string, std::unique_ptr<platform::MonitorSession>> monitor_sessions_;
    std::set<std::string> active_monitor_ids_;
    std::future<std::vector<std::string>> monitor_restore_job_;
    std::future<std::string> monitor_job_;
    std::string monitor_owner_;
    std::string monitor_pending_id_;
    std::string monitor_pending_name_;
    bool monitor_target_on_{};
    uint32_t monitor_started_tick_{};
    uint32_t monitor_status_tick_{};
    platform::GpsSession gps_session_;
    platform::BluetoothSession bluetooth_session_;
    platform::BluetoothHciSession bluetooth_hci_session_;
    reactive::IntSubject bluetooth_generation_{0};
    std::deque<BluetoothRecord> bluetooth_feed_;
    std::vector<BluetoothRecord> bluetooth_devices_;
    std::unordered_map<std::string, std::size_t> bluetooth_index_;
    std::string bluetooth_adapter_id_;
    std::string bluetooth_adapter_name_;
    unsigned bluetooth_hci_retries_{};
    std::size_t bluetooth_radio_cursor_{};
    bool bluetooth_adapter_details_expanded_{};
    const platform::RadioDevice* collection_bluetooth_radio() const;
    model::FoxHunt bluetooth_fox_;
    uint32_t bluetooth_filter_{};
    uint64_t bluetooth_total_{};
    unsigned bluetooth_view_{}; // 0 feed, 1 filters, 2 devices, 3 actions, 4 information, 5 fox hunt
    std::size_t bluetooth_cursor_{}, bluetooth_filter_cursor_{}, bluetooth_action_cursor_{};
    std::size_t bluetooth_action_record_{static_cast<std::size_t>(-1)};
    model::ReconSort bluetooth_sort_{model::ReconSort::Seen};
    std::string bluetooth_search_, bluetooth_search_backup_;
    bool bluetooth_search_editing_{};
    std::size_t bluetooth_feed_offset_{};
    bool bluetooth_builder_{};
    std::string bluetooth_status_;
    void update_bluetooth_capture();
    void update_remote_bluetooth();
    std::unordered_set<std::string> bluetooth_seen_;
    std::size_t geofence_cursor_{}, geofence_field_{};
    bool geofence_details_{}, geofence_editing_{}, geofence_enabled_draft_{true};
    std::array<std::string, 4> geofence_fields_{};
    std::string geofence_input_backup_, geofence_message_;
    reactive::IntSubject geofence_generation_{0};
    mutable bool geofence_cache_valid_{};
    mutable int32_t geofence_cache_lat_{}, geofence_cache_lon_{};
    mutable std::optional<model::GeofenceHit> geofence_cache_;
    std::optional<model::GeofenceHit> geofence_at(int32_t lat, int32_t lon) const;
    bool geofence_blocks(int32_t lat, int32_t lon) const {
        const auto hit = geofence_at(lat, lon);
        return hit && hit->inside;
    }
    platform::wireless::WardriveChannels wardrive_channels_;
    std::deque<WardriveSighting> wardrive_sightings_;
    std::deque<WardriveMapPoint> wardrive_route_, wardrive_map_points_;
    bool wardrive_route_gap_{true};
    std::unordered_set<std::string> wardrive_plotted_;
    unsigned wardrive_view_{};
    std::size_t wardrive_channel_offset_{};
    std::size_t wardrive_assignment_index_{};
    std::size_t wardrive_assignment_channel_page_{};
    mutable std::mutex wardrive_plan_mutex_;
    std::vector<WardriveRadioAssignment> wardrive_radio_assignments_;
    std::string gps_id_, radio_session_;
    platform::gps::Log gps_log_;
    GpsTool gps_tool_{GpsTool::Info};
    bool wardrive_session_{};
    std::string gps_tool_message_, gps_file_name_, bluetooth_message_;
    uint32_t gps_sample_tick_{};
    reactive::IntSubject gps_tool_generation_{0};
    void update_gps_tool();
    void add_wardrive_sighting(bool bluetooth, const std::string& name, const std::string& address);
    void add_wardrive_map_point(bool bluetooth, const std::string& address, int32_t lat, int32_t lon);
    void finish_radio_setting();
    void load_radios(std::string key, bool enabled);
    std::future<platform::RadioInventory> radio_job_;
    platform::RadioInventory radio_list_;
    std::size_t radio_cursor_{0};
    std::string resource_message_, pending_uuid_, pending_network_;
    std::future<std::string> map_job_;
    platform::maps::Progress map_progress_;
    reactive::IntSubject map_generation_{0};
    std::string map_message_;
    std::string last_upload_result_, last_export_result_, last_map_result_;
    bool map_deleting_{false};
    unsigned map_storage_revision_{};
    uint32_t map_progress_tick_{};
    unsigned map_pack_cursor_{};
    unsigned map_download_pack_{};
    unsigned map_preview_zoom_{6}, map_download_zoom_{6};
    int original_light_{-1}, light_max_{0}, before_dim_{-1};
    bool changed_light_{false};
    uint32_t activity_tick_{};
    bool set_light(int value);
    void idle_display();
    void choose_upload_policy();
    std::string start_wardrive_upload(std::vector<std::pair<std::string, std::string>> tasks);
    void check_credentials(const std::string& service);
    std::string resource_error_;
    model::BaseModel model_;
    model::MarauderMenuModel marauder_menu_;
    reactive::StringSubject<32> title_subject_;
    reactive::BoolSubject dark_mode_subject_;
    reactive::IntSubject current_page_subject_;
    reactive::IntSubject battery_display_subject_;
    reactive::IntSubject marauder_menu_generation_subject_;
    reactive::StringSubject<768> dashboard_summary_subject_;
    reactive::StringSubject<6144> diagnostics_detail_subject_;
    reactive::IntSubject diagnostics_generation_subject_;
    reactive::StringSubject<2048> adapter_detail_subject_;
    reactive::StringSubject<2048> wifi_scan_subject_;
    reactive::BoolSubject quit_requested_subject_;
    reactive::StringSubject<12> pcap_status_{"P"};
    reactive::IntSubject pcap_files_generation_{0};
    reactive::IntSubject recon_generation_{0};
    ReconView recon_view_{ReconView::Sessions};
    std::vector<platform::recon::File> recon_files_;
    platform::recon::Session recon_session_;
    std::vector<platform::portal::UsbMount> recon_usb_devices_;
    std::vector<platform::recon::ExternalFile> recon_usb_files_;
    std::size_t recon_cursor_{}, recon_category_{}, recon_item_cursor_{}, recon_usb_cursor_{};
    std::string recon_message_;
    enum class ReconJobKind { None, Devices, Mount, Import };
    struct ReconJobResult {
        bool ok{};
        std::string message;
        std::vector<platform::portal::UsbMount> devices;
        std::vector<platform::recon::ExternalFile> files;
        platform::recon::Session session;
    };
    ReconJobKind recon_job_kind_{ReconJobKind::None};
    std::future<ReconJobResult> recon_job_;
    std::shared_ptr<platform::recon::ImportProgress> recon_progress_{
        std::make_shared<platform::recon::ImportProgress>()};
    platform::pcap::Capture pcap_capture_;
    std::vector<platform::pcap::FileInfo> pcap_files_;
    std::size_t pcap_cursor_{};
    bool pcap_details_{};
    std::string pcap_message_;
    PcapView pcap_view_{PcapView::Files};
    std::vector<platform::portal::UsbMount> pcap_devices_;
    std::size_t pcap_device_cursor_{};
    std::vector<platform::pcap::FileInfo> pcap_export_files_;
    bool pcap_export_all_{};
    platform::portal::PcapConflict pcap_export_conflict_{platform::portal::PcapConflict::Skip};
    struct PcapExportProgress {
        std::atomic<std::size_t> completed{0}, skipped{0};
        std::atomic<std::uint64_t> bytes{0}, inflight_bytes{0};
    } pcap_export_progress_;
    std::shared_ptr<std::atomic<bool>> pcap_export_cancel_{std::make_shared<std::atomic<bool>>(false)};
    std::future<std::vector<platform::portal::UsbMount>> pcap_devices_job_;
    std::future<std::pair<platform::portal::Result, platform::portal::UsbMount>> pcap_mount_job_;
    std::future<platform::portal::Result> pcap_export_job_;
    uint32_t pcap_device_refresh_tick_{};
    bool pcap_export_result_visible_{};
    reactive::IntSubject wardrive_files_generation_{0};
    std::vector<platform::wardrive::FileInfo> wardrive_files_;
    std::size_t wardrive_cursor_{};
    bool wardrive_details_{};
    std::string wardrive_message_;
    std::future<std::string> wardrive_upload_job_;
    std::vector<std::pair<std::string, std::string>> wardrive_upload_tasks_;
    platform::wardrive::Progress wardrive_progress_;
    std::atomic<std::size_t> wardrive_upload_index_{0};
    std::future<platform::wardrive::Result> credential_check_job_;
    std::string credential_check_service_;
    std::string wigle_check_{"Not checked"}, wdg_check_{"Not checked"};
    uint32_t wardrive_progress_tick_{};
    reactive::IntSubject portal_files_generation_{0};
    std::vector<platform::portal::HtmlFile> portal_local_files_;
    std::vector<platform::portal::UsbMount> portal_mounts_;
    std::vector<platform::portal::HtmlFile> portal_external_files_;
    std::vector<bool> portal_selected_;
    PortalView portal_view_{PortalView::Local};
    std::size_t portal_cursor_{};
    std::size_t portal_mount_cursor_{};
    bool portal_details_{};
    bool portal_summary_{};
    std::string portal_message_;
    std::future<std::string> portal_import_job_;
    std::future<std::pair<platform::portal::Result, platform::portal::UsbMount>> portal_mount_job_;
    std::future<platform::portal::HtmlListResult> portal_list_job_;
    std::atomic<bool> portal_import_cancel_{false};
    std::atomic<std::size_t> portal_import_done_{0};
    std::size_t portal_import_total_{};
    uint32_t portal_refresh_tick_{};
    void start_portal_listing();
    bool prepare_evil_portal_radio(const platform::wireless::AdapterInfo& adapter);
    std::string restore_evil_portal_monitor();
    std::string stop_evil_portal_and_restore_monitor();
    platform::evil_portal::Session evil_portal_session_;
    reactive::IntSubject evil_portal_generation_{0};
    EvilPortalView evil_portal_view_{EvilPortalView::Source};
    std::size_t evil_portal_cursor_{};
    std::string evil_portal_ssid_, evil_portal_password_, evil_portal_message_;
    int evil_portal_channel_{6};
    std::vector<int> evil_portal_channels_;
    std::vector<platform::portal::HtmlFile> evil_portal_html_;
    std::vector<platform::wireless::WifiNetwork> evil_portal_networks_;
    std::filesystem::path evil_portal_html_path_;
    bool evil_portal_editing_{};
    bool evil_portal_from_ap_{};
    std::deque<platform::evil_portal::Event> evil_portal_events_;
    std::size_t evil_portal_capture_count_{};
    std::size_t evil_portal_connected_clients_{};
    std::size_t evil_portal_detail_page_{};
    bool evil_portal_live_follow_{true};
    std::string evil_portal_restore_monitor_id_, evil_portal_restore_monitor_name_;
    reactive::IntSubject portal_credentials_generation_{0};
    PortalCredentialView portal_credentials_view_{PortalCredentialView::Files};
    std::vector<platform::portal::CredentialCaptureFile> portal_credential_files_;
    std::vector<platform::portal::CredentialCaptureEntry> portal_credential_entries_;
    std::vector<platform::portal::UsbMount> portal_credential_mounts_;
    std::size_t portal_credentials_cursor_{};
    std::size_t portal_credentials_detail_page_{};
    std::string portal_credentials_message_, portal_credentials_selected_name_;
    std::future<platform::portal::CredentialCaptureReadResult> portal_credentials_read_job_;
    std::future<platform::portal::Result> portal_credentials_export_job_;
    std::shared_ptr<std::atomic<bool>> portal_credentials_cancel_{
        std::make_shared<std::atomic<bool>>(false)};
    reactive::IntSubject credential_import_generation_{0};
    CredentialImportView credential_import_view_{CredentialImportView::Devices};
    std::vector<platform::portal::UsbMount> credential_import_devices_;
    std::array<platform::portal::CredentialFieldStatus, 3> credential_import_fields_{};
    std::array<bool, 3> credential_import_marked_{};
    std::size_t credential_import_cursor_{};
    std::size_t credential_import_device_cursor_{};
    std::uint32_t credential_import_found_mask_{};
    std::uint32_t credential_import_pending_mask_{};
    std::string credential_import_message_;
    std::future<std::vector<platform::portal::UsbMount>> credential_devices_job_;
    std::future<std::pair<platform::portal::Result, platform::portal::UsbMount>> credential_mount_job_;
    std::future<platform::portal::CredentialInspectResult> credential_inspect_job_;
    std::future<platform::portal::CredentialImportResult> credential_import_job_;
    void start_credential_inspection();
    model::SystemInfoModel system_info_;
    platform::update::Result update_result_;
    std::future<platform::update::Result> update_job_;
    reactive::IntSubject update_generation_{0};
    std::size_t update_note_offset_{};
    bool update_confirm_{};
    bool update_installing_{};
    platform::diagnostics::Snapshot diagnostics_snapshot_;
    std::vector<platform::wireless::AdapterInfo> adapters_;
    std::string adapter_error_;
    std::size_t highlighted_adapter_{0};
    bool adapter_details_expanded_{false};
    std::vector<platform::wireless::WifiNetwork> wifi_networks_;
    reactive::IntSubject inventory_generation_{0};
    int traffic_step_{};
    std::string wifi_scan_interface_;
    std::string wifi_scan_error_;
    std::size_t wifi_scan_detail_index_{0};
    model::ReconSort wifi_sort_{model::ReconSort::Seen};
    std::string wifi_search_, wifi_search_backup_;
    bool wifi_search_editing_{};
    bool wifi_scan_details_expanded_{false};
    int wifi_view_{0};
    int wifi_info_tab_{0};
    std::size_t wifi_client_index_{};
    std::size_t wifi_operation_index_{};
    std::size_t deauth_target_cursor_{};
    std::vector<bool> deauth_selected_;
    std::vector<std::string> deauth_station_macs_;
    platform::wireless::DeauthScope deauth_scope_{platform::wireless::DeauthScope::SelectedStations};
    platform::wireless::DeauthPlan deauth_plan_;
    std::string deauth_message_;
    bool deauth_sent_{};
    bool deauth_entry_{};
    bool deauth_from_station_{};
    std::size_t csa_cursor_{};
    std::vector<bool> csa_selected_;
    platform::wireless::CsaPlan csa_plan_;
    std::string csa_message_;
    bool csa_sent_{};
    bool csa_entry_{};
    bool csa_from_operations_{};
    std::string wifi_feed_target_;
    int wifi_feed_frequency_{};
    bool wifi_feed_station_{};
    std::deque<platform::wireless::FrameSummary> wifi_feed_frames_;
    std::deque<platform::wireless::FrameSummary> raw_feed_frames_;
    std::size_t wifi_feed_offset_{};
    std::size_t raw_feed_offset_{};
    uint64_t wifi_feed_count_{};
    std::atomic<uint64_t> raw_frames_seen_{0};
    std::atomic<bool> wifi_list_builder_{true};
    bool raw_session_{};
    bool channel_session_{}, channel_summary_{}, pwnagotchi_session_{};
    unsigned pwnagotchi_view_{}; // 0 devices, 1 actions, 2 information, 3 fox hunt
    std::size_t channel_row_offset_{}, pwnagotchi_cursor_{}, pwnagotchi_action_cursor_{};
    model::FoxHunt pwnagotchi_fox_;
    platform::wireless::ChannelActivityStore channel_activity_;
    std::vector<platform::wireless::PwnagotchiObservation> pwnagotchi_items_;
    bool raw_auto_hop_{};
    std::size_t raw_channel_index_{};
    bool remote_session_{};
    bool pineapple_session_{};
    platform::wireless::PineappleBehaviorTracker pineapple_tracker_;
    std::vector<platform::wireless::PineappleObservation> pineapple_items_;
    std::size_t pineapple_cursor_{};
    std::size_t pineapple_action_cursor_{};
    uint32_t pineapple_ui_tick_{};
    std::array<RemoteIdRecord, 32> remote_storage_{};
    RemoteIdStore remote_store_{remote_storage_.data(), remote_storage_.size()};
    std::size_t remote_cursor_{};
    int remote_view_{}; // 0 map, 1 operations, 2 information, 3 fox hunt
    std::size_t remote_operation_cursor_{};
    std::string remote_message_;
    unsigned remote_detail_tab_{};
    model::FoxHunt fox_hunt_;
    FoxTarget fox_target_{FoxTarget::None};
    std::string fox_label_, fox_vendor_;
    uint32_t fox_ui_tick_{};
    bool station_global_action_{};
    bool station_inventory_entry_{};
    std::vector<platform::wireless::StationRecord> stations_;
    size_t station_cursor_{};
    std::vector<platform::wireless::ProbeRequestRecord> probe_requests_;
    size_t probe_request_cursor_{};
    uint32_t raw_filter_mask_{};
    size_t raw_filter_cursor_{};
    uint64_t raw_displayed_count_{};
    std::atomic<bool> wifi_capture_stop_{false};
    std::atomic<bool> wifi_capture_failed_{false};
    std::atomic<bool> wifi_scan_running_{false};
    std::mutex wifi_scan_mutex_;
    std::vector<platform::wireless::FrameObservation> incoming_frames_;
    std::vector<platform::wireless::FrameSummary> incoming_summaries_;
    std::vector<platform::remote_id::Packet> incoming_remote_;
    std::vector<platform::wireless::PineappleObservation> incoming_pineapple_;
    std::vector<platform::wireless::ProbeRequestObservation> incoming_probe_requests_;
    std::vector<platform::wireless::PwnagotchiObservation> incoming_pwnagotchi_;
    std::unordered_map<unsigned, platform::wireless::ChannelActivity> incoming_channel_counts_;
    std::thread wifi_scan_thread_;
    std::vector<unsigned> wifi_frequencies_;
    std::vector<unsigned> remote_scan_frequencies_;
    std::size_t remote_hop_index_{};
    std::future<std::string> wifi_hop_job_;
    std::size_t wifi_hop_index_{};
    unsigned wifi_tuned_frequency_{};
    std::atomic<unsigned> wardrive_tuned_frequency_{0};
    std::atomic<unsigned> wardrive_active_radios_{0};
    unsigned wifi_tune_failed_frequency_{};
    uint32_t wifi_hop_tick_{};
    lv_timer_t* wifi_scan_timer_{nullptr};
};

} // namespace viewmodel
