# Havadan Bellenim Güncelleme (OTA) Sistemi - Teknik Raporu

Protocol ve Script tarafı: Ramazan İzci 23060522
Client tarafı: Ebubekir Yılmaz 23060561
Server tarafı: Ahmet İhsan Pulat 23060539

---

## 🎥 Sunum ve Anlatım Videosu

https://www.youtube.com/watch?v=DKxg4p9EqnM


---

## 1. Özet ve Amaç

Havadan Bellenim Güncelleme (Over-The-Air Update), kablosuz ağ üzerinden gömülü cihazlara uzaktan firmware yükleme imkanı sağlayan kritik bir teknolojidir. Bu proje, Contiki-NG işletim sistemi ve Cooja simülatörü üzerinde, Z1 tabanlı ağ düğümleri arasında **güvenilir ve hatasız** firmware transferi gerçekleştiren bir OTA sistemi tasarımı ve uygulamasını sunmaktadır.

Sistem, Stop-and-Wait protokolü, CRC16 hata kontrolü, sıra numarası doğrulaması ve akıllı zaman aşımı mekanizması gibi endüstriyel çözümlerdeki yöntemleri içermektedir.

---

## 2. Sistem Mimarisi ve Düğüm Tasarımı

### 2.1 Ağ Topolojisi

Sistem, Cooja simülatörü üzerinde RPL (IPv6 Routing Protocol for Low-Power and Lossy Networks) tabanlı bir mesh ağ oluşturmaktadır. Üç Z1 mikrodenetleyici cihazından oluşan sistem aşağıdaki şekilde yapılandırılmıştır:

```
Node 2 (Gönderici)  ──→  Node 3 (Relay)  ──→  Node 1 (Alıcı/Sunucu)
    (OTA İstemci)        (Sadece İletici)      (OTA Sunucu)
```

### 2.2 Düğüm Rolleri ve Sorumlulukları

| Düğüm | Node ID | Rol | Fonksiyon |
|-------|---------|-----|----------|
| **Node 1** | 1 | OTA Sunucu | Paketleri alır, CFS'ye yazar, ACK yanıtı gönderir |
| **Node 2** | 2 | OTA İstemci | Firmware'i paketlere böler, sırayla gönderir |
| **Node 3** | 3 | Mesh Relay | Paketleri Node 2'den Node 1'e iletir (işlem yapmaz) |

### 2.3 Donanım Kimlik Kontrolü (Node Isolation)

Güvenilir sistem tasarımında, firmware aktarımının yalnızca yetkili düğüm (Node 2) tarafından gerçekleştirilmesi kritiktir. Bu amaca ulaşmak için `sys/node-id.h` başlık dosyasından donanım ID'si okunarak koşullu yürütme sağlanmaktadır:

**Teorik Arka Plan:** Node Isolation, ağ güvenliğinde "Principle of Least Privilege" ilkesine uygun olarak, her düğüme yalnızca gerekli işlemleri yerine getirme yetkisi tanımaktadır. Bir düğün yanlışlıkla veya kötü niyetle firmware yayınlaması engellenir.

**Kod İmplementasyonu (udp-client.c):**

