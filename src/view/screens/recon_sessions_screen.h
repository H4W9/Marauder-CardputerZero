// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "base_screen.h"
#include <array>

namespace screen {
class ReconSessionsScreen : public BaseScreen {
public:
    ReconSessionsScreen(viewmodel::BaseViewModel& model, app::AssetManager& assets);
private:
    void build_content(lv_obj_t* content) override;
    void render();
    struct Row { lv_obj_t *box{}, *name{}, *meta{}; };
    std::array<Row, 4> rows_{};
    lv_obj_t *title_{}, *count_{}, *message_{}, *progress_{};
    std::size_t first_{};
    viewmodel::BaseViewModel::ReconView last_view_{viewmodel::BaseViewModel::ReconView::Sessions};
};
} // namespace screen
