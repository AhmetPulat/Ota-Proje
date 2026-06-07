#ifndef OTA_PROTOCOL_H
#define OTA_PROTOCOL_H

#include <stdint.h>
#include <stddef.h>
#include "sys/cc.h"

#define OTA_PACKET_SIZE 64

#define OTA_ACK_STATUS_OK 1
#define OTA_ACK_STATUS_FAIL 0

typedef struct {
  uint16_t seq_num;
  uint16_t total_packets;
  uint8_t payload[OTA_PACKET_SIZE];
  uint16_t crc16;
} __attribute__((packed)) ota_packet_t;

typedef struct {
  uint16_t seq_num;
  uint8_t status;
} __attribute__((packed)) ota_ack_t;

static inline uint16_t
ota_crc16(const uint8_t *data, size_t len)
{
  uint16_t crc = 0xFFFF;
  size_t i;
  uint8_t bit;

  for(i = 0; i < len; i++) {
    crc ^= (uint16_t)data[i] << 8;
    for(bit = 0; bit < 8; bit++) {
      if(crc & 0x8000) {
        crc = (crc << 1) ^ 0x1021;
      } else {
        crc <<= 1;
      }
    }
  }

  return crc;
}

#endif