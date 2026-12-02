// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "base_screen.h"
#include "fox_hunt_panel.h"
#include <array>
#include <memory>

namespace screen {
class PwnagotchiScreen : public BaseScreen {
public:
    PwnagotchiScreen(viewmodel::BaseViewModel& vm, app::AssetManager& assets);
private:
    void build_content(lv_obj_t* content) override;
    void render();
    struct Row { lv_obj_t *box{}, *name{}, *meta{}; };
    std::array<Row, 4> rows_{};
    lv_obj_t *title_{}, *count_{}, *status_{}, *details_{};
    std::unique_ptr<view::widgets::FoxHuntPanel> fox_panel_;
};
}
