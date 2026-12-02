// SPDX-License-Identifier: AGPL-3.0-only
#include "bluetooth_activity_screen.h"
#include "asset_manager.h"
#include "theme.h"
#include <algorithm>
#include <cmath>

namespace screen {
BluetoothActivityScreen::BluetoothActivityScreen(viewmodel::BaseViewModel& vm, app::AssetManager& assets)
    : BaseScreen(vm, assets) { init(); }
BluetoothActivityScreen::~BluetoothActivityScreen() { if (timer_) lv_timer_delete(timer_); }

void BluetoothActivityScreen::build_content(lv_obj_t* content) {
    const auto colors = view::palette(view_model().is_dark_mode());
    const auto label = [&](int x, int y, int width, int size) {
        auto* object = lv_label_create(content);
        lv_obj_set_pos(object, x, y);
        lv_obj_set_width(object, width);
        lv_label_set_long_mode(object, LV_LABEL_LONG_CLIP);
        auto* font = assets().load_standard_font(size);
        lv_obj_set_style_text_font(object, font ? font : LV_FONT_DEFAULT, 0);
        lv_obj_set_style_text_color(object, colors.text, 0);
        return object;
    };
    title_ = label(9, 1, 220, 14);
    status_ = label(220, 4, 92, 10);
    lv_obj_set_style_text_align(status_, LV_TEXT_ALIGN_RIGHT, 0);
    rate_ = label(10, 20, 180, 27);
    lv_obj_set_style_text_color(rate_, colors.info, 0);
    meta_ = label(181, 31, 131, 11);
    lv_obj_set_style_text_align(meta_, LV_TEXT_ALIGN_RIGHT, 0);
    for (std::size_t i = 0; i < bars_.size(); ++i) {
        auto* bar = bars_[i] = lv_obj_create(content);
        lv_obj_remove_style_all(bar);
        lv_obj_set_pos(bar, 10 + static_cast<int>(i) * 10, 101);
        lv_obj_set_size(bar, 8, 1);
        lv_obj_set_style_bg_color(bar, colors.info, 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    }
    last_ = label(9, 105, 303, 10);
    previous_total_ = view_model().bluetooth_total();
    previous_tick_ = lv_tick_get();
    timer_ = lv_timer_create([](lv_timer_t* timer) {
        static_cast<BluetoothActivityScreen*>(lv_timer_get_user_data(timer))->sample();
    }, 250, this);
    sample();
}
void BluetoothActivityScreen::sample() {
    const auto& vm = view_model();
    const auto colors = view::palette(vm.is_dark_mode());
    lv_label_set_text(title_, "Bluetooth activity");
    lv_label_set_text(status_, vm.bluetooth_running() ? "LIVE" : vm.bluetooth_starting() ? "STARTING" : "PAUSED");
    lv_obj_set_style_text_color(status_, vm.bluetooth_running() ? colors.success : colors.warning, 0);
    const auto now = lv_tick_get();
    const auto total = vm.bluetooth_total();
    const auto elapsed = lv_tick_elaps(previous_tick_);
    if (elapsed < 200) return;
    const auto rate = total >= previous_total_ ?
        static_cast<unsigned>((total - previous_total_) * 1000 / elapsed) : 0;
    previous_total_ = total;
    previous_tick_ = now;
    peak_ = std::max(peak_, rate);
    std::rotate(history_.begin(), history_.begin() + 1, history_.end());
    history_.back() = rate;
    const auto scale = std::max(1.0, *std::max_element(history_.begin(), history_.end()));
    for (std::size_t i = 0; i < bars_.size(); ++i) {
        const auto height = std::max(1, static_cast<int>(48 * history_[i] / scale));
        lv_obj_set_height(bars_[i], height);
        lv_obj_set_y(bars_[i], 102 - height);
    }
    lv_label_set_text_fmt(rate_, "%u /s", rate);
    lv_label_set_text_fmt(meta_, "%llu reports  peak %u",
                          static_cast<unsigned long long>(total), peak_);
    if (!vm.bluetooth_feed().empty()) {
        const auto& recent = vm.bluetooth_feed().back();
        lv_label_set_text(last_, ("Last  " + vm.screen_name(recent.observation.name.empty() ?
            recent.classification.type : recent.observation.name) + "  " +
            std::to_string(recent.observation.rssi) + " dBm").c_str());
    } else lv_label_set_text(last_, vm.bluetooth_status().c_str());
    set_key_guide("Enter Pause/Run  D Restart  Esc Back");
}
}