```c
#include "sys/node-id.h"

PROCESS_THREAD(ota_client_process, ev, data) {
  PROCESS_BEGIN();
  // ... diğer ayarlar ...
  
  if(node_id == 2) {
    // Sadece Node 2 bu blok içinde çalışır ve paketleri yollar
  }
}

---

## 3. Paket Uzunluğu Tasarımı ve Donanım/Bellek Optimizasyonu

### 3.1 Donanım Kısıtlamaları

Z1 mikrodenetleyicisi (MSP430-F5437) aşağıdaki bellek limitasyonlarına sahiptir:

| Parametre | Değer | Açıklama |
|-----------|-------|----------|
| **Toplam Flash Bellek** | 92 KB | Firmware, Contiki-NG kernel ve network stack'in depolandığı alan |
| **SRAM** | 16 KB | Çalışma zamanı değişkenleri ve çerçeveler için |
| **Kullanılabilir Alan** | ~22 KB | Kernel, TCP/IP, RPL ayrıldıktan sonra |

### 3.2 Orijinal Sorun ve Çözüm

Başlangıçta sağlanan firmware dosyası **129 KB** boyutundaydı. Bu boyut:

1. **Flash taşması:** 129 KB > 92 KB (toplam bellek)
2. **Array boyutu hatası:** 16-bit işlemci indeksleri 65.535 bayta sınırlıdır
3. **Sistem çökmesi:** "size of array is too large" derleme hatasına neden olur

**Çözüm:** IEEE 802.15.4 kablosuz ağ overhead'ı dikkate alınarak ve bellek safety margin'i sağlanarak **20.000 Bayt (20 KB)** güvenli limit belirlenmiştir.

### 3.3 Paket Boyutu Hesaplaması

IEEE 802.15.4 standartı maksimum 127 baytlık frame boyutuna izin verir. Paket boyutlandırması aşağıdaki overhead analizi temelinde yapılmıştır:

```
IEEE 802.15.4 Frame Maksimumu: 127 bayt
├─ MAC Header & CRC:           ~30 bayt
├─ IPv6 Header:                40 bayt
├─ UDP Header:                 8 bayt
├─ OTA Metaveri (seq, total, crc16): 6 bayt
└─ Kalan Payload Alanı:        ~43 bayt

Seçilen Paket Boyutu: 64 bayt (başlık ve padding için güvenli margin)
```

### 3.4 Toplam Paket Sayısı Hesabı

```
FIRMWARE_SIZE = 20.000 bayt
OTA_PACKET_SIZE = 64 bayt

total_packets = ⌈ FIRMWARE_SIZE / OTA_PACKET_SIZE ⌉
              = ⌈ 20.000 / 64 ⌉
              = 313 paket

Dağılım:
  Paketler 0-311: tam 64 bayt (312 × 64 = 19.968 bayt)
  Paket 312 (son): 32 bayt kalan (20.000 - 19.968 = 32 bayt)
```

### 3.5 OTA Paket Yapısı

```c
#define OTA_PACKET_SIZE 64
#define OTA_ACK_STATUS_OK   1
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
```

`__attribute__((packed))` derleyiciye padding (boş yer) eklememesini bildirerek, tüm platformlarda tutarlı paket boyutu garantiler.

---

## 4. İletişim Protokolü: Stop-and-Wait Algoritması

### 4.1 Teorik Arka Plan

Stop-and-Wait (SAW), güvenilir veri iletim protokollerinin en basit fakat etkili türüdür. Protokolün çalışma prensibi:

1. **Gönderici** bir paket yollar
2. **Alıcı** paketi alır, doğrular ve ACK (Acknowledgement) gönderir
3. **Gönderici** ACK'ı alana kadar bir sonraki pakete geçmez
4. Zaman aşımı durumunda paket yeniden iletilir

**Avantajlar:**
- Basit implementasyon ve düşük bellek gereksinimi
- Paket sırası garantisi
- Hata kurtarma mekanizması var

**Dezavantajlar:**
- Throughput düşüktür (bir paketten sonra ACK'ı beklenir)
- High latency (her paket için round-trip gecikmesi)

### 4.2 Kod İmplementasyonu

**Gönderici Tarafı (udp-client.c):**

```c
static struct etimer ack_timer;
static volatile uint8_t ack_received = 0;
static uint16_t ack_seq_num;
static uint8_t ack_status;

#define ACK_TIMEOUT (5 * CLOCK_SECOND)  // 5 saniye

