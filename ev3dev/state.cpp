#include "state.hpp"

QueueSemaphore::QueueSemaphore(unsigned int value) {
    if (sem_init(&sem, 0, value) != 0) {
        throw std::runtime_error("Failed to init semaphore");
    }
}

QueueSemaphore::~QueueSemaphore() {
    sem_destroy(&sem);
}

void QueueSemaphore::post() {
    sem_post(&sem);
}

int QueueSemaphore::timedwait(const struct timespec* abs_timeout) {
    return sem_timedwait(&sem, abs_timeout);
}

int QueueSemaphore::trywait() {
    return sem_trywait(&sem);
}


bool MotorCommandRingBuffer::push(const MotorCommand& cmd) {
    size_t t = tail.load(std::memory_order_relaxed);
    size_t next = (t + 1) % MAX_ITEMS;
    if (next == head.load(std::memory_order_acquire)) {
        return false;
    }
    buf[t] = cmd;
    tail.store(next, std::memory_order_release);
    return true;
}

bool MotorCommandRingBuffer::empty() const {
    return head.load(std::memory_order_acquire) == tail.load(std::memory_order_acquire);
}

MotorCommand MotorCommandRingBuffer::pop() {
    size_t h = head.load(std::memory_order_relaxed);
    MotorCommand cmd = buf[h];
    head.store((h + 1) % MAX_ITEMS, std::memory_order_release);
    return cmd;
}

MotorCommand MotorCommandRingBuffer::peek() const {
    return buf[head.load(std::memory_order_relaxed)];
}

void MotorCommandRingBuffer::clear() {
    head.store(tail.load(std::memory_order_acquire), std::memory_order_release);
}