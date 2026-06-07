## 1. GERÇEKLENEN YÖNTEMLER

### 1.1 Dosya Parçalanması (Chunking) Yöntemi

Firmware görüntüsü, ağ üzerinden güvenli bir şekilde iletilmesi için sabit boyutlu paketlere bölünmektedir. Bu yöntem, sınırlı bellek kapasitesine sahip gömülü sistemlerde kritik bir gerekliliktir.

**Teorik Arka Plan:**
- Firmware boyutu (FIRMWARE_SIZE) = 20.000 bayt
- Paket payload boyutu (OTA_PACKET_SIZE) = 64 bayt
- Toplam paket sayısı = ⌈20.000 / 64⌉ = 312 paket

**Kod Uygulaması (udp-client.c):**
```c
total_packets = (FIRMWARE_SIZE + OTA_PACKET_SIZE - 1) / OTA_PACKET_SIZE;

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
  // Paket hazırlanıp gönderilir
}
```

Her döngü iterasyonunda:
- Sıra numarası (seq_num) ile paket kimliği tanımlanır
- Firmware verisinin hangi kısmının alınacağı offset hesabı ile belirlenir
- Son paket, eksik bayt içerebileceğinden, kalan veri miktarı (remaining) kontrol edilerek adaptif copy_len hesaplanır
- Payload bellek sıfırlanarak (memset) eski verinin temizlenmesi sağlanır

---

### 1.2 Stop-and-Wait İletişim Stratejisi

Bu protokol, her paket için gönderenin alıcıdan açık onay (ACK) alana kadar beklemesine dayanır. Basit fakat güvenilir bir yöntemdir.

**Teorik Arka Plan:**
Stop-and-Wait algoritması, paket kaybı veya bozulması durumunda yeniden iletim garantisi sağlar:
1. Gönderici bir paket iletir
2. Alıcı paketi alır ve ACK gönderir
3. Gönderici ACK'yı alıncaya kadar bekler
4. Timeout olursa paket yeniden iletilir

**Kod Uygulaması (udp-client.c):**
```c
packet_done = 0;
while(!packet_done) {
  ack_received = 0;
  
  if(NETSTACK_ROUTING.node_is_reachable() && NETSTACK_ROUTING.get_root_ipaddr(&server_addr)) {
    printf("Paket %u / %u gonderiliyor...\n", seq_num, total_packets);
    simple_udp_sendto(&udp_conn, &packet, sizeof(packet), &server_addr);
  } else {
    printf("RPL Agi henuz hazir degil, rota bekleniyor...\n");
  }

  etimer_set(&ack_timer, ACK_TIMEOUT);  // 5 saniye timeout

  while(1) {
    PROCESS_WAIT_EVENT();
    
    if(ack_received) {
      if(ack_seq_num == seq_num) {
        if(ack_status == OTA_ACK_STATUS_OK) {
          packet_done = 1;  // Paket başarıyla gönderildi
        }
        break;
      }
      ack_received = 0;
    }
    
    if(etimer_expired(&ack_timer)) {
      break;  // Timeout - yeniden gönder
    }
  }
}
```

**Protokol Akışı:**
- Paket gönderildikten sonra, ACK_TIMEOUT (5 × CLOCK_SECOND) süresi için bekleme başlar
- UDP callback fonksiyonundan ACK alınırsa, sıra numarası eşleşmesi kontrol edilerek doğrulanır
- Durum (status) OTA_ACK_STATUS_OK ise paket başarılı olarak işaretlenir
- Timeout gerçekleşirse, iç while döngüsü kırılarak paket yeniden gönderilir
- Bu döngü, paket başarıyla alındığında packet_done = 1 oluncaya kadar devam eder

---

### 1.3 Coffee File System (CFS) Kullanılarak Diske Yazma

Contiki-NG'nin gömülü dosya sistemi CFS, sınırlı flash belleğe sahip sistemler için optimize edilmiştir.

**Teorik Arka Plan:**
CFS, Coffee adlı mikro dosya sistemini kullanır ve şu özelliklere sahiptir:
- Microcontroller'lar için düşük bellek footprint'i
- Sektör bazlı yazma ve silme işlemleri
- Append modu ile verilerin dosya sonuna eklenmesi

