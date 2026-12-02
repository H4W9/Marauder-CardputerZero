// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "base_screen.h"

namespace screen {
class UpdatesScreen : public BaseScreen {
public:
    UpdatesScreen(viewmodel::BaseViewModel& model, app::AssetManager& assets);
private:
    void build_content(lv_obj_t* content) override;
    void render();
    lv_obj_t *heading_{}, *versions_{}, *status_{}, *notes_{}, *prompt_{};
};
}