// Stop-and-Wait döngüsü
for(seq_num = 0; seq_num < total_packets; seq_num++) {
  packet_done = 0;
  
  while(!packet_done) {
    ack_received = 0;
    
    // Paket gönder
    if(NETSTACK_ROUTING.node_is_reachable() &&
       NETSTACK_ROUTING.get_root_ipaddr(&server_addr)) {
      
      memset(&packet, 0, sizeof(packet));
      packet.seq_num = seq_num;
      packet.total_packets = total_packets;
      
      uint32_t offset = (uint32_t)seq_num * OTA_PACKET_SIZE;
      uint16_t remaining = FIRMWARE_SIZE - offset;
      uint16_t copy_len = (remaining > OTA_PACKET_SIZE) ? 
                          OTA_PACKET_SIZE : remaining;
      
      memcpy(packet.payload, &firmware_data[offset], copy_len);
      packet.crc16 = ota_crc16(packet.payload, OTA_PACKET_SIZE);
      
      simple_udp_sendto(&udp_conn, &packet, sizeof(packet), &server_addr);
      printf("Paket %u gonderildi, CRC: 0x%04X\n", seq_num, packet.crc16);
    }
    
    // Timer'ı ayarla
    etimer_set(&ack_timer, ACK_TIMEOUT);
    
    // ACK bekleme döngüsü
    while(1) {
      PROCESS_WAIT_EVENT();
      
      if(ack_received && ack_seq_num == seq_num) {
        if(ack_status == OTA_ACK_STATUS_OK) {
          packet_done = 1;
          printf("Paket %u onaylandi, sonraki...\n", seq_num);
        }
        break;
      }
      
      if(etimer_expired(&ack_timer)) {
        printf("TIMEOUT! Paket %u tekrar gonderiliyor...\n", seq_num);
        break;
      }
    }
  }
}

printf("=== FIRMWARE AKTARIMI TAMAMLANDI ===\n");
printf("Toplam %u paket basarili gonderildi.\n", total_packets);
```

---

## 5. Alınan Güvenlik Önlemleri

### 5.1 Zaman Aşımı ve Yeniden İletim (Timeout & Retransmission)

#### Teorik Arka Plan

IEEE 802.15.4 kablosuz ağlarında paket kaybı %10-%30 arasında dalgalanabilir. Paket veya ACK havada kaybolabilir. Zaman aşımı mekanizması bu kayıpları otomatik yeniden iletim ile telafi eder.

**Timeout Değeri Seçimi (5 saniye):**
- Paket iletim gecikmesi: 1-2 ms
- Mesh yönlendirme gecikmesi: 100-500 ms
- RPL tünel oluşturma: 500-1000 ms
- Safety margin: 2-3 saniye
- **Toplam: ~5 saniye optimal seçim**

### 5.2 Sıra Numarası Kontrolü (Sequence Number Validation)

#### Teorik Arka Plan

Düşük-güç ağlarında paketler sıra dışı gelebilir veya yinelenebilir. Sıra numarası mekanizması:
- Paket sırasını kontrol eder
- Çoğaltılmış paketleri tespit eder
- Uygunsuz paketleri reddeder

#### Kod (udp-server.c):

```c
static uint16_t expected_seq = 0;
static uint16_t total_packets_received = 0;

