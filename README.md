# Sisa Token Listrik PLN — Baca Kedip LED Meteran pakai Fotodioda

Token listrikmu tiba-tiba habis di tengah malam? Alat kecil ini membaca
kedip lampu LED di meteran PLN, lalu menghitung sendiri sisa tokenmu — jadi
kamu tahu persis sisa token dan sempat isi ulang sebelum listrik padam.

Meteran listrik prabayar PLN punya LED merah berlabel "imp/kWh" yang
berkedip setiap kali sejumlah energi terpakai. Konstanta meteran umum
(mis. ITRON, standar SPLN D3.009-1:2010) adalah **1000 imp/kWh** — artinya
**setiap kedipan = 1 watt-jam**. Fotodioda yang ditempel di depan LED
meteran menangkap tiap kedipan, ESP32 menghitung pulsa dan daya sesaat,
lalu menampilkan sisa token di OLED. Begitu sisa di bawah 5 kWh, buzzer
berbunyi dan layar memberi peringatan.

Video penjelasan (60 detik):
https://youtube.com/shorts/AKF7O-UROZw

## Keamanan

Pembacaan 100% optik dari luar meteran — **tidak membuka segel, tidak
menyentuh kabel PLN, tidak ada sambungan listrik ke meteran**. Tempel
fotodioda dengan selotip hitam di depan LED meteran supaya cahaya ruangan
tidak mengganggu pembacaan.

## Komponen

| Bagian | Keterangan |
|---|---|
| ESP32 DevKit | Otak alat |
| Fotodioda BPW34 | Menangkap kedip LED meteran |
| Resistor 10 kΩ | Pull-down anoda fotodioda ke GND |
| OLED SSD1306 128x64 I2C (0x3C) | Tampil sisa token + daya sesaat |
| Buzzer aktif 5V | Bunyi saat sisa token di bawah 5 kWh |
| Tombol | Tekan = tambah token 20 kWh |

## Wiring

| Dari | Ke |
|---|---|
| Fotodioda katoda | ESP32 3V3 |
| Fotodioda anoda | ESP32 GPIO34 (ADC) + resistor 10 kΩ ke GND |
| OLED SDA | ESP32 GPIO21 |
| OLED SCL | ESP32 GPIO22 |
| OLED VCC | ESP32 3V3 |
| Buzzer + | ESP32 GPIO25 (aktif HIGH) |
| Buzzer - | GND |
| Tombol | ESP32 GPIO14 → GND (INPUT_PULLUP) |
| Semua GND | Digabung |

Skema lengkap: [schematic.png](schematic.png)

## Cara kerja

1. LED meteran berkedip sekali setiap 1 Wh terpakai (1000 imp/kWh).
2. Fotodioda membaca terang-gelap LED lewat ADC GPIO34 (histeresis +
   debounce 50 ms supaya pantulan cahaya tidak dihitung ganda).
3. ESP32 menghitung energi terpakai = jumlah pulsa / 1000 (kWh) dan daya
   sesaat dari jarak antar dua kedipan: daya (W) = 3600 / selang detik.
4. Sisa token = token yang dimasukkan − energi terpakai, tampil di OLED
   bersama daya sesaat dan jumlah pulsa.
5. Sisa di bawah 5 kWh → buzzer bunyi 300 ms tiap 10 detik + tulisan
   "HAMPIR HABIS!" di OLED (+ notifikasi Telegram bila `USE_TELEGRAM` 1).
6. Token dimasukkan lewat Serial Monitor (ketik angka kWh lalu Enter)
   atau tombol (tiap tekan tambah 20 kWh).

## Konfigurasi (di awal sketch)

- `PULSA_PER_KWH` (1000) — konstanta meteranmu. Cek tulisan "imp/kWh"
  di meteran; kalau tertulis 1600 atau 3200, ubah angka ini.
- `AMBANG_TERANG` (1500) / `AMBANG_GELAP` (800) — ambang ADC fotodioda
  (12-bit, 0–4095). Sesuaikan bila pembacaan tidak stabil.
- `TOKEN_AWAL_KWH` (20.0) — sisa token saat alat dinyalakan.
- `TOKEN_TAMBAH_KWH` (20.0) — token yang ditambah tiap tekan tombol.
- `AMBANG_PERINGATAN_KWH` (5.0) — ambang buzzer + Telegram.
- `USE_TELEGRAM` (0) — kirim notifikasi Telegram. Set 1 untuk aktif,
  lalu isi `WIFI_SSID`, `WIFI_PASS`, `BOT_TOKEN`, `CHAT_ID`.

## Library yang dibutuhkan

| Library | Versi | Keterangan |
|---|---|---|
| Adafruit SSD1306 | 2.5.18 | OLED 128x64 I2C |
| Adafruit GFX Library | 2.0.0 | Grafis OLED (dependensi SSD1306) |
| Adafruit BusIO | — | Dependensi SSD1306 |
| UniversalTelegramBot | 1.3.0 | Notifikasi Telegram (bila USE_TELEGRAM 1) |
| ArduinoJson | 6.21.5 | Parsing Telegram (WAJIB v6 — v7 tidak dipakai di sini) |

Semua library di atas juga tersedia sebagai ZIP di folder [`libraries/`](libraries/)
— install lewat Arduino IDE: Sketch → Include Library → Add .ZIP Library.

## Compile

```sh
arduino-cli compile --fqbn esp32:esp32:esp32 SisaTokenListrikPlnFotodioda
```

Terverifikasi 5 Des 2026: sketch 337.369 byte (25% flash),
RAM 24.912 byte (7%), ESP32 core 4.0.0. Dengan `USE_TELEGRAM` 1:
sketch 1.109.961 byte (84% flash), RAM 52.184 byte (15%).

## Lisensi

MIT — lihat [LICENSE](LICENSE).