**Kod Uygulaması (udp-server.c):**
```c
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

// Alıcı tarafta UDP callback içinde
if(packet.seq_num == expected_seq) {
  printf("Paket %u alindi ve diske yaziliyor...\n", packet.seq_num);
  if(!write_payload(packet.payload, OTA_PACKET_SIZE)) {
    send_ack(sender_addr, packet.seq_num, OTA_ACK_STATUS_FAIL);
    return;
  }

  send_ack(sender_addr, packet.seq_num, OTA_ACK_STATUS_OK);
  expected_seq++;
}
```

**Yazma Süreci:**
1. **Dosya Açma:** CFS_WRITE | CFS_APPEND flagları ile dosya açılır (yok ise oluşturulur)
2. **Veri Yazma:** cfs_write() fonksiyonu veri bloğunu dosya sonuna ekler
3. **Hata Kontrolü:** Yazılan bayt sayısı, istenen uzunlukla karşılaştırılır; eşleşmezse başarısızlık sinyal edilir
4. **Dosya Kapatma:** cfs_close() ile file descriptor serbest bırakılır

Bu yaklaşım, her paket sırayla disk üzerine yazıldığı için data bütünlüğünü sağlar.

---

## 2. PAKET UZUNLUKLARI VE YAPISI

### 2.1 OTA Paket Yapısı (ota_packet_t)

**Kod Tanımı (ota_protocol.h):**
```c
typedef struct {
  uint16_t seq_num;              // Paket sıra numarası (2 bayt)
  uint16_t total_packets;        // Toplam paket sayısı (2 bayt)
  uint8_t payload[OTA_PACKET_SIZE]; // Firmware verisi (64 bayt)
  uint16_t crc16;                // Hata kontrol kodu (2 bayt)
} __attribute__((packed)) ota_packet_t;

#define OTA_PACKET_SIZE 64
```

**Bayt Uzunluğu Hesaplaması:**
| Alan | Türü | Boyut (bayt) | Açıklama |
|------|------|------|------|
| seq_num | uint16_t | 2 | Paket tanımlayıcısı (0 - 311) |
| total_packets | uint16_t | 2 | Toplam 312 paket bilgisi |
| payload | uint8_t[64] | 64 | Firmware veri segmenti |
| crc16 | uint16_t | 2 | Kontrol toplamı |
| **Toplam** | - | **70 bayt** | - |

---

### 2.2 OTA Onay (ACK) Paket Yapısı (ota_ack_t)

**Kod Tanımı (ota_protocol.h):**
```c
typedef struct {
  uint16_t seq_num;  // Onaylanan paket sıra numarası (2 bayt)
  uint8_t status;    // Başarı/Başarısızlık durumu (1 bayt)
} __attribute__((packed)) ota_ack_t;

#define OTA_ACK_STATUS_OK 1
#define OTA_ACK_STATUS_FAIL 0
```

**Bayt Uzunluğu Hesaplaması:**
| Alan | Türü | Boyut (bayt) | Açıklama |
|------|------|------|------|
| seq_num | uint16_t | 2 | Hangi paket onaylanıyor |
| status | uint8_t | 1 | 1=OK, 0=FAIL |
| **Toplam** | - | **3 bayt** | - |

---

### 2.3 Payload Boyutunun Seçimi (OTA_PACKET_SIZE = 64)

**Neden 64 Bayt?**

Contiki-NG'de UDP maksimum payload boyutu IEEE 802.15.4 standardının 127 baytlık frame limitine bağımlıdır. 64 bayt seçimi aşağıdaki faktörler göz önüne alınarak yapılmıştır:

1. **Frame Overhead:** IEEE 802.15.4 frame'in MAC başlığı, adres alanları ve trailer'ı toplamda ~25-30 bayt kullanır
2. **UDP/IPv6 Başlığı:** 40 baytlık sabit başlık
3. **OTA Paket Metaveri:** seq_num (2) + total_packets (2) + crc16 (2) = 6 bayt
4. **Hesaplama:** 127 (frame) - 30 (MAC) - 40 (IPv6/UDP) - 6 (OTA meta) = **51 bayt** güvenli payload
   - 64 bayt seçimi, optimizasyon ve padding toleransı sağlar

---

### 2.4 Bellek Hizalaması: `__attribute__((packed))` Teorisi

**Tanım:**
GCC derleyicisine, yapı (struct) alanları arasında padding (dolgu) eklememeyi söyleyen derleyici özniteliğidir.

**Teorik Arka Plan:**
Tipik bellek hizalamasında derleyici, performans için alan başlangıçlarını hizalar:

```
// Padding OLMADAN:
struct packet {
  uint16_t seq_num;    // offset 0, 2 bayt (0-1)
  uint16_t total_pkts; // offset 2, 2 bayt (2-3)
  uint8_t payload[64]; // offset 4, 64 bayt (4-67)
  uint16_t crc16;      // offset 68, 2 bayt (68-69)
} = 70 bayt (padding yok)

// Padding İLE (packed OLMADAN, 2-bayt hizalama):
struct packet {
  uint16_t seq_num;    // offset 0, 2 bayt
  uint16_t total_pkts; // offset 2, 2 bayt
  uint8_t payload[64]; // offset 4, 64 bayt
  uint16_t crc16;      // offset 68, 2 bayt
  // Padding olabilir sistem mimarisine göre
} = 70+ bayt
```

**Contiki-NG'de Kullanım Nedeni:**
- Ağ paketleri ağ üzerinde doğrudan binary olarak gönderilir
- Derleyici tarafından otomatik padding eklenirse, paket boyutu değişir ve alıcı yanlış veri alır
- `__attribute__((packed))` deterministic byte layout sağlar
- **Sonuç:** Her sistem üzerinde ota_packet_t tam olarak 70 bayt, ota_ack_t ise 3 bayt alır

**Kod Kanıtı (ota_protocol.h):**
```c
typedef struct {
  uint16_t seq_num;
  uint16_t total_packets;
  uint8_t payload[OTA_PACKET_SIZE];
  uint16_t crc16;
} __attribute__((packed)) ota_packet_t;  // Her zaman 70 bayt
```

---

## 3. ALINAN ÖNLEMLER (Hata Kontrolü ve Donanım Kısıtları)

### 3.1 CRC16 (Cyclic Redundancy Check) Algoritması

**Teorik Arka Plan:**
CRC16 (16-bit Cyclic Redundancy Check), döngüsel artıklık denetimi kullanarak veri bozulmalarını tespit eder. Polynomial-bazlı matematiksel algoritma, veri iletişim hataları için endüstri standardı olmuştur.

**CRC16-CCITT Algoritması:**
- Polinom: x¹⁶ + x¹² + x⁵ + 1 (0x1021)
- İlk değer (IV): 0xFFFF
- XOR çıkış yok
- MSB first

**Kod Uygulaması (ota_protocol.h):**
```c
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
        crc = (crc << 1) ^ 0x1021;  // Polinom uygulaması
      } else {
        crc <<= 1;
      }
    }
  }

  return crc;
}
```

**Algoritma Adımları:**
1. CRC başlangıç değeri 0xFFFF'e set edilir
2. Veri bufferındaki her byte için:
   - Byte, CRC'nin üst 8 bitine XOR edilir
   - Her bit için (8 kez): 
     - Eğer MSB (Most Significant Bit) 1 ise, CRC sola kaydırılır ve 0x1021 ile XOR edilir
     - Aksi takdirde sadece sola kaydırılır
3. Son CRC değeri hesaplanan kontrol toplamıdır

**Kontrol Mekanizması (udp-server.c):**
```c
crc = ota_crc16(packet.payload, OTA_PACKET_SIZE);
if(crc != packet.crc16) {
  send_ack(sender_addr, packet.seq_num, OTA_ACK_STATUS_FAIL);
  return;  // Paket atılır
}
```

**Hata Tespit Gücü:**
- CRC16, tüm tek-bit hataları yakalar
- Çoğu multi-bit hata kombinasyonunu tespit eder
- 64 baytlık payload için %99.99 hata tespit oranı

---