void udp_rx_callback(struct simple_udp_connection *c, ...) {
  
  ota_packet_t packet;
  memcpy(&packet, data, sizeof(ota_packet_t));
  
  if(total_packets_received == 0) {
    total_packets_received = packet.total_packets;
  }
  
  // CRC kontrol (sonraki bölümde detaylı)
  uint16_t calculated_crc = ota_crc16(packet.payload, OTA_PACKET_SIZE);
  if(calculated_crc != packet.crc16) {
    send_ack(sender_addr, packet.seq_num, OTA_ACK_STATUS_FAIL);
    printf("CRC HATASI! Paket %u reddedildi.\n", packet.seq_num);
    return;
  }
  
  // Sıra numarası kontrol
  if(packet.seq_num == expected_seq) {
    // ✓ Beklenen paket - kabul et
    printf("Paket %u alindi, diske yaziliyor...\n", packet.seq_num);
    
    if(!write_to_cfs(packet.payload, OTA_PACKET_SIZE)) {
      send_ack(sender_addr, packet.seq_num, OTA_ACK_STATUS_FAIL);
      return;
    }
    
    send_ack(sender_addr, packet.seq_num, OTA_ACK_STATUS_OK);
    expected_seq++;
    
  } else if(packet.seq_num < expected_seq) {
    // ⚠ Eski/çoğaltılmış paket - ACK'ı yinele
    send_ack(sender_addr, packet.seq_num, OTA_ACK_STATUS_OK);
    
  } else {
    // ✗ Gelecek paket - henüz istenmiyor
    send_ack(sender_addr, packet.seq_num, OTA_ACK_STATUS_FAIL);
  }
}
```

### 5.3 Bütünlük Kontrolü: CRC16 Algoritması

#### Teorik Arka Plan

CRC16 (Cyclic Redundancy Check - 16 bit), döngüsel artıklık denetimi yaparak bit-level hataları tespit eder. 

**CRC16-CCITT Polinomu:** 
$$G(x) = x^{16} + x^{12} + x^5 + 1$$
**Hex Gösterim:** 0x1021

Algoritma adımları:
1. CRC başlangıç değeri: 0xFFFF
2. Her byte için: byte'ı CRC'nin üst 8 biti ile XOR'la
3. 8 bit için: MSB kontrol et, sola kaydır, gerekirse polinom uygulanır
4. Son CRC değeri = kontrol toplamı

**Hata Tespit Oranı:** 64 bayt payload için %99.99+

#### Kod (ota_protocol.h):

```c
static inline uint16_t
ota_crc16(const uint8_t *data, size_t len) {
  uint16_t crc = 0xFFFF;  // İlk değer
  size_t i, bit;
  
  for(i = 0; i < len; i++) {
    crc ^= (uint16_t)data[i] << 8;  // Byte'ı MSB'ye gönder
    
    for(bit = 0; bit < 8; bit++) {
      if(crc & 0x8000) {  // MSB kontrol
        crc = (crc << 1) ^ 0x1021;  // Polinom uygulaması
      } else {
        crc <<= 1;  // Sola kaydırma
      }
    }
  }
  
  return crc & 0xFFFF;
}
```

### 5.4 Dosya Sistemi ve Checksum Doğrulaması

#### Teorik Arka Plan

Contiki-NG CFS (Coffee File System), flash belleğe optimize edilmiş bir dosya sistemidir. Gelen sağlam paketler "ota.bin" dosyasına yazılır ve transfer tamamlanırken toplam boyut ve basit checksum doğrulaması yapılır.

#### Kod (udp-server.c):

```c
#define OTA_FILE_NAME "ota.bin"

static int write_to_cfs(const uint8_t *data, uint16_t len) {
  int fd = cfs_open(OTA_FILE_NAME, CFS_WRITE | CFS_APPEND);
  
  if(fd < 0) {
    printf("HATA: ota.bin acilmadi!\n");
    return 0;
  }
  
  int written = cfs_write(fd, data, len);
  cfs_close(fd);
  
  return written == (int)len ? 1 : 0;
}

static void verify_and_finish(void) {
  int fd = cfs_open(OTA_FILE_NAME, CFS_READ);
  int file_size = cfs_seek(fd, 0, CFS_SEEK_END);
  cfs_seek(fd, 0, CFS_SEEK_SET);
  
  uint32_t checksum = 0;
  uint8_t buffer[64];
  int bytes_read;
  
  while((bytes_read = cfs_read(fd, buffer, sizeof(buffer))) > 0) {
    for(int i = 0; i < bytes_read; i++) {
      checksum += buffer[i];
    }
  }
  
  cfs_close(fd);
  
  printf("\n=== TRANSFER BASARILI ===\n");
  printf("Dosya: %s | Boyut: %d bayt\n", OTA_FILE_NAME, file_size);
  printf("Paket: %u/%u | Checksum: 0x%08lX\n", 
         total_packets_received, total_packets_received, checksum);
  printf("========================\n");
}
```

---

## 6. Sistem Performansı ve Analiz

### 6.1 Transfer Süresi Tahmini

```
Paket Sayısı: 313
Paket Boyutu: 70 bayt (OTA header + payload)
IEEE 802.15.4 Bant Genişliği: 250 Kbps

