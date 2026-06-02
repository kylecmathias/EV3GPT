#include "ev3.hpp"

int test_connection(const int sockfd) {
    write(STDOUT_FILENO, "Connecting to jetson\n", 21);

    MotorCommand handshake;
    struct timespec start, current;

    clock_gettime(CLOCK_MONOTONIC, &start);

    SensorPacket spam_pack = {0};
    pack_sensor_data(&spam_pack, 0.0f);

    while (!receive_motor_packet(sockfd, &handshake)) {
        clock_gettime(CLOCK_MONOTONIC, &current);

        double elapsed = (current.tv_sec - start.tv_sec) + (current.tv_nsec - start.tv_nsec) / DIV_NS;
        if (elapsed > CONNECT_TIMEOUT) return CONNECT_FAIL;

        send_sensor_packet(sockfd, &spam_pack);
        
        usleep(THREAD_SLEEP_U);
    }

    write(STDOUT_FILENO, "Connected to jetson\n", 20);

    return CONNECT_SUCCESS;
}

uint8_t encode_battery(BatteryReadings reading) {
    using namespace BatteryCompression;

    if (!reading.VreadOK && !reading.CreadOK) return BATTERY_READ_FAIL;

    float volt = reading.voltage;
    float current = reading.current;
    float s_f = 0;

    uint8_t s_enc = 0x00;

    if (reading.VreadOK) {
        s_f = c;
        if (volt <= v_min) s_f = s_min;
        else if (volt >= v_max) s_f = s_max;
        else if (volt > v_mid) {
            s_f = c + ((-k + std::sqrt((k * k) + 4 * A_h * (volt - v_mid))) / (2.0f * A_h));
        }
        else if (volt < v_mid) { 
            s_f = c + ((k - std::sqrt((k * k) - 4 * A_l * (volt - v_mid))) / (2.0f * A_l));
        }
        s_enc |= BATTERY_READ_SUCCESS;
        s_enc |= (static_cast<uint8_t>(std::round(std::clamp(s_f, s_min, s_max))) & BATTERY_MASK_VOLT);
    }
    if (reading.CreadOK) {
        s_f = (current / c_range) + 1;
        s_enc |= ((static_cast<uint8_t>(std::round(std::clamp(s_f, cs_min, cs_max))) << CURRENT_SHIFT) & BATTERY_MASK_CURR);
    }
    return s_enc;
}

int main() {
    Robot ev3;
    ev3.initSensor(COLOR, SensorModes::Color);
    ev3.initSensor(GYRO, SensorModes::Gyro);
    ev3.initSensor(ULTRASONIC, SensorModes::Ultrasonic);
    ev3.initSensor(INFRARED, SensorModes::Infrared);

    ev3.resetGyro();

    sem_init(&queue_sem, 0, 0);

    struct sockaddr_in jetson_addr;
    int sockfd = init_connection(&jetson_addr, JETSON_ADDRESS, RECV_PORT);

    if (test_connection(sockfd) == CONNECT_FAIL) {
        throw std::runtime_error("Connection to jetson timed out");
    }

    pthread_t listener_tid, motor_runner_tid, emergency_reverse_tid;
    pthread_create(&listener_tid, NULL, motor_listener, &sockfd);
    pthread_create(&motor_runner_tid, NULL, motor_runner, &ev3);
    pthread_create(&emergency_reverse_tid, NULL, emergency_reverse, &ev3);

    struct sched_param param;
    param.sched_priority = EMERGENCY_THREAD_PRIORITY;
    if (pthread_setschedparam(emergency_reverse_tid, SCHED_FIFO, &param) != 0) {
        std::cerr << "Failed to set realtime priority for emergency_reverse" << std::endl;
    }

    pthread_t audio_receiver_tid, audio_player_tid;
    pthread_create(&audio_receiver_tid, NULL, audio_receiver, NULL);
    pthread_create(&audio_player_tid, NULL, audio_player, NULL);

    BatteryReadings battery;
    SensorPacket pkt;

    while (running.load()) {
        pkt.header = 0x00 | (PORT_MASK & (ev3.getMask(SENSOR) << PORT_SHIFT)) | (GYRO_MASK & (GYRO_MODE << GYRO_SHIFT));
        pkt.ultrasonic = (uint8_t) (ev3.readSensor(ULTRASONIC) / 10);
        pkt.color = (uint8_t) (ev3.readSensor(COLOR));
        pkt.ir_prox = (uint8_t) ev3.readSensor(INFRARED, IR_PROX);
        pkt.ir_angle = (int8_t) ev3.readSensor(INFRARED, IR_ANGLE);

        battery = ev3.readBattery();
        pkt.battery = encode_battery(battery);

        if (pkt.color <= GROUNDED_THRESHOLD) {
            grounded.store(false, std::memory_order_release);
            pthread_mutex_lock(&stop_mutex);
            pthread_cond_signal(&stop_cond);
            pthread_mutex_unlock(&stop_mutex);
        }
        else {
            grounded.store(true, std::memory_order_release);
        }

        pack_sensor_data(&pkt, (float) ev3.readSensor(GYRO));
        send_sensor_packet(sockfd, &pkt);
        for (size_t i = 0; i < SLOWDOWN; i++) usleep(SLEEP_TIME_U);
    }

    pthread_join(listener_tid, NULL);
    pthread_join(motor_runner_tid, NULL);
    pthread_join(emergency_reverse_tid, NULL);
    pthread_join(audio_receiver_tid, NULL);
    pthread_join(audio_player_tid, NULL);

    sem_destroy(&queue_sem);
    pthread_mutex_destroy(&stop_mutex);
    close(sockfd);
}