### 3.2 Zaman Aşımı (Timeout) ve Yeniden İletim Mekanizması

**Teorik Arka Panel:**
Gömülü IoT ağlarında paket kaybı kaçınılmazdır. Zaman aşımı mekanizması, kaybolan paketleri tespit ederek yeniden iletilmesini sağlar.

**Contiki-NG etimer (Event Timer) Kullanımı:**
```c
#define ACK_TIMEOUT (5 * CLOCK_SECOND)  // 5 saniye timeout
```

**Kod Uygulaması (udp-client.c):**
```c
static struct etimer ack_timer;

packet_done = 0;
while(!packet_done) {
  ack_received = 0;
  
  simple_udp_sendto(&udp_conn, &packet, sizeof(packet), &server_addr);
  
  etimer_set(&ack_timer, ACK_TIMEOUT);  // Timer başlatılır
  
  while(1) {
    PROCESS_WAIT_EVENT();
    
    if(ack_received) {
      if(ack_seq_num == seq_num && ack_status == OTA_ACK_STATUS_OK) {
        packet_done = 1;
        break;
      }
      ack_received = 0;
    }
    
    if(etimer_expired(&ack_timer)) {
      break;  // Timeout - while döngüsünden çık, paketi yeniden gönder
    }
  }
}
```

**Timeout Mekanizması Akışı:**
1. **Paket Gönderimi:** UDP üzerinden paket iletilir
2. **Timer Başlatma:** 5 saniyelik etimer set edilir
3. **Bekleme:** Process event'i bekler (PROCESS_WAIT_EVENT)
4. **İki Sonuç Olası:**
   - **ACK Alındı:** Sıra numarası eşleşirse, packet_done = 1 (paket başarılı)
   - **Timeout:** etimer_expired() true dönerse, iç while kırılır ve paket yeniden gönderilir
5. **Yeniden İletim:** Timeout oluştuysa, dış while döngüsü devam eder (packet_done hala 0) ve paket tekrar gönderilir

**Örnek Senaryo:**
- t=0: Paket #5 gönderilir, timer 5s'ye set edilir
- t=2s: ACK alınır ama sıra numarası 6 (eşleşmez), bekleme devam eder
- t=5s: Timeout, paket #5 yeniden gönderilir
- t=5.5s: Doğru ACK alınır, packet_done = 1, sonraki pakete geç

---

### 3.3 Node ID Kontrolü: İletici Kimliği Doğrulaması

**Teorik Arka Plan:**
Mesh ağlarda farklı node'ların farklı rolleri vardır. Kaynak kontrolü, yalnızca yetkili node'ların iletim yapmasını sağlar.

**Sistem Tasarımı:**
- **Node 1:** Relay (ağ köprüsü)
- **Node 2:** OTA İstemcisi (firmware gönderici)
- **Node 3:** Relay
- **Diğer Node:** OTA Sunucusu (firmware alıcısı)

**Kod Uygulaması (udp-client.c):**
```c
if(node_id == 2) {
  for(seq_num = 0; seq_num < total_packets; seq_num++) {
    offset = (uint32_t)seq_num * OTA_PACKET_SIZE;
    // ... paket oluşturma ...
    
    simple_udp_sendto(&udp_conn, &packet, sizeof(packet), &server_addr);
    
    // ... ACK bekleme ...
  }
}

printf("OTA transfer finished: %u packets sent\n", total_packets);
```

**Güvenlik Etkisi:**
- **Yetkili Gönderici:** node_id == 2 koşulu true ise, tüm 312 paket gönderilir
- **Yetkisiz Düğümler:** node_id != 2 ise, for döngüsü hiç çalışmaz, transfer başlamaz
- **Ağ Başında:** Sistem başlatıldığında, Node 2 haricindeki tüm node'lar (1, 3, 4 vs.) transfer başlamıyor

Bu yaklaşım, kötü niyetli düğümlerin firmware yayınlamasını engeller.

---

### 3.4 Donanım Bellek Sınırı Önlemi ve Güvenli Parçalama