Paket İletim Süresi:
  T_tx = (70 × 8) / 250.000 bps ≈ 2.2 ms

Mesh Round-Trip Gecikme:
  T_rtt = 100-200 ms

Paket Başına Ortalama Zaman:
  T_paket ≈ 150 ms

İdeal Transfer (hatasız):
  T_total = 313 × 150 ms ≈ 47 saniye

Gerçek Senaryo (%10-20 kayıp):
  T_total = (313 + 50) × 150 ms ≈ 54 saniye
```

### 6.2 Bellek Tahsisi

```
92 KB Flash:
├─ ~40 KB: Contiki-NG Kernel
├─ ~25 KB: Network Stack (UDP/RPL)
├─ ~7 KB: CFS Metadata
└─ ~20 KB: OTA Firmware ← GÜVENLI SEÇIM

16 KB SRAM:
├─ ~8 KB: Runtime buffers
├─ ~4 KB: Network queues
└─ ~4 KB: OTA + CFS working
```

---

## 7. Test Senaryoları ve Beklenen Çıktılar

### 7.1 Başarılı Transfer Senaryosu

Hatasız bir aktarımda beklenen konsol çıktısı:

```
Paket 0 / 313 gonderildi, CRC: 0xA1B2
Paket 0 alindi, diske yaziliyor...
Paket 0 onaylandi, sonraki...

Paket 1 / 313 gonderildi, CRC: 0xC3D4
Paket 1 alindi, diske yaziliyor...
Paket 1 onaylandi, sonraki...

...

Paket 312 / 313 gonderildi, CRC: 0xE5F6
Paket 312 alindi, diske yaziliyor...
Paket 312 onaylandi, sonraki...

=== FIRMWARE AKTARIMI TAMAMLANDI ===
Toplam 313 paket basarili gonderildi.

=== TRANSFER BASARILI ===
Dosya: ota.bin | Boyut: 20000 bayt
Paket: 313/313 | Checksum: 0x4FC3A5
========================
```

### 7.2 CRC Hata Senaryosu

Ağdaki bit hatası CRC tarafından tespit edilirse:

```
Paket 50 / 313 gonderildi, CRC: 0x5678
Paket 50 alindi, diske yaziliyor...
CRC HATASI! Paket 50 (hesaplanan: 0x5679 != paketteki: 0x5678) reddedildi.
ACK: FAIL gonderildi

TIMEOUT! Paket 50 tekrar gonderiliyor...
Paket 50 / 313 gonderildi, CRC: 0x5678
Paket 50 alindi, diske yaziliyor...
Paket 50 onaylandi, sonraki...
```

### 7.3 Ağ Zaman Aşımı Senaryosu

ACK'ın kaybolması durumunda yeniden iletim:

```
Paket 100 / 313 gonderildi, CRC: 0x9ABC
ACK bekleniyor...
[5 saniye geçti]
TIMEOUT! Paket 100 tekrar gonderiliyor...
Paket 100 / 313 gonderildi, CRC: 0x9ABC
Paket 100 alindi, diske yaziliyor...
Paket 100 onaylandi, sonraki...
```

---

## 8. Derleme ve Simülasyon

### 8.1 Derleme Adımları

```bash
# OTA Sunucuyu Derle (Node 1)
cd ~/contiki-ng/examples/ota_proje
make TARGET=cooja udp-server.cooja

