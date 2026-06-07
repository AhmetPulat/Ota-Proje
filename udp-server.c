#include "contiki.h"
#include "net/ipv6/simple-udp.h"
#include "net/ipv6/uip-ds6.h"
#include "cfs/cfs.h"
#include "net/routing/routing.h"

#include "ota_protocol.h"

#include <stdio.h>
#include <string.h>

#define UDP_PORT 1234
#define OTA_FILE_NAME "ota.bin"

PROCESS(ota_server_process, "OTA UDP server");
AUTOSTART_PROCESSES(&ota_server_process);

static struct simple_udp_connection udp_conn;
static uint16_t expected_seq;
static uint16_t total_packets;
static uint8_t transfer_done;

static void
set_global_address(void)
{
  uip_ipaddr_t ipaddr;

  uip_ip6addr(&ipaddr, 0xaaaa, 0, 0, 0, 0, 0, 0, 0);
  uip_ds6_set_addr_iid(&ipaddr, &uip_lladdr);
  uip_ds6_addr_add(&ipaddr, 0, ADDR_AUTOCONF);
}

static void
send_ack(const uip_ipaddr_t *addr, uint16_t seq_num, uint8_t status)
{
  ota_ack_t ack;

  ack.seq_num = seq_num;
  ack.status = status;
  simple_udp_sendto(&udp_conn, &ack, sizeof(ack), addr);
}

static int
write_payload(const uint8_t *data, uint16_t len)
{
  int fd = cfs_open(OTA_FILE_NAME, CFS_WRITE | CFS_APPEND);
  if(fd < 0) {
    return 0;
  }

  int written = cfs_write(fd, data, len);
  cfs_close(fd);

  return written == (int)len;
}

static void
verify_and_finish(void)
{
  int fd = cfs_open(OTA_FILE_NAME, CFS_READ);
  if(fd < 0) {
    return;
  }

  int size = cfs_seek(fd, 0, CFS_SEEK_END);
  cfs_seek(fd, 0, CFS_SEEK_SET); 
  
  if(size == (int)(total_packets * OTA_PACKET_SIZE)) {
    uint32_t total_checksum = 0;
    uint8_t buffer[64];
    int bytes_read;
    
    while((bytes_read = cfs_read(fd, buffer, sizeof(buffer))) > 0) {
        for(int i = 0; i < bytes_read; i++) {
            total_checksum += buffer[i];
        }
    }
    printf("Yüklenmeye hazır yeni firmware alımı tamamlandı.\n");
    printf("Tüm imaj boyutu: %d bayt, Checksum: %lu\n", size, total_checksum);
  } else {
    printf("OTA image size mismatch: %d bytes\n", size);
  }
  
  cfs_close(fd);
}

static void
udp_rx_callback(struct simple_udp_connection *c,
                const uip_ipaddr_t *sender_addr,
                uint16_t sender_port,
                const uip_ipaddr_t *receiver_addr,
                uint16_t receiver_port,
                const uint8_t *data,
                uint16_t datalen)
{
  ota_packet_t packet;
  uint16_t crc;

  (void)c;
  (void)sender_port;
  (void)receiver_addr;
  (void)receiver_port;

  if(datalen < sizeof(packet)) {
    return;
  }

  memcpy(&packet, data, sizeof(packet));

  if(total_packets == 0) {
    total_packets = packet.total_packets;
  }

  crc = ota_crc16(packet.payload, OTA_PACKET_SIZE);
  if(crc != packet.crc16) {
    send_ack(sender_addr, packet.seq_num, OTA_ACK_STATUS_FAIL);
    return;
  }

  if(transfer_done) {
    send_ack(sender_addr, packet.seq_num, OTA_ACK_STATUS_OK);
    return;
  }

  if(packet.seq_num == expected_seq) {
    printf("Paket %u alindi ve diske yaziliyor...\n", packet.seq_num);
    if(!write_payload(packet.payload, OTA_PACKET_SIZE)) {
      send_ack(sender_addr, packet.seq_num, OTA_ACK_STATUS_FAIL);
      return;
    }

    send_ack(sender_addr, packet.seq_num, OTA_ACK_STATUS_OK);
    expected_seq++;

    if(total_packets > 0 && expected_seq == total_packets) {
      transfer_done = 1;
      verify_and_finish();
    }

    return;
  }

  if(packet.seq_num < expected_seq) {
    send_ack(sender_addr, packet.seq_num, OTA_ACK_STATUS_OK);
  } else {
    send_ack(sender_addr, packet.seq_num, OTA_ACK_STATUS_FAIL);
  }
}

PROCESS_THREAD(ota_server_process, ev, data)
{
  PROCESS_BEGIN();
  NETSTACK_ROUTING.root_start();
  set_global_address();
  cfs_remove(OTA_FILE_NAME);

  expected_seq = 0;
  total_packets = 0;
  transfer_done = 0;

  simple_udp_register(&udp_conn, UDP_PORT, NULL, UDP_PORT, udp_rx_callback);

  PROCESS_END();
}
