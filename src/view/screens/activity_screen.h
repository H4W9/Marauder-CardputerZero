// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "base_screen.h"
#include <array>

namespace screen {

class ActivityScreen : public BaseScreen {
public:
    ActivityScreen(viewmodel::BaseViewModel& model, app::AssetManager& assets);
    ~ActivityScreen() override;

private:
    void build_content(lv_obj_t* content) override;
    void render();
    static void refresh(lv_timer_t* timer);
    struct Row { lv_obj_t* box{}; lv_obj_t* name{}; lv_obj_t* progress{}; lv_obj_t* result{}; };
    std::array<Row, 3> rows_{};
    lv_timer_t* timer_{};
};

} // namespace screen
