#include "tasks.hpp"

TaskManager::~TaskManager() {
    joinAll();
}

void TaskManager::start(Connection* connection, Robot* ev3) {
    threads.emplace_back(motor_listener, connection);
    threads.emplace_back(motor_runner, ev3);
    threads.emplace_back(audio_receiver);
    threads.emplace_back(audio_player);

    std::thread emergency_task(emergency_reverse, ev3);

    pthread_t native_h = emergency_task.native_handle();
    struct sched_param param;
    param.sched_priority = EMERGENCY_THREAD_PRIORITY;

    if (pthread_setschedparam(native_h, SCHED_FIFO, &param) != 0) {
            std::cerr << "Failed to set realtime priority for emergency reverse\n";
    }

    threads.push_back(std::move(emergency_task));
}

void TaskManager::joinAll() {
    for (auto& thread : threads) {
        if (thread.joinable()) {
            thread.join();
        }
    }
    threads.clear();
}


void motor_listener(Connection* jetson_connection) {
    MotorCommand incoming;

    while (running.load(std::memory_order_relaxed)) {
        if (!jetson_connection->receiveMotorPacket(&incoming)) {
            usleep(THREAD_SLEEP_FAST);
            continue;
        }
        if (emergency_active.load(std::memory_order_acquire)) {
            if (incoming.stop != EMERGENCY_STOP) {
                usleep(THREAD_SLEEP_FAST);
                continue;
            }
            emergency_active.store(false, std::memory_order_release);
        }

        if (cmd_queue.push(incoming)) {
            queue_sem.post();
        } 
 
        usleep(THREAD_SLEEP_FAST);
    }
}

void motor_runner(Robot* ev3) {
    while (running.load(std::memory_order_relaxed)) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_nsec += THREAD_SLEEP_NS; 
        if (ts.tv_nsec >= THREAD_SLEEP_S) {
            ts.tv_sec++;
            ts.tv_nsec -= THREAD_SLEEP_S;
        }
        if (queue_sem.timedwait(&ts) != 0) continue;
        if (emergency_active.load(std::memory_order_acquire)) continue;
        if (cmd_queue.empty()) continue;
        
        MotorCommand current = cmd_queue.pop();

        if (!current.sync) {
            emergency_active.store(true, std::memory_order_release);
            cmd_queue.clear();
            while (queue_sem.trywait() == 0) {}
        }

        try {
            ev3->executeMotorCommands(current);
        } catch (...) {
            write(STDOUT_FILENO, "Error executing commands\n", 25);
        }
 
        if (!current.sync) {
            emergency_active.store(false, std::memory_order_release);
        }
    }
}

void emergency_reverse(Robot* ev3) {
    while (running.load(std::memory_order_relaxed)) {
        std::unique_lock<std::mutex> lock(stop_mutex);

        stop_cond.wait(lock, []{
            return !grounded.load(std::memory_order_acquire) || !running.load(std::memory_order_relaxed);
        });
        
        lock.unlock();

        if (!running.load(std::memory_order_relaxed)) break;

        emergency_active.store(true, std::memory_order_release);

        std::this_thread::yield();

        cmd_queue.clear();
        while (queue_sem.trywait() == 0) {}
 
        MotorCommand rev_cmd = REVERSE_COMMAND;
        ev3->executeMotorCommands(rev_cmd);
 
        MotorCommand stop_cmd = STOP_COMMAND;
        ev3->executeMotorCommands(stop_cmd);

        while (!grounded.load(std::memory_order_acquire) && running.load(std::memory_order_relaxed)) {
            usleep(SLEEP_TIME_U);
        }
 
        emergency_active.store(false, std::memory_order_release);
    }
}

void audio_receiver() {
    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        throw std::runtime_error("Failed to get audio socket");
    }

    sockaddr_in local_addr{};
    local_addr.sin_family = AF_INET;
    local_addr.sin_addr.s_addr = INADDR_ANY;
    local_addr.sin_port = htons(AUDIO_PORT);

    if (bind(sockfd, reinterpret_cast<sockaddr*>(&local_addr), sizeof(local_addr)) < 0) {
        close(sockfd);
        throw std::runtime_error("Failed to bind audio socket");
    }

    AudioPacket packet;

    while (running.load()) {
        ssize_t len = recv(sockfd, &packet, sizeof(AudioPacket), 0);

        if (len == sizeof(AudioPacket)) {
            if (packet.control & AUDIO_FLAG_FLUSH) {
                std::unique_lock<std::mutex> lock(audio_queue.mutex);
                audio_queue.head = 0;
                audio_queue.tail = 0;
                audio_queue.count = 0;
                current_priority = 0;
                lock.unlock();
                continue;
            }
            audio_queue_push(&audio_queue, &packet);
        }
    }

    close(sockfd);
}

void audio_player() {
    snd_pcm_t *pcm;
    snd_pcm_hw_params_t *params;

    if (snd_pcm_open(&pcm, AUDIO_DEVICE, SND_PCM_STREAM_PLAYBACK, 0) < 0) {
        throw std::runtime_error("ALSA open");
    }

    snd_pcm_hw_params_alloca(&params);
    snd_pcm_hw_params_any(pcm, params);
    snd_pcm_hw_params_set_access(pcm, params, SND_PCM_ACCESS_RW_INTERLEAVED);
    snd_pcm_hw_params_set_format(pcm, params, SND_PCM_FORMAT_S16_LE);
    snd_pcm_hw_params_set_channels(pcm, params, AUDIO_CHANNELS);

    unsigned int rate = AUDIO_SAMPLE_RATE;
    snd_pcm_hw_params_set_rate_near(pcm, params, &rate, 0);
    snd_pcm_hw_params(pcm, params);

    audio_queue_init(&audio_queue);

    AudioPacket packet;

    while (running.load()) {
        if (!audio_queue_pop(&audio_queue, &packet)) break;

        if (packet.control & AUDIO_FLAG_END) {
            current_priority = 0;
        }

        //frames = bytes / (channels * bytes_per_sample)
        snd_pcm_uframes_t frames = AUDIO_PAYLOAD_SIZE / (AUDIO_CHANNELS * 2);
        snd_pcm_sframes_t written = snd_pcm_writei(pcm, packet.payload, frames);

        if (written == -EPIPE) {
            snd_pcm_prepare(pcm); 
        } else if (written < 0) {
            snd_pcm_recover(pcm, written, 0);
        }
    }

    snd_pcm_drain(pcm);
    snd_pcm_close(pcm);
}