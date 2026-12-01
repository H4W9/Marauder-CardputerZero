/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "titlebar.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "asset_manager.h"
#include "bindings.h"
#include "device_status.h"
#include "theme.h"
#include "ui_const.h"

namespace view::widgets {
namespace {

constexpr uint32_t kDeviceRefreshTicks = 5;

const char* wifi_icon(int32_t strength_percent, bool connected) {
    if (!connected || strength_percent < 0) {
        return ICON_WIFI_NONE;
    }
    if (strength_percent < 35) {
        return ICON_WIFI_LOW;
    }
    if (strength_percent < 70) {
        return ICON_WIFI_MEDIUM;
    }
    return ICON_WIFI_HIGH;
}

const char* battery_icon(int32_t capacity_percent, bool charging) {
    if (charging) {
        return ICON_BAT_CHARGING;
    }
    if (capacity_percent >= 95) {
        return ICON_BAT_FULL;
    }
    if (capacity_percent >= 70) {
        return ICON_BAT_HIGH;
    }
    if (capacity_percent >= 35) {
        return ICON_BAT_MEDIUM;
    }
    if (capacity_percent >= 10) {
        return ICON_BAT_LOW;
    }
    return ICON_BAT_EMPTY;
}

void configure_label(lv_obj_t* label,
                     lv_subject_t* dark_mode_subject,
                     const lv_font_t* font,
                     int32_t width) {
    lv_obj_set_width(label, width);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    reactive::bind_theme(label, dark_mode_subject, reactive::ThemeRole::Text);
}

void set_visible(lv_obj_t* obj, bool visible) {
    if (visible) {
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
    else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

} // namespace

TitleBar::TitleBar(lv_obj_t* parent, viewmodel::BaseViewModel& view_model, app::AssetManager& assets)
    : BaseWidgets(parent), view_model_(view_model), assets_(assets) {}

TitleBar::~TitleBar() {
    if (refresh_timer_) {
        lv_timer_delete(refresh_timer_);
        refresh_timer_ = nullptr;
    }
}

void TitleBar::build() {
    if (core_obj_) {
        return;
    }

    core_obj_ = lv_obj_create(parent_);
    lv_obj_remove_style_all(core_obj_);
    lv_obj_set_size(core_obj_, LV_PCT(100), kTitleBarHeight);
    lv_obj_align(core_obj_, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_clear_flag(core_obj_, LV_OBJ_FLAG_SCROLLABLE);
    reactive::bind_theme(core_obj_, view_model_.dark_mode_subject(), reactive::ThemeRole::Bar);

    auto* title = lv_label_create(core_obj_);
    lv_label_bind_text(title, view_model_.title_subject(), nullptr);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    lv_obj_set_width(title, 73);
    const lv_font_t* title_font = assets_.load_standard_font(14);
    lv_obj_set_style_text_font(title, title_font ? title_font : &lv_font_montserrat_14, 0);
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 8, 0);
    reactive::bind_theme(title, view_model_.dark_mode_subject(), reactive::ThemeRole::Text);

    auto* status = lv_obj_create(core_obj_);
    lv_obj_remove_style_all(status);
    lv_obj_set_size(status, 245, LV_PCT(100));
    lv_obj_align(status, LV_ALIGN_RIGHT_MID, -5, 0);
    lv_obj_set_flex_flow(status, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(status, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(status, 3, 0);
    lv_obj_clear_flag(status, LV_OBJ_FLAG_SCROLLABLE);

    const lv_font_t* icon_font = assets_.load_font("Phosphor-Fill.ttf", 16);
    if (!icon_font) {
        icon_font = &lv_font_montserrat_14;
    }
    const lv_font_t* status_font =
        assets_.load_standard_font(14, app::StandardFontWeight::Regular);
    if (!status_font) {
        status_font = &lv_font_montserrat_14;
    }
    auto* gps = lv_label_create(status);
    const auto* small = assets_.load_standard_font(10);
    configure_label(gps, view_model_.dark_mode_subject(), small ? small : &lv_font_montserrat_10, 68);
    reactive::observe_obj(gps, view_model_.gps_status_subject(), [](lv_observer_t* observer, lv_subject_t* subject) {
        auto* label = static_cast<lv_obj_t*>(lv_observer_get_target(observer));
        const std::string state = lv_subject_get_string(subject);
        const auto colors = view::palette(true);
        auto ink = colors.text_disabled;
        if (state == "Fix" || state.find(" sat") != std::string::npos) ink = colors.success;
        else if (state == "Wait" || state == "No fix" || state == "No data" || state == "Busy") ink = colors.warning;
        lv_label_set_text_fmt(label, "GPS %s", state.c_str());
        lv_obj_set_style_text_color(label, ink, 0);
    }, nullptr);
    activity_label_ = lv_label_create(status);
    configure_label(activity_label_, view_model_.dark_mode_subject(), small ? small : &lv_font_montserrat_10, 30);
    lv_obj_set_style_radius(activity_label_, 3, 0);
    lv_obj_set_style_bg_opa(activity_label_, LV_OPA_20, 0);
    pcap_label_ = lv_label_create(status);
    configure_label(pcap_label_, view_model_.dark_mode_subject(), small ? small : &lv_font_montserrat_10, 48);
    lv_obj_set_style_bg_opa(pcap_label_, LV_OPA_20, 0);
    lv_obj_set_style_radius(pcap_label_, 3, 0);
    reactive::observe_obj(pcap_label_, view_model_.pcap_status_subject(), [](lv_observer_t* observer, lv_subject_t* subject) {
        auto* label = static_cast<lv_obj_t*>(lv_observer_get_target(observer));
        const char* state = lv_subject_get_string(subject);
        const auto colors = view::palette(true);
        const auto ink = state[0] == 'R' ? colors.error : state[1] == '\0' ? colors.text_disabled : colors.warning;
        lv_label_set_text(label, state);
        lv_obj_set_style_text_color(label, ink, 0);
        lv_obj_set_style_bg_color(label, ink, 0);
        lv_obj_set_style_bg_opa(label, state[1] == '\0' ? LV_OPA_TRANSP : LV_OPA_20, 0);
        set_visible(label, state[0] != '\0');
    }, nullptr);
    wifi_label_ = lv_label_create(status);
    configure_label(wifi_label_, view_model_.dark_mode_subject(), icon_font, 18);
    ethernet_label_ = lv_label_create(status);
    configure_label(ethernet_label_, view_model_.dark_mode_subject(), icon_font, 18);
    battery_icon_label_ = lv_label_create(status);
    configure_label(battery_icon_label_, view_model_.dark_mode_subject(), icon_font, 18);
    battery_percent_label_ = lv_label_create(status);
    configure_label(battery_percent_label_, view_model_.dark_mode_subject(), status_font, 40);
    time_label_ = lv_label_create(status);
    configure_label(time_label_, view_model_.dark_mode_subject(), status_font, 42);

    refresh_time();
    refresh_activity();
    reactive::observe_obj(core_obj_, view_model_.battery_display_subject(), [](lv_observer_t* observer, lv_subject_t*) {
        static_cast<TitleBar*>(lv_observer_get_user_data(observer))->refresh_device_status();
    }, this);
    refresh_timer_ = lv_timer_create(refresh_timer_cb, 1000, this);
}

void TitleBar::refresh_time() {
    const std::time_t now = std::time(nullptr);
    std::tm local_time{};
#if defined(_WIN32)
    localtime_s(&local_time, &now);
#else
    localtime_r(&now, &local_time);
#endif
    std::array<char, 6> text{};
    std::strftime(text.data(), text.size(), "%H:%M", &local_time);
    lv_label_set_text(time_label_, text.data());
}

void TitleBar::refresh_activity() {
    const auto count = view_model_.activity_count();
    set_visible(activity_label_, count != 0);
    // The idle P hint gives way to the job badge; an active recording stays visible.
    const auto* pcap = lv_subject_get_string(view_model_.pcap_status_subject());
    if (pcap && std::strcmp(pcap, "P") == 0) set_visible(pcap_label_, count == 0);
    if (!count) return;
    const char* label = count > 1 ? "2+" : view_model_.wardrive_uploading() ? "UP" :
                        view_model_.export_activity_running() ? "USB" : "MAP";
    lv_label_set_text(activity_label_, label);
    const auto ink = view::palette(view_model_.is_dark_mode()).warning;
    lv_obj_set_style_text_color(activity_label_, ink, 0);
    lv_obj_set_style_bg_color(activity_label_, ink, 0);
}

void TitleBar::refresh_device_status() {
    const auto status = platform::read_device_status();

    lv_label_set_text(wifi_label_, wifi_icon(status.wifi_strength_percent, status.wifi_connected));
    set_visible(wifi_label_, status.wifi_connected);

    lv_label_set_text(ethernet_label_, ICON_ETHERNET);
    set_visible(ethernet_label_, status.ethernet_connected);

    lv_label_set_text(battery_icon_label_,
                      battery_icon(status.battery_percent, status.battery_charging));
    const auto mode = view_model_.battery_display();
    const auto colors = view::palette(view_model_.is_dark_mode());
    const auto ink = status.battery_percent <= 20 ? colors.error :
                     status.battery_percent <= 50 ? colors.warning : colors.success;
    lv_obj_set_style_text_color(battery_icon_label_, ink, 0);
    lv_obj_set_style_text_color(battery_percent_label_, ink, 0);
    set_visible(battery_icon_label_, status.battery_present && mode != model::BatteryDisplay::Percent);
    set_visible(battery_percent_label_, status.battery_present && mode != model::BatteryDisplay::Icon);
    if (status.battery_present) {
        std::array<char, 6> percent{};
        std::snprintf(percent.data(), percent.size(), "%d%%", std::clamp(status.battery_percent, 0, 100));
        lv_label_set_text(battery_percent_label_, percent.data());
    }
}

void TitleBar::refresh_timer_cb(lv_timer_t* timer) {
    auto* title_bar = static_cast<TitleBar*>(lv_timer_get_user_data(timer));
    if (!title_bar) {
        return;
    }
    title_bar->refresh_time();
    title_bar->refresh_activity();
    if (++title_bar->refresh_tick_ >= kDeviceRefreshTicks) {
        title_bar->refresh_tick_ = 0;
        title_bar->refresh_device_status();
    }
}

} // namespace view::widgets
