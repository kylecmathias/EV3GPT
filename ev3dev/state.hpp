#pragma once

#include "config.hpp"
#include "connection.hpp"

class QueueSemaphore { //wrapper for semaphore used in tasks
    private:
        sem_t sem;
    public:
        QueueSemaphore(unsigned int value = 0);
        ~QueueSemaphore();

        void post();
        int timedwait(const struct timespec* abs_timeout);
        int trywait();
};

class MotorCommandRingBuffer { //class for a ring buffer to store incoming motor commands
    public:
        static constexpr int MAX_ITEMS = MOTOR_COMMAND_QUEUE_SIZE;

        MotorCommand buf[MAX_ITEMS];
        std::atomic<size_t> head{0};
        std::atomic<size_t> tail{0};
    public:
        bool push(const MotorCommand& cmd);
        bool empty() const;
        MotorCommand pop();
        MotorCommand peek() const;
        void clear();
};

inline MotorCommandRingBuffer cmd_queue;
inline QueueSemaphore queue_sem;
inline std::atomic<bool> emergency_active{false};
inline std::atomic<bool> grounded{true};
inline std::atomic<bool> running{true};
inline std::mutex stop_mutex;
inline std::condition_variable stop_cond;