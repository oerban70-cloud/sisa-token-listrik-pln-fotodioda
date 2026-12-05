// Sisa Token Listrik PLN — baca kedip LED meteran pakai fotodioda
//
// Meteran listrik prabayar PLN punya LED merah berlabel "imp/kWh" yang
// berkedip setiap kali sejumlah energi terpakai. Konstanta meteran umum
// (mis. ITRON, sesuai SPLN D3.009-1:2010) adalah 1000 imp/kWh, artinya
// SETIAP kedipan = 1 watt-jam. Alat ini menempelkan fotodioda di depan
// LED meteran, menghitung kedipannya, lalu menampilkan sisa token (kWh)
// dan daya sesaat (W) di OLED. Buzzer berbunyi bila sisa token di bawah
// ambang peringatan, dan notifikasi Telegram terkirim bila USE_TELEGRAM 1.
//
// AMAN: pembacaan 100% optik dari luar meteran — tidak membuka segel,
// tidak menyentuh kabel PLN, tidak ada sambungan listrik ke meteran.
// Tempel fotodioda dengan selotip hitam di depan LED meteran supaya
// cahaya ruangan tidak mengganggu pembacaan.
//
// Wiring (lihat schematic.png):
//   Fotodioda BPW34: katoda -> 3V3, anoda -> GPIO34 + resistor 10k ke GND
//   OLED SSD1306 128x64 I2C (0x3C): SDA -> GPIO21, SCL -> GPIO22, VCC -> 3V3
//   Buzzer aktif 5V: + -> GPIO25, - -> GND
//   Tombol tambah token: GPIO14 -> GND (INPUT_PULLUP, tekan = tambah 20 kWh)
//
// Token dimasukkan lewat Serial Monitor (ketik angka kWh lalu Enter) atau
// tombol (tiap tekan tambah TOKEN_TAMBAH_KWH). Sisa token disimpan di RAM;
// matikan alat = hitungan pulsa mulai dari nol lagi (sisa token terakhir
// tetap tersimpan di variabel selama alat menyala).
//
// Terverifikasi compile: lihat README.md.

// Telegram (opsional — set 1 bila mau notifikasi saat token menipis)
#define USE_TELEGRAM 0

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#if USE_TELEGRAM
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>
#include <ArduinoJson.h>
#endif

// ---------------- KONFIGURASI (ubah di sini) ----------------

// Pin
const uint8_t PIN_FOTODIODA   = 34;  // ADC1, hanya input
const uint8_t PIN_BUZZER      = 25;  // buzzer aktif, HIGH = bunyi
const uint8_t PIN_TOMBOL      = 14;  // tombol ke GND, INPUT_PULLUP
const uint8_t PIN_SDA         = 21;  // OLED SDA
const uint8_t PIN_SCL         = 22;  // OLED SCL

// Konstanta meteran PLN (Terverifikasi: spesifikasi meter prabayar ITRON,
// "Meter Konstan 1000 pulse/kWh", standar SPLN D3.009-1:2010. Cek tulisan
// "imp/kWh" di meteranmu — kalau tertulis 1600 atau 3200, ubah angka ini.)
const uint16_t PULSA_PER_KWH = 1000;  // kedipan LED per 1 kWh

// Ambang baca fotodioda (ADC 12-bit, 0-4095). Fotodioda: gelap ~ di bawah
// 400, LED meteran menyala ~ di atas 2500 (tergantung jarak/tempel).
// Kalau pembacaan tidak stabil, naikkan/turunkan AMBANG_TERANG.
const uint16_t AMBANG_TERANG = 1500;  // ADC di atas ini = LED menyala
const uint16_t AMBANG_GELAP  = 800;   // ADC di bawah ini = LED padam (histeresis)

// Debounce kedipan: LED meteran menyala beberapa puluh ms per kedip.
// Abaikan perubahan level yang lebih cepat dari ini (pantulan cahaya).
const uint32_t DEBOUNCE_KEDIP_MS = 50;

// Token dan peringatan
const float TOKEN_AWAL_KWH       = 20.0;  // sisa token saat alat dinyalakan
const float TOKEN_TAMBAH_KWH     = 20.0;  // tiap tekan tombol = tambah ini
const float AMBANG_PERINGATAN_KWH = 5.0;  // di bawah ini buzzer + Telegram
const uint32_t INTERVAL_BUNYI_MS = 10000; // bunyi ulang tiap 10 detik
const uint16_t DURASI_BUNYI_MS   = 300;   // sekali bunyi 300 ms

