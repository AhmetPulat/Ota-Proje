#include "contiki.h"
#include "net/ipv6/simple-udp.h"
#include "net/ipv6/uip-ds6.h"
#include "sys/etimer.h"
#include "net/routing/routing.h"
#include "sys/node-id.h"

#include "ota_protocol.h"
#include "firmware_data.h"

#include <stdio.h>
#include <string.h>

#define UDP_PORT 1234
#define ACK_TIMEOUT (5 * CLOCK_SECOND)

PROCESS(ota_client_process, "OTA UDP client");
AUTOSTART_PROCESSES(&ota_client_process);

static struct simple_udp_connection udp_conn;
static struct process *client_process;
static volatile uint8_t ack_received;
static uint16_t ack_seq_num;
static uint8_t ack_status;

static void
set_global_address(void)
{
  uip_ipaddr_t ipaddr;

  uip_ip6addr(&ipaddr, 0xaaaa, 0, 0, 0, 0, 0, 0, 0);
  uip_ds6_set_addr_iid(&ipaddr, &uip_lladdr);
  uip_ds6_addr_add(&ipaddr, 0, ADDR_AUTOCONF);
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
  ota_ack_t ack;

  (void)c;
  (void)sender_addr;
  (void)sender_port;
  (void)receiver_addr;
  (void)receiver_port;

  if(datalen < sizeof(ack)) {
    return;
  }

  memcpy(&ack, data, sizeof(ack));
  ack_received = 1;
  ack_seq_num = ack.seq_num;
  ack_status = ack.status;
  process_poll(client_process);
}

PROCESS_THREAD(ota_client_process, ev, data)
{
  static uip_ipaddr_t server_addr;
  static struct etimer ack_timer;
  static ota_packet_t packet;
  static uint16_t total_packets;
  static uint16_t seq_num;
  static uint32_t offset;
  static uint16_t copy_len;
  static uint8_t packet_done;

  PROCESS_BEGIN();

  client_process = PROCESS_CURRENT();
  set_global_address();

  simple_udp_register(&udp_conn, UDP_PORT, NULL, UDP_PORT, udp_rx_callback);

  

  total_packets = (FIRMWARE_SIZE + OTA_PACKET_SIZE - 1) / OTA_PACKET_SIZE;
if(node_id == 2) {
  for(seq_num = 0; seq_num < total_packets; seq_num++) {
    offset = (uint32_t)seq_num * OTA_PACKET_SIZE;
    if(FIRMWARE_SIZE > offset) {
      uint32_t remaining = FIRMWARE_SIZE - offset;
      copy_len = (remaining > OTA_PACKET_SIZE) ? OTA_PACKET_SIZE : (uint16_t)remaining;
    } else {
      copy_len = 0;
    }

    memset(&packet, 0, sizeof(packet));
    packet.seq_num = seq_num;
    packet.total_packets = total_packets;
    if(copy_len > 0) {
      memcpy(packet.payload, &firmware_data[offset], copy_len);
    }
    packet.crc16 = ota_crc16(packet.payload, OTA_PACKET_SIZE);

    packet_done = 0;
    while(!packet_done) {
      ack_received = 0;
      
      
      if(NETSTACK_ROUTING.node_is_reachable() && NETSTACK_ROUTING.get_root_ipaddr(&server_addr)) {
        printf("Paket %u / %u gonderiliyor...\n", seq_num, total_packets);
        simple_udp_sendto(&udp_conn, &packet, sizeof(packet), &server_addr);
      } else {
        printf("RPL Agi henuz hazir degil, rota bekleniyor...\n");
      }

      etimer_set(&ack_timer, ACK_TIMEOUT);

      while(1) {
        PROCESS_WAIT_EVENT();

        if(ack_received) {
          if(ack_seq_num == seq_num) {
            if(ack_status == OTA_ACK_STATUS_OK) {
              packet_done = 1;
            }
            break;
          }
          ack_received = 0;
        }

        if(etimer_expired(&ack_timer)) {
          break;
        }
      }
    }
  }
}

  printf("OTA transfer finished: %u packets sent\n", total_packets);

  PROCESS_END();
}
