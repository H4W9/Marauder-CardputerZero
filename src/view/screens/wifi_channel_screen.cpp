// SPDX-License-Identifier: AGPL-3.0-only
#include "wifi_channel_screen.h"
#include "asset_manager.h"
#include "channel_survey.h"
#include "theme.h"
#include <algorithm>
#include <string>

namespace screen {
WifiChannelScreen::WifiChannelScreen(viewmodel::BaseViewModel& vm, app::AssetManager& assets)
    : BaseScreen(vm, assets) { init(); }
WifiChannelScreen::~WifiChannelScreen() { if (timer_) lv_timer_delete(timer_); }

void WifiChannelScreen::build_content(lv_obj_t* content) {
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
    title_ = label(content, 8, 1, 193, 14);
    meta_ = label(content, 202, 3, 110, 10);
    lv_obj_set_style_text_align(meta_, LV_TEXT_ALIGN_RIGHT, 0);
    status_ = label(content, 8, 17, 304, 10);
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
        row.name = label(row.box, 6, 3, 84, 12);
        row.bar = lv_obj_create(row.box);
        lv_obj_remove_style_all(row.bar);
        lv_obj_set_pos(row.bar, 91, 8);
        lv_obj_set_size(row.bar, 1, 7);
        lv_obj_set_style_radius(row.bar, 3, 0);
        lv_obj_set_style_bg_opa(row.bar, LV_OPA_COVER, 0);
        row.value = label(row.box, 177, 4, 125, 10);
        lv_obj_set_style_text_align(row.value, LV_TEXT_ALIGN_RIGHT, 0);
    }
    timer_ = lv_timer_create([](lv_timer_t* timer) {
        static_cast<WifiChannelScreen*>(lv_timer_get_user_data(timer))->render();
    }, 250, this);
    render();
}
void WifiChannelScreen::render() {
    const auto& vm = view_model();
    const auto colors = view::palette(vm.is_dark_mode());
    const auto channels = vm.channel_activity();
    const bool summary = vm.channel_summary();
    uint64_t total{};
    unsigned peak{};
    for (const auto& item : channels) {
        total += item.frames;
        peak = std::max(peak, item.last_rate);
    }
    lv_label_set_text(title_, summary ? "Channel summary" : "Channel analyzer");
    lv_label_set_text_fmt(meta_, "%llu frames", static_cast<unsigned long long>(total));
    lv_obj_set_style_text_color(meta_, colors.info, 0);
    const auto tuned = vm.wifi_tuned_frequency();
    const auto state = vm.scanning() ? "LIVE" : "PAUSED";
    const std::string status = !vm.wifi_error().empty() ? vm.wifi_error() :
        std::string(state) + "  CH " + (tuned ? std::to_string(platform::wireless::channel_number(tuned)) : "--") +
        (summary ? "  B beacon  P probe  D data" : "  Last tuned rate, pkt/s");
    lv_label_set_text(status_, status.c_str());
    lv_obj_set_style_text_color(status_, vm.scanning() ? colors.success : colors.warning, 0);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i];
        const auto index = vm.channel_row_offset() + i;
        if (index >= channels.size()) { lv_obj_add_flag(row.box, LV_OBJ_FLAG_HIDDEN); continue; }
        lv_obj_remove_flag(row.box, LV_OBJ_FLAG_HIDDEN);
        const auto& item = channels[index];
        const auto band = item.mhz < 3000 ? "2.4" : item.mhz < 5925 ? "5" : "6";
        lv_label_set_text_fmt(row.name, "CH %u  %s", platform::wireless::channel_number(item.mhz), band);
        const auto metric = summary ?
            std::to_string(item.frames) + "  B" + std::to_string(item.beacons) +
            " P" + std::to_string(item.probes) + " D" + std::to_string(item.data) :
            std::to_string(item.last_rate) + " pkt/s  " + std::to_string(item.frames);
        lv_label_set_text(row.value, metric.c_str());
        const auto width = summary ? total ? static_cast<int>(82 * item.frames / total) : 1 :
            peak ? static_cast<int>(82 * item.last_rate / peak) : 1;
        lv_obj_set_width(row.bar, std::max(1, width));
        const auto active = item.mhz == tuned && vm.scanning();
        lv_obj_set_style_bg_color(row.box, active ? colors.button : colors.surface, 0);
        lv_obj_set_style_border_color(row.box, active ? colors.info : colors.border, 0);
        lv_obj_set_style_bg_color(row.bar, active ? colors.success : colors.info, 0);
        lv_obj_set_style_text_color(row.name, active ? colors.success : colors.text, 0);
    }
    set_key_guide("F/X Rows  M View  Enter Run/Stop  I Keys");
}
}