// OLED SSD1306 128x64, alamat I2C 0x3C
const uint8_t  LEBAR_OLED   = 128;
const uint8_t  TINGGI_OLED  = 64;
const uint8_t  ALAMAT_OLED  = 0x3C;
const uint32_t INTERVAL_OLED_MS = 500;  // refresh layar tiap 500 ms

// Telegram (opsional) — diatur di atas file, di dekat include.
//   USE_TELEGRAM (0) — kirim notifikasi Telegram. Set 1 untuk aktif.
#if USE_TELEGRAM
const char* WIFI_SSID = "NamaWiFi";
const char* WIFI_PASS = "SandiWiFi";
const char* BOT_TOKEN = "123456:ABC-token-bot";
const char* CHAT_ID   = "123456789";
#endif

// ---------------- STATE ----------------

Adafruit_SSD1306 oled(LEBAR_OLED, TINGGI_OLED, &Wire, -1);

#if USE_TELEGRAM
WiFiClientSecure clientTelegram;
UniversalTelegramBot bot(BOT_TOKEN, clientTelegram);
#endif

volatile uint32_t jumlahPulsa = 0;   // total kedipan sejak alat nyala
uint32_t pulsaTerakhirMs = 0;        // waktu kedipan terakhir (debounce)
uint32_t waktuPulsaSebelumnyaMs = 0; // untuk hitung daya sesaat
uint32_t intervalPulsaMs = 0;        // jarak antar dua kedipan terakhir
bool     fotodiodaTerang = false;    // state LED meteran saat ini
float    sisaTokenKwh = TOKEN_AWAL_KWH;
bool     peringatanTerkirim = false; // Telegram sekali per kejadian
uint32_t bunyiTerakhirMs = 0;
uint32_t oledTerakhirMs = 0;
bool     tombolSebelumnya = HIGH;

// ---------------- FUNGSI ----------------

#if USE_TELEGRAM
void kirimTelegram(float sisa);  // deklarasi awal (dipakai cekPeringatan)
#endif

// Energi (kWh) yang sudah terpakai = pulsa / PULSA_PER_KWH.
float hitungTerpakaiKwh() {
  return (float)jumlahPulsa / (float)PULSA_PER_KWH;
}

// Daya sesaat (W) dari jarak antar dua kedipan terakhir:
// 1 pulsa = 1000 / PULSA_PER_KWH Wh, daya = energi / waktu.
float hitungDayaWatt() {
  if (intervalPulsaMs == 0) return 0.0;
  float energiPerPulsaWh = 1000.0 / (float)PULSA_PER_KWH;
  float detik = (float)intervalPulsaMs / 1000.0;
  return energiPerPulsaWh * 3600.0 / detik;
}

// Baca fotodioda dengan histeresis + debounce; tiap kedipan LED yang
// valid menambah jumlahPulsa dan mencatat intervalnya.
void bacaFotodioda() {
  uint16_t nilai = analogRead(PIN_FOTODIODA);
  uint32_t sekarang = millis();
  if (!fotodiodaTerang && nilai > AMBANG_TERANG) {
    fotodiodaTerang = true;
    if (sekarang - pulsaTerakhirMs > DEBOUNCE_KEDIP_MS) {
      if (waktuPulsaSebelumnyaMs > 0) {
        intervalPulsaMs = sekarang - waktuPulsaSebelumnyaMs;
      }
      waktuPulsaSebelumnyaMs = sekarang;
      pulsaTerakhirMs = sekarang;
      jumlahPulsa++;
    }
  } else if (fotodiodaTerang && nilai < AMBANG_GELAP) {
    fotodiodaTerang = false;
  }
}

// Tombol ditekan (falling edge, debounce 50 ms): tambah token.
void bacaTombol() {
  bool tombol = digitalRead(PIN_TOMBOL);
  if (tombol == LOW && tombolSebelumnya == HIGH) {
    delay(50);
    if (digitalRead(PIN_TOMBOL) == LOW) {
      sisaTokenKwh += TOKEN_TAMBAH_KWH;
      peringatanTerkirim = false;
      Serial.print("Token ditambah ");
      Serial.print(TOKEN_TAMBAH_KWH, 1);
      Serial.print(" kWh. Sisa sekarang: ");
      Serial.print(sisaTokenKwh, 2);
      Serial.println(" kWh");
    }
  }
  tombolSebelumnya = tombol;
}

