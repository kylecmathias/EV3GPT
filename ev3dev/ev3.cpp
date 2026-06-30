#include "ev3.hpp"

int test_connection(Connection* jetson_connection) {
    write(STDOUT_FILENO, "Connecting to jetson\n", 21);

    MotorCommand handshake;
    struct timespec start, current;

    clock_gettime(CLOCK_MONOTONIC, &start);

    SensorPacket spam_pack = {0};
    Connection::packSensorData(&spam_pack, 0.0f);

    while (!jetson_connection->receiveMotorPacket(&handshake)) {
        clock_gettime(CLOCK_MONOTONIC, &current);

        double elapsed = (current.tv_sec - start.tv_sec) + (current.tv_nsec - start.tv_nsec) / DIV_NS;
        if (elapsed > CONNECT_TIMEOUT) return CONNECT_FAIL;

        jetson_connection->sendSensorPacket(&spam_pack);
        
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

    Connection jetson_connection;
    jetson_connection.initConnection(JETSON_ADDRESS, RECV_PORT);

    if (test_connection(&jetson_connection) == CONNECT_FAIL) {
        throw std::runtime_error("Connection to jetson timed out");
    }

    TaskManager task_manager;
    task_manager.start(&jetson_connection, &ev3);

    BatteryReadings battery;
    SensorPacket pkt;

    while (running.load()) {
        pkt.header = 0x00 | (PORT_MASK & (ev3.getMask(SENSOR) << PORT_SHIFT)) | (GYRO_MASK & (GYRO_MODE << GYRO_SHIFT));
        pkt.ultrasonic = static_cast<uint8_t>(ev3.readSensor(ULTRASONIC) / 10);
        pkt.color = static_cast<uint8_t>(ev3.readSensor(COLOR));
        pkt.ir_prox = static_cast<uint8_t>(ev3.readSensor(INFRARED, IR_PROX));
        pkt.ir_angle = static_cast<int8_t>(ev3.readSensor(INFRARED, IR_ANGLE));

        battery = ev3.readBattery();
        pkt.battery = encode_battery(battery);

        if (pkt.color <= GROUNDED_THRESHOLD) {
            grounded.store(false, std::memory_order_release);
            {
                std::lock_guard<std::mutex> lock(stop_mutex);
                stop_cond.notify_one(); 
            }
        }
        else {
            grounded.store(true, std::memory_order_release);
        }

        Connection::packSensorData(&pkt, static_cast<float>(ev3.readSensor(GYRO)));
        jetson_connection.sendSensorPacket(&pkt);
        for (size_t i = 0; i < SLOWDOWN; i++) usleep(SLEEP_TIME_U);
    }

    task_manager.joinAll();
}