#pragma once

#include "config.hpp"
#include "connection.hpp"
#include "robot.hpp"
#include "state.hpp"
#include "audio.hpp"

class TaskManager {
    private:
        std::vector<std::thread> threads;
    public:
        TaskManager() = default;
        TaskManager(const TaskManager&) = delete;
        TaskManager& operator=(const TaskManager&) = delete;

        ~TaskManager();

        void start(Connection* connection, Robot* ev3);
        void joinAll();
};

void motor_listener(Connection* jetson_connection);
void motor_runner(Robot* ev3);
void emergency_reverse(Robot* ev3);
void audio_receiver(); 
void audio_player();

constexpr uint32_t THREAD_SLEEP_U = 100000;
constexpr uint32_t THREAD_SLEEP_FAST = 1000;
constexpr uint32_t THREAD_SLEEP_NS = 20000000; //20ms
constexpr uint32_t THREAD_SLEEP_S = 1000000000; //1s