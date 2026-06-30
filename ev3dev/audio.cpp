#include "audio.hpp"

extern std::atomic<bool> running;

void audio_queue_init(AudioQueue *queue) {
    queue->head = 0;
    queue->tail = 0;
    queue->count = 0;
}

bool audio_queue_push(AudioQueue *queue, const AudioPacket *packet) {
    std::unique_lock<std::mutex> lock(queue->mutex);

    uint8_t incoming_priority = (packet->control & AUDIO_PRIORITY_MASK) >> AUDIO_PRIORITY_SHIFT;

    if (packet->control & AUDIO_FLAG_INTERRUPT) {
        if (incoming_priority >= current_priority) {
            queue->head = 0;
            queue->tail = 0;
            queue->count = 0;
            current_priority = incoming_priority;
        }
        else {
            return false;
        }
    }

    if (queue->count >= AUDIO_QUEUE_SIZE) {
        return false;
    }

    queue->packets[queue->tail] = *packet;
    queue->tail = (queue->tail + 1) % AUDIO_QUEUE_SIZE;
    queue->count++;

    queue->cond.notify_one();
    return true;
}

bool audio_queue_pop(AudioQueue *queue, AudioPacket *packet) {
    std::unique_lock<std::mutex> lock(queue->mutex);

    queue->cond.wait(lock, [queue]() { 
        return queue->count > 0 || !running.load(); 
    });

    if (!running.load()) {
        return false;
    }

    *packet = queue->packets[queue->head];
    queue->head = (queue->head + 1) % AUDIO_QUEUE_SIZE;
    queue->count--;

    return true;
}