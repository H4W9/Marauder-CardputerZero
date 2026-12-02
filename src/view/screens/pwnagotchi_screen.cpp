// SPDX-License-Identifier: AGPL-3.0-only
#include "pwnagotchi_screen.h"
#include "asset_manager.h"
#include "bindings.h"
#include "channel_survey.h"
#include "theme.h"
#include <algorithm>

namespace screen {
PwnagotchiScreen::PwnagotchiScreen(viewmodel::BaseViewModel& vm, app::AssetManager& assets)
    : BaseScreen(vm, assets) { init(); }

void PwnagotchiScreen::build_content(lv_obj_t* content) {
    const auto colors = view::palette(view_model().is_dark_mode());
    const auto label = [&](lv_obj_t* parent, int x, int y, int width, int size) {
        auto* object = lv_label_create(parent);
        lv_obj_set_pos(object, x, y);
        lv_obj_set_width(object, width);
        lv_label_set_long_mode(object, LV_LABEL_LONG_CLIP);
        auto* font = assets().load_standard_font(size);
        lv_obj_set_style_text_font(object, font ? font : LV_FONT_DEFAULT, 0);
        lv_obj_set_style_text_color(object, colors.text, 0);
        return object;
    };
    title_ = label(content, 8, 1, 185, 14);
    count_ = label(content, 196, 3, 116, 10);
    lv_obj_set_style_text_align(count_, LV_TEXT_ALIGN_RIGHT, 0);
    status_ = label(content, 8, 18, 304, 11);
    details_ = label(content, 11, 36, 296, 12);
    lv_label_set_long_mode(details_, LV_LABEL_LONG_WRAP);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i];
        row.box = lv_obj_create(content);
        lv_obj_remove_style_all(row.box);
        lv_obj_set_pos(row.box, 5, 29 + static_cast<int>(i) * 24);
        lv_obj_set_size(row.box, 310, 23);
        lv_obj_set_style_radius(row.box, 4, 0);
        lv_obj_set_style_bg_opa(row.box, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(row.box, 1, 0);
        lv_obj_clear_flag(row.box, LV_OBJ_FLAG_SCROLLABLE);
        row.name = label(row.box, 6, 3, 185, 12);
        row.meta = label(row.box, 192, 5, 110, 10);
        lv_obj_set_style_text_align(row.meta, LV_TEXT_ALIGN_RIGHT, 0);
    }
    fox_panel_ = std::make_unique<view::widgets::FoxHuntPanel>(content, assets());
    reactive::observe_obj(content, view_model().inventory_subject(), [](lv_observer_t* observer, lv_subject_t*) {
        static_cast<PwnagotchiScreen*>(lv_observer_get_user_data(observer))->render();
    }, this);
}
void PwnagotchiScreen::render() {
    const auto& vm = view_model();
    const auto colors = view::palette(vm.is_dark_mode());
    const auto& devices = vm.pwnagotchi_items();
    const auto view = vm.pwnagotchi_view();
    const bool actions = view == 1, detail = view == 2, fox = view == 3;
    lv_label_set_text(title_, fox ? "Pwnagotchi / fox hunt" : detail ? "Pwnagotchi / info" :
                      actions ? "Pwnagotchi / actions" : "Pwnagotchi detector");
    lv_label_set_text_fmt(count_, "%u detected", static_cast<unsigned>(devices.size()));
    lv_obj_set_style_text_color(count_, colors.primary, 0);
    const auto channel = vm.wifi_tuned_frequency();
    const std::string state = vm.scanning() ? "LIVE" : "PAUSED";
    const std::string status = !vm.wifi_error().empty() ? vm.wifi_error() :
        state + "  CH " + (channel ? std::to_string(platform::wireless::channel_number(channel)) : "--") +
        "  Beacon status";
    lv_label_set_text(status_, status.c_str());
    lv_obj_set_style_text_color(status_, vm.scanning() ? colors.success : colors.warning, 0);
    if (fox) lv_obj_add_flag(status_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(status_, LV_OBJ_FLAG_HIDDEN);
    fox_panel_->show(fox);
    if (fox && vm.pwnagotchi_cursor() < devices.size()) {
        const auto& item = devices[vm.pwnagotchi_cursor()];
        fox_panel_->render(vm.pwnagotchi_fox(), vm.screen_name(item.name),
            "Name-matched beacons", colors.primary, vm.is_dark_mode(),
            vm.scanning() && channel == static_cast<unsigned>(item.frequency_mhz),
            vm.censor_enabled(), false, vm.wifi_error());
    }
    if (detail && vm.pwnagotchi_cursor() < devices.size()) {
        const auto& item = devices[vm.pwnagotchi_cursor()];
        const auto text = vm.screen_name(item.name) + "\n" + vm.screen_mac(item.mac) +
            "  CH " + std::to_string(platform::wireless::channel_number(item.frequency_mhz)) +
            "  " + (item.has_rssi ? std::to_string(item.rssi) + " dBm" : "RSSI ?") +
            "\nPwnd " + std::to_string(item.pwnd_total) + "  Beacons " + std::to_string(item.beacons) +
            "\nUptime " + std::to_string(item.uptime_seconds) + "s  v" + item.version +
            "\nDeauth policy " + (item.deauth ? "on" : "off") + " (advertised)" +
            "\nShared beacon MAC; name is a claim";
        lv_label_set_text(details_, text.c_str());
        lv_obj_remove_flag(details_, LV_OBJ_FLAG_HIDDEN);
    } else if (devices.empty()) {
        lv_label_set_text(details_, vm.scanning() ? "Listening for Pwnagotchi beacons..." : status.c_str());
        lv_obj_remove_flag(details_, LV_OBJ_FLAG_HIDDEN);
    } else lv_obj_add_flag(details_, LV_OBJ_FLAG_HIDDEN);
    const auto first = vm.pwnagotchi_cursor() >= rows_.size() ?
        vm.pwnagotchi_cursor() - rows_.size() + 1 : 0;
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i];
        const auto index = actions ? i : first + i;
        if (detail || fox || index >= (actions ? 2u : devices.size())) {
            lv_obj_add_flag(row.box, LV_OBJ_FLAG_HIDDEN); continue;
        }
        lv_obj_remove_flag(row.box, LV_OBJ_FLAG_HIDDEN);
        if (actions) {
            lv_label_set_text(row.name, index ? "Fox hunt" : "Information");
            lv_label_set_text(row.meta, index ? "SIGNAL" : "VIEW");
        } else {
            const auto& item = devices[index];
            lv_label_set_text(row.name, vm.screen_name(item.name).c_str());
            lv_label_set_text_fmt(row.meta, "%s  %d pwnd", item.has_rssi ?
                                  std::to_string(item.rssi).c_str() : "?", item.pwnd_total);
        }
        const bool selected = index == (actions ? vm.pwnagotchi_action_cursor() : vm.pwnagotchi_cursor());
        lv_obj_set_style_bg_color(row.box, selected ? colors.button : colors.surface, 0);
        lv_obj_set_style_border_color(row.box, selected ? colors.primary : colors.border, 0);
        lv_obj_set_style_text_color(row.name, selected ? colors.primary : colors.text, 0);
    }
    set_key_guide(fox || detail ? "I Keys  Esc Actions" : actions ?
                  "F/X Choose  Enter Open  I Keys" :
                  "F/X Item  Enter Actions  I Keys");
}
}