// Serial Monitor: ketik angka (mis. 50) lalu Enter = isi ulang sisa token.
void bacaSerial() {
  if (!Serial.available()) return;
  float nilai = Serial.parseFloat();
  while (Serial.available()) Serial.read();  // buang sisa baris
  if (nilai > 0) {
    sisaTokenKwh = nilai;
    peringatanTerkirim = false;
    Serial.print("Sisa token diisi ulang: ");
    Serial.print(sisaTokenKwh, 2);
    Serial.println(" kWh");
  }
}

// Bunyi buzzer 300 ms bila sisa token di bawah ambang, ulang tiap 10 detik.
void cekPeringatan() {
  float sisa = sisaTokenKwh - hitungTerpakaiKwh();
  if (sisa > AMBANG_PERINGATAN_KWH) return;
  uint32_t sekarang = millis();
  if (sekarang - bunyiTerakhirMs < INTERVAL_BUNYI_MS) return;
  bunyiTerakhirMs = sekarang;
  digitalWrite(PIN_BUZZER, HIGH);
  delay(DURASI_BUNYI_MS);
  digitalWrite(PIN_BUZZER, LOW);
#if USE_TELEGRAM
  if (!peringatanTerkirim) {
    peringatanTerkirim = true;
    kirimTelegram(sisa);
  }
#endif
}

#if USE_TELEGRAM
void kirimTelegram(float sisa) {
  String pesan = "Token listrik menipis! Sisa ";
  pesan += String(sisa, 1);
  pesan += " kWh. Segera isi token sebelum listrik padam.";
  bot.sendMessage(CHAT_ID, pesan, "");
  Serial.println("Telegram terkirim: token menipis");
}
#endif

// Tampilkan sisa token, daya sesaat, dan total pulsa di OLED.
void tampilkanOled() {
  uint32_t sekarang = millis();
  if (sekarang - oledTerakhirMs < INTERVAL_OLED_MS) return;
  oledTerakhirMs = sekarang;
  float sisa = sisaTokenKwh - hitungTerpakaiKwh();
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);
  oled.setCursor(0, 0);
  oled.println("SISA TOKEN PLN");
  oled.setTextSize(3);
  oled.setCursor(0, 14);
  oled.print(sisa, 1);
  oled.setTextSize(2);
  oled.print(" kWh");
  oled.setTextSize(1);
  oled.setCursor(0, 44);
  oled.print("Daya: ");
  oled.print((int)hitungDayaWatt());
  oled.println(" W");
  oled.setCursor(0, 54);
  oled.print("Pulsa: ");
  oled.print(jumlahPulsa);
  if (sisa <= AMBANG_PERINGATAN_KWH) {
    oled.print("  HAMPIR HABIS!");
  }
  oled.display();
}

// ---------------- SETUP & LOOP ----------------

void setup() {
  Serial.begin(115200);
  pinMode(PIN_FOTODIODA, INPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
  pinMode(PIN_TOMBOL, INPUT_PULLUP);
  analogReadResolution(12);

  Wire.begin(PIN_SDA, PIN_SCL);
  if (!oled.begin(SSD1306_SWITCHCAPVCC, ALAMAT_OLED)) {
    Serial.println("OLED tidak ditemukan di 0x3C!");
    while (true) delay(1000);
  }
  oled.clearDisplay();
  oled.display();

#if USE_TELEGRAM
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  clientTelegram.setInsecure();
  Serial.print("Menghubungkan WiFi");
  uint8_t coba = 0;
  while (WiFi.status() != WL_CONNECTED && coba < 30) {
    delay(500);
    Serial.print(".");
    coba++;
  }
  Serial.println(WiFi.status() == WL_CONNECTED ? " tersambung." : " GAGAL.");
#endif

  Serial.println("Sisa Token Listrik PLN — siap.");
  Serial.print("Konstanta meteran: ");
  Serial.print(PULSA_PER_KWH);
  Serial.println(" imp/kWh (1 kedip = 1 Wh)");
  Serial.print("Token awal: ");
  Serial.print(TOKEN_AWAL_KWH, 1);
  Serial.println(" kWh — ketik angka di Serial Monitor untuk isi ulang.");
}

void loop() {
  bacaFotodioda();
  bacaTombol();
  bacaSerial();
  cekPeringatan();
  tampilkanOled();
}
