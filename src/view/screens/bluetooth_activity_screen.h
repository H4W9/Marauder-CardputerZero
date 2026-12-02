// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "base_screen.h"
#include <array>
#include <cstdint>

namespace screen {
class BluetoothActivityScreen : public BaseScreen {
public:
    BluetoothActivityScreen(viewmodel::BaseViewModel& vm, app::AssetManager& assets);
    ~BluetoothActivityScreen() override;
private:
    void build_content(lv_obj_t* content) override;
    void sample();
    std::array<double, 30> history_{};
    std::array<lv_obj_t*, 30> bars_{};
    lv_obj_t *title_{}, *rate_{}, *meta_{}, *status_{}, *last_{};
    lv_timer_t* timer_{};
    uint64_t previous_total_{};
    uint32_t previous_tick_{};
    unsigned peak_{};
};
}