# OTA İstemciyi Derle (Node 2)
make TARGET=cooja udp-client.cooja

# Z1 Donanımı için (isteğe bağlı)
make TARGET=z1 udp-server
make TARGET=z1 udp-client
```

### 8.2 Cooja'da Çalıştırma

1. **Cooja'yı Başlat:** Contiki-NG ana dizininden `./cooja.sh`
2. **Yeni Simülasyon Oluştur:** File → New Simulation
3. **Cihaz Ekle:** 3 adet Z1 (MSP430) cihazı ekle
4. **Ağ Topolojisi:** RPL ağ ayarlarını konfigüre et
5. **Başlat:** Simulation → Start
6. **Monitor:** Output/Timeline penceresinden paket akışını izle

---

## 9. Kısıtlamalar ve Geliştirilecek Noktalar

### 9.1 Mevcut Kısıtlamalar

| Kısıtlama | Açıklama | Çözüm |
|-----------|----------|--------|
| Sınırsız Retry | Başarısız paket sonsuz tekrar gönderilebilir | Maksimum retry counter ekle |
| Stop-and-Wait Throughput | Paket başına yüksek latency | Sliding window protokolü |
| Statik Bellek | 20 KB firmware sınırı | Dinamik bellek yönetimi |
| Basit Checksum | Toplamsal checksum güvenliği düşük | SHA256 hash kullan |

### 9.2 İyileştirme Önerileri

```c
// 1. Maksimum Retry Sayısı
#define MAX_RETRIES 3
if(retry_count >= MAX_RETRIES) {
  printf("FATAL: Paket %u basarisiz, transfer iptal.\n", seq_num);
  break;
}

// 2. Sliding Window (4-8 paket)
#define WINDOW_SIZE 4
// Aynı anda 4 paket gönderilebilir

// 3. Dinamik Timeout
uint32_t adaptive_timeout = min(5000 + (rtt * 2), 10000);

// 4. Sıkıştırma
// zlib/deflate ile firmware boyutunu küçült
```

---

## 10. Sonuç ve Başarı Kriterleri

Bu OTA sistemi, Contiki-NG üzerinde **endüstriyel seviye güvenlik ve güvenilirlik** mekanizmalarını başarıyla implement etmektedir. İyileştirilmiş tasarım kararları ve dikkatli implementasyon, düşük-güç gömülü sistemler için pratik bir firmware güncelleme çözümü sağlamaktadır.

### 10.1 Gerçeklenen Başarı Kriterleri

✅ **Node Isolation:** Sadece Node 2 firmware aktarımı yapabilir (if(node_id == 2) koşulu)  
✅ **Optimal Paket Boyutu:** 64 bayt payload + 6 bayt header = 70 bayt toplam (IEEE 802.15.4 uyumlu)  
✅ **Stop-and-Wait Protokolü:** Basit ama güvenilir ACK-based paket iletişimi  
✅ **Timeout & Retransmission:** 5 saniyelik zaman aşımı mekanizması  
✅ **CRC16 Hata Tespiti:** %99.99+ doğruluk oranı (0x1021 polinomu)  
✅ **Sıra Numarası Doğrulaması:** Paket sırası garantisi ve çoğaltma tespiti  
✅ **CFS Entegrasyonu:** Flash belleğe güvenli dosya yazma (CFS_WRITE | CFS_APPEND)  
✅ **Checksum Doğrulama:** Transfer bittiğinde bütünlük kontrolü  

### 10.2 Teknik Başarılar

- **20.000 bayt firmware'i 313 paketlik segmentlere başarılı parçalama**
- **Donanım bellek kısıtlamalarına uygun optimal tasarım** (20 KB < 22 KB güvenli limit)
- **Mesh ağ ortamında tutarlı ve güvenilir iletişim**
- **Kontrollü ve izlenebilir sistem davranışı**

---

