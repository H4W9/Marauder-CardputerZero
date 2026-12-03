// SPDX-License-Identifier: AGPL-3.0-only
#include "geofence_screen.h"
#include "asset_manager.h"
#include "bindings.h"
#include "theme.h"
#include <algorithm>

namespace screen {
GeofenceScreen::GeofenceScreen(viewmodel::BaseViewModel& vm, app::AssetManager& assets)
    : BaseScreen(vm, assets) { init(); }

void GeofenceScreen::build_content(lv_obj_t* content) {
    const auto colors = view::palette(view_model().is_dark_mode());
    const auto label = [&](lv_obj_t* parent, int x, int y, int width, int size) {
        auto* item = lv_label_create(parent);
        lv_obj_set_pos(item, x, y);
        lv_obj_set_width(item, width);
        lv_label_set_long_mode(item, LV_LABEL_LONG_DOT);
        auto* font = assets().load_standard_font(size);
        lv_obj_set_style_text_font(item, font ? font : LV_FONT_DEFAULT, 0);
        lv_obj_set_style_text_color(item, colors.text, 0);
        return item;
    };
    title_ = label(content, 8, 1, 210, 14);
    count_ = label(content, 227, 3, 85, 10);
    lv_obj_set_style_text_align(count_, LV_TEXT_ALIGN_RIGHT, 0);
    message_ = label(content, 8, 18, 304, 10);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i];
        row.box = lv_obj_create(content);
        lv_obj_remove_style_all(row.box);
        lv_obj_set_pos(row.box, 5, 29 + static_cast<int>(i) * 23);
        lv_obj_set_size(row.box, 310, 22);
        lv_obj_set_style_radius(row.box, 4, 0);
        lv_obj_set_style_bg_opa(row.box, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(row.box, 1, 0);
        lv_obj_clear_flag(row.box, LV_OBJ_FLAG_SCROLLABLE);
        row.name = label(row.box, 6, 3, 114, 11);
        row.value = label(row.box, 123, 4, 179, 10);
        lv_obj_set_style_text_align(row.value, LV_TEXT_ALIGN_RIGHT, 0);
    }
    reactive::observe_obj(content, view_model().geofence_subject(), [](lv_observer_t* observer, lv_subject_t*) {
        static_cast<GeofenceScreen*>(lv_observer_get_user_data(observer))->render();
    }, this);
    render();
}

void GeofenceScreen::render() {
    auto& vm = view_model();
    const auto colors = view::palette(vm.is_dark_mode());
    const bool details = vm.geofence_details();
    const auto& fences = vm.geofences();
    const auto count = std::count_if(fences.begin(), fences.end(), [](const auto& fence) {
        return model::valid_geofence(fence);
    });
    lv_label_set_text(title_, details ? "Geofence / edit" : "Wardrive geofences");
    lv_label_set_text_fmt(count_, "%zu/%zu", static_cast<std::size_t>(count), model::kMaxGeofences);
    lv_obj_set_style_text_color(count_, colors.info, 0);
    lv_label_set_text(message_, vm.geofence_message().empty() ?
        (details ? "Radius 0.01-10.00 mi  |  Save below" : "Inside enabled zones: logging paused") :
        vm.geofence_message().c_str());
    lv_obj_set_style_text_color(message_, vm.geofence_message().empty() ? colors.text_disabled : colors.warning, 0);
    const std::size_t cursor = details ? vm.geofence_field() : vm.geofence_cursor();
    const std::size_t first = cursor >= rows_.size() ? cursor - rows_.size() + 1 : 0;
    static const char* fields[] = {"Name", "Latitude", "Longitude", "Radius mi", "Enabled", "Save"};
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto& row = rows_[i];
        const auto index = first + i;
        if (index >= (details ? 6 : fences.size())) {
            lv_obj_add_flag(row.box, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(row.box, LV_OBJ_FLAG_HIDDEN);
        std::string name, value;
        if (details) {
            name = fields[index];
            if (index < 4) {
                value = vm.geofence_fields()[index];
                if (index == 0) value = vm.screen_name(value);
                else if (index == 1 || index == 2)
                    value = vm.screen_coordinate(value);
                if (vm.geofence_editing() && index == cursor) value += "_";
            } else value = index == 4 ? (vm.geofence_enabled_draft() ? "ON" : "OFF") : "Enter to save";
        } else {
            const auto& fence = fences[index];
            name = std::to_string(index + 1) + "  " +
                (fence.name.empty() ? "Empty slot" : vm.screen_name(fence.name));
            if (!fence.name.empty())
                value = std::string(fence.enabled ? "ON  " : "OFF  ") +
                    model::geofence_distance_label(fence.radius_feet);
            else value = "Enter to configure";
        }
        lv_label_set_text(row.name, name.c_str());
        lv_label_set_text(row.value, value.c_str());
        const bool selected = index == cursor;
        lv_obj_set_style_bg_color(row.box, selected ? colors.button : colors.surface, 0);
        lv_obj_set_style_border_color(row.box, selected ? colors.primary : colors.border, 0);
        lv_obj_set_style_text_color(row.name, selected ? colors.primary : colors.text, 0);
    }
    set_key_guide(vm.geofence_editing() ?
                  (vm.geofence_field() == 1 || vm.geofence_field() == 2 ?
                       "S Sign  Del Clear  Enter Done  Esc Cancel" :
                       "Type  Del Clear  Enter Done  Esc Cancel") :
                  details ? "F/X Field  Enter Edit/Save  M Here  Esc List" :
                            "F/X Slot  Enter Edit  M Mark  Del Remove");
}
} // namespace screen
