#include "connection.hpp"

uint8_t Connection::crc8(const uint8_t *data, size_t len) {
    uint8_t crc = CRC_INIT;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint8_t j = 0; j < 8; j++) {
            if (crc & 0x80) crc = (crc << 1) ^ 0x07;
            else crc <<= 1;
        }
    }
    return crc;
}

void Connection::packSensorData(SensorPacket *packet, float gyro) {
    int16_t gyro_fp = static_cast<int16_t>(gyro * GYRO_FP);

    packet->gyro = htons(gyro_fp);
    
    packet->crc = crc8(reinterpret_cast<const uint8_t*>(packet), PAYLOAD_SIZE);
}

MotorCommand Connection::unpackMotorData(const MotorPacket *packet) {
    MotorCommand command;

    command.ports = (packet->header & PORT_MASK) >> MTR_SHIFT;
    command.unit = (packet->header & UNIT_MASK) >> UNIT_SHIFT;
    command.sync = (packet->header & SYNC_MASK);
    
    command.speeds[MOTOR_A] = packet->motor_a;
    command.speeds[MOTOR_B] = packet->motor_b;
    command.speeds[MOTOR_C] = packet->motor_c;
    command.speeds[MOTOR_D] = packet->motor_d;
    
    command.stop = (packet->stop & STOP_MASK);
    command.interrupt = (packet->stop & INTERRUPT_MASK) >> INTERRUPT_SHIFT;

    command.duration = ntohs(packet->duration);

    return command;
}

Connection::Connection() {}

Connection::~Connection() {
    close(main_sockfd);
}

void Connection::initConnection(const char *ip, uint16_t port) {
    if (connected) return;
    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) throw std::runtime_error("Failed to create a socket");

    sockaddr_in local_addr{};
    local_addr.sin_family = AF_INET;
    local_addr.sin_addr.s_addr = INADDR_ANY; 
    local_addr.sin_port = htons(port);       

    if (bind(sockfd, reinterpret_cast<sockaddr*>(&local_addr), sizeof(local_addr)) < 0) {
        close(sockfd);
        throw std::runtime_error("Failed to bind localhost socket");
    }

    sockaddr_in dest_addr{};
    dest_addr.sin_family = AF_INET;
    dest_addr.sin_port = htons(port);

    if (inet_pton(AF_INET, ip, &dest_addr.sin_addr) <= 0) {
        close(sockfd);
        throw std::runtime_error("Invalid address family");
    }

    if (connect(sockfd, reinterpret_cast<sockaddr*>(&dest_addr), sizeof(dest_addr)) < 0) {
        close(sockfd);
        throw std::runtime_error("Failed to connect socket to jetson");
    }
    
    main_sockfd = sockfd;
    connected = true;
}

bool Connection::receiveMotorPacket(MotorCommand *command) {
    if (!connected) throw std::runtime_error("Attempted to receive without establishing connection");
    MotorPacket packet;
    
    ssize_t recv_len = recv(main_sockfd, &packet, sizeof(packet), MSG_DONTWAIT);
    
    if (recv_len != sizeof(MotorPacket) || !(packet.header & (1 << 7))) {
        if (recv_len == -1 && errno != EAGAIN && errno != EWOULDBLOCK) {
            printf("Error receiving packet: %s, %d\n", strerror(errno), main_sockfd);
            fflush(stdout);
        }
        if (recv_len > 0 && !(packet.header & (1 << 7))) {
            printf("Packet header mismatch, expected 0x80, got %x", packet.header);
        }
        return false;
    }

    uint8_t expected_crc = crc8(reinterpret_cast<const uint8_t*>(&packet), PAYLOAD_SIZE);

    if (expected_crc != packet.crc) {
        printf("Expected crc: %u, got: %u\n", expected_crc, packet.crc);
        fflush(stdout);
        return false;
    }

    *command = unpackMotorData(&packet);
    if (IGNORE_NO_SYNC) command->sync = true;
    return true;
}

void Connection::sendSensorPacket(const SensorPacket *packet) {
    if (!connected) throw std::runtime_error("Attempted to send without establishing connection");
    if (send(main_sockfd, packet, sizeof(SensorPacket), 0) < 0) perror("Error sending packet");
}