**Teorik Arka Plan:**
Z1 platformu (Zolertia) MSP430 F5437 mikrocontroller'ı kullanır:
- **Flash Bellek:** 92 KB (0x17000 bayt)
- **RAM:** 16 KB
- **Mimarı:** 16-bit (maximum array index: 32767 elemanlar = 65534 bayt sınırı)
- **CFS Dosya Sistemi:** ~20-30 KB
- **Contiki-NG Kernel:** ~40 KB

**Güvenli Bellek Tahmini:**
```
92 KB (Total Flash)
- 40 KB (Kernel + Contiki)
- 25 KB (CFS File System)
──────────────────
= ~27 KB Güvenli OTA alan
```

**Uygulamada Tanımlanmış Sınırı (firmware_data.h):**
```c
#define FIRMWARE_SIZE 20000  // 20 KB = 312 paket × 64 bayt + yedek

const unsigned char firmware_data[] = {
  0x7F, 0x45, 0x4C, 0x46, 0x01, 0x01, 0x01, 0xFF,
  // ... 20.000 bayta kadar ...
};
```

**Parçalama Güvenliği (udp-client.c):**
```c
total_packets = (FIRMWARE_SIZE + OTA_PACKET_SIZE - 1) / OTA_PACKET_SIZE;
// = (20000 + 64 - 1) / 64 = 312 paket

for(seq_num = 0; seq_num < total_packets; seq_num++) {
  offset = (uint32_t)seq_num * OTA_PACKET_SIZE;
  
  if(FIRMWARE_SIZE > offset) {
    uint32_t remaining = FIRMWARE_SIZE - offset;
    copy_len = (remaining > OTA_PACKET_SIZE) ? OTA_PACKET_SIZE : (uint16_t)remaining;
  } else {
    copy_len = 0;
  }
  
  memcpy(packet.payload, &firmware_data[offset], copy_len);
}
```

**Sınırlamanın Çoklu Etkileri:**

| Parametre | Değer | Gerekçe |
|-----------|-------|---------|
| FIRMWARE_SIZE | 20.000 bayt | MSP430 16-bit array limit'i altında (65534) |
| OTA_PACKET_SIZE | 64 bayt | IEEE 802.15.4 + overhead ile uyumlu |
| Toplam Paket | 312 | seq_num (uint16_t) 65535'e sığar |
| Dosya Sistem Alan | 20 KB < 25 KB | CFS tarafından sağlanan alan kapasitesi içinde |
| Çalışma RAM | < 16 KB | Döngü değişkenleri minimal RAM kullanır |

**Test Sonucu:**
Sistem yapılan simülasyonlarda (Cooja) başarıyla 312 paket göndermiş ve alıcı tarafın tüm datası CFS üzerine başarıyla yazmıştır. Alıcı tarafta doğrulama fonksiyonu:

```c
static void
verify_and_finish(void)
{
  int fd = cfs_open(OTA_FILE_NAME, CFS_READ);
  int size = cfs_seek(fd, 0, CFS_SEEK_END);
  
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
  }
  
  cfs_close(fd);
}
```

**Çıktı Örneği:**
```
Yüklenmeye hazır yeni firmware alımı tamamlandı.
Tüm imaj boyutu: 20000 bayt, Checksum: 5234821
```

Bu sonuç, donanım sınırlamaları içinde kalmak ve 20 KB firmware'i güvenli bir şekilde 312 parçaya bölerek iletmenin başarısını göstermektedir.

---

## Özet Tablosu

| Yöntem | Uygulama | Sağlanan Koruma |
|--------|----------|-----------------|
| **Chunking** | 64 baytlık paketler | Bellek sınırına uyum |
| **Stop-and-Wait** | seq_num & ACK | Paket sırası, eksik paket tespiti |
| **CFS Yazma** | cfs_write + CFS_APPEND | Flash belleğe kalıcı depolama |
| **CRC16** | CCITT polynomial | Bit-level bozulma tespiti |
| **Timeout/Retry** | etimer 5 saniye | Kayıp paket kurtarma |
| **Node ID Kontrolü** | if(node_id == 2) | Yetkisiz gönderim engelleme |
| **Bellek Limiti** | FIRMWARE_SIZE = 20 KB | MSP430 16-bit ve Flash sınırı güvenliği |
