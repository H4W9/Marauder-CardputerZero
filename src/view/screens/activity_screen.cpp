// SPDX-License-Identifier: AGPL-3.0-only
#include "activity_screen.h"

#include "asset_manager.h"
#include "theme.h"
#include <algorithm>
#include <cstring>
#include <string>

namespace screen {

ActivityScreen::ActivityScreen(viewmodel::BaseViewModel& model, app::AssetManager& assets)
    : BaseScreen(model, assets) { init(); }

ActivityScreen::~ActivityScreen() {
    if (timer_) lv_timer_delete(timer_);
}

void ActivityScreen::build_content(lv_obj_t* content) {
    const auto colors = view::palette(view_model().is_dark_mode());
    auto* heading = lv_label_create(content);
    lv_obj_set_pos(heading, 9, 3);
    lv_label_set_text(heading, "ACTIVITY  /  THIS SESSION");
    auto* font = assets().load_standard_font(10);
    lv_obj_set_style_text_font(heading, font ? font : &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(heading, colors.text_disabled, 0);

    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i];
        row.box = lv_obj_create(content);
        lv_obj_remove_style_all(row.box);
        lv_obj_set_pos(row.box, 6, 17 + static_cast<int>(i) * 35);
        lv_obj_set_size(row.box, 308, 33);
        lv_obj_set_style_bg_color(row.box, colors.button, 0);
        lv_obj_set_style_bg_opa(row.box, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(row.box, 1, 0);
        lv_obj_set_style_border_color(row.box, colors.border, 0);
        lv_obj_set_style_radius(row.box, 4, 0);
        auto label = [&](int x, int y, int width, int size) {
            auto* obj = lv_label_create(row.box);
            lv_obj_set_pos(obj, x, y);
            lv_obj_set_width(obj, width);
            auto* face = assets().load_standard_font(size);
            lv_obj_set_style_text_font(obj, face ? face : &lv_font_montserrat_10, 0);
            lv_label_set_long_mode(obj, LV_LABEL_LONG_DOT);
            return obj;
        };
        row.name = label(8, 3, 133, 10);
        row.progress = label(150, 3, 148, 10);
        lv_obj_set_style_text_align(row.progress, LV_TEXT_ALIGN_RIGHT, 0);
        row.result = label(8, 18, 290, 9);
        lv_label_set_long_mode(row.result, LV_LABEL_LONG_SCROLL_CIRCULAR);
        lv_obj_set_style_text_color(row.result, colors.text_disabled, 0);
    }
    set_key_guide("Esc Back");
    render();
    timer_ = lv_timer_create(refresh, 500, this);
}

void ActivityScreen::render() {
    const auto colors = view::palette(view_model().is_dark_mode());
    const auto& vm = view_model();
    const bool upload = vm.wardrive_uploading();
    const bool export_job = vm.export_activity_running();
    const bool map = vm.map_installing();
    const std::array<const char*, 3> names{"WARDRIVE UPLOAD", "PCAP EXPORT", "MAP DOWNLOAD"};
    const std::array<bool, 3> active{upload, export_job, map};
    const std::array<std::string, 3> progress{
        upload ? std::to_string(vm.wardrive_upload_percent()) + "%" : "",
        export_job ? (vm.pcap_mounting() ? "Mounting" :
                      std::to_string(vm.pcap_export_completed()) + "/" + std::to_string(vm.pcap_export_total())) : "",
        map ? (vm.map_progress_total() ? std::to_string(std::min<std::uint64_t>(100, vm.map_progress_done() * 100 / vm.map_progress_total())) + "%" : "Starting") : ""
    };
    const std::array<std::string, 3> results{
        upload ? vm.wardrive_upload_label() + "  " + vm.wardrive_upload_phase_label() : vm.last_upload_result(),
        export_job ? vm.pcap_export_current_name() : vm.last_export_result(),
        map ? (vm.map_deleting() ? "Removing map files" : "Downloading tiles") : vm.last_map_result()
    };
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i];
        lv_label_set_text(row.name, names[i]);
        lv_label_set_text(row.progress, active[i] ? progress[i].c_str() : results[i].empty() ? "IDLE" : "LAST RESULT");
        const char* detail = results[i].empty() ? "No recent result" : results[i].c_str();
        if (std::strcmp(lv_label_get_text(row.result), detail) != 0) lv_label_set_text(row.result, detail);
        lv_obj_set_style_text_color(row.name, i == 0 ? colors.success : i == 1 ? colors.info : colors.warning, 0);
        lv_obj_set_style_text_color(row.progress, active[i] ? colors.warning : colors.text_disabled, 0);
    }
}

void ActivityScreen::refresh(lv_timer_t* timer) {
    auto* screen = static_cast<ActivityScreen*>(lv_timer_get_user_data(timer));
    if (screen) screen->render();
}

} // namespace screen
