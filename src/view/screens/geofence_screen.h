// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "base_screen.h"
#include <array>

namespace screen {
class GeofenceScreen : public BaseScreen {
public:
    GeofenceScreen(viewmodel::BaseViewModel& vm, app::AssetManager& assets);
private:
    struct Row { lv_obj_t *box{}, *name{}, *value{}; };
    void build_content(lv_obj_t* content) override;
    void render();
    lv_obj_t *title_{}, *count_{}, *message_{};
    std::array<Row, 4> rows_{};
};
} // namespace screen
