// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "base_screen.h"
#include <array>

namespace screen {
class WifiChannelScreen : public BaseScreen {
public:
    WifiChannelScreen(viewmodel::BaseViewModel& vm, app::AssetManager& assets);
    ~WifiChannelScreen() override;
private:
    void build_content(lv_obj_t* content) override;
    void render();
    struct Row { lv_obj_t *box{}, *name{}, *bar{}, *value{}; };
    std::array<Row, 4> rows_{};
    lv_obj_t *title_{}, *meta_{}, *status_{};
    lv_timer_t* timer_{};
};
}
