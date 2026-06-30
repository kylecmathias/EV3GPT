#pragma once

#include "config.hpp"
#include "connection.hpp"
#include "robot.hpp"
#include "tasks.hpp"
#include "audio.hpp"
#include "state.hpp"

namespace BatteryCompression {
    inline constexpr uint8_t BATTERY_READ_FAIL = 0x00;
    inline constexpr uint8_t BATTERY_READ_SUCCESS = 0x10;
    inline constexpr uint8_t BATTERY_MASK_VOLT = 0x0F;
    inline constexpr uint8_t BATTERY_MASK_CURR = 0xE0;
    inline constexpr uint8_t CURRENT_SHIFT = 5;

    inline constexpr float v_max = 8.8f;
    inline constexpr float v_min = 6.8f;
    inline constexpr float v_mid = (v_max + v_min) / 2;
    inline constexpr float s_max = 15.0f;
    inline constexpr float s_min = 0.0f;
    inline constexpr float s_mid = (s_max + s_min) / 2;
    inline constexpr float k = 0.089f;
    inline constexpr float p = 2.0f;
    inline constexpr float c = 10.9f;
    inline constexpr float A_h = (1 - (k * (15 - c))) / ((15 - c) * (15 - c));
    inline constexpr float A_l = (1 - (k * c)) / (c * c);

    inline constexpr float c_range = 300.0f;
    inline constexpr float cs_min = 1.0f;
    inline constexpr float cs_max = 7.0f;
    
}

int test_connection(Connection* jetson_connection);
uint8_t encode_battery(BatteryReadings reading);