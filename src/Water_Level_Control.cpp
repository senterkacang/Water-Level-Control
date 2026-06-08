// ==========================================
// 1. IMPORT LIBRARY
// ==========================================
#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Wire.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <WebServer.h>
#include <Preferences.h>
#include <ESPmDNS.h>
#include <WiFiManager.h>  // Tambahan: Library WiFiManager

// ==========================================
// 2. KONFIGURASI LAYAR OLED
// ==========================================
const int SCREEN_WIDTH = 128; // Lebar display OLED (pixel)
const int SCREEN_HEIGHT = 64; // Tinggi display OLED (pixel)
const int OLED_RESET = -1;    // Pin Reset (atau -1 jika membagi pin reset Arduino)

const bool USE_DISPLAY = true; // Status penggunaan display (true = on, false = off)

// ==========================================
// 3. DEFINISI PIN (I/O)
// ==========================================
const int TRIG_PIN = 17;    // TX sensor ultrasonik
const int ECHO_PIN = 16;    // RX sensor ultrasonik
const int LED_OUT  = 15;    // Indikator utama / pompa
const int LED_MIN  = 23;    // Indikator air batas bawah
const int LED_AVG  = 19;    // Indikator air normal/menengah
const int LED_MAX  = 18;    // Indikator air batas atas
const int CAL_PB   = 4;     // Push button untuk kalibrasi

// ==========================================
// 4. KONFIGURASI JARINGAN & SERVER
// ==========================================
const char* MDNS_HOSTNAME     = "tandon";
const char* UDP_TARGET_IP     = "255.255.255.255"; // Broadcast UDP
const uint16_t UDP_TARGET_PORT= 4210;
const unsigned long UDP_SEND_INTERVAL = 500;

WiFiUDP udp;
WebServer webServer(80);
Preferences preferences;

bool udpEnabled = false;
unsigned long lastUdpSend = 0;

// ==========================================
// 5. VARIABEL SISTEM TANDON & SENSOR
// ==========================================
bool motorActivated = false; // Status motor (true = on, false = off)
bool buttonPressed  = false;
bool displayCalibrating = false; 

// Tambahan: Mode Kontrol Pompa
enum PumpMode { MODE_AUTO, MODE_MANUAL_ON, MODE_MANUAL_OFF };
PumpMode currentPumpMode = MODE_AUTO;

float currentWaterLevel = 0.0;

float tankZero = 30.0;       // Jarak dari sensor ke dasar tangki (0% air)
const int tankFull = 3;      // Jarak dari sensor ke batas atas tangki (100% air)

float MIN_RANGE = 0.8 * tankZero;               // Batas atas (contoh: 80% tangki terisi)
float MAX_RANGE = tankFull + 0.2 * tankZero;    // Batas bawah (contoh: sisa 20% air)

float DISTANCE_READ = 0;             // Jarak pembacaan dalam cm
const float SOUND_SPEED = 0.034;     // Kecepatan suara dalam cm/μs
long DELAY_PRINT = 0;                // Timer untuk print Serial
const int DELAY_TIME = 1500;         // Waktu jeda Serial dalam ms

// ==========================================
// 6. KONFIGURASI FILTER SENSOR
// ==========================================
const int MEDIAN_SAMPLES = 5;        // Jumlah sampel untuk median filter
const float EMA_ALPHA = 0.3;         // Koefisien EMA (0.1 = halus lambat, 0.3 = responsif)
float emaDistance = -1;              // -1 menandakan belum diinisialisasi

// ==========================================
// 7. INISIALISASI OBJEK & FUNGSI (PROTOTYPE)
// ==========================================
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

float getDistance();
float getMedianDistance();
float applyEMA(float newValue);
void setupWiFiManagerAndUDP();
void sendUdpTelemetry(float waterLevel);
void setupWebServer();
void setupMdns();
void handleRoot();
void handleApiState();
void handlePumpControl(); // Tambahan: Deklarasi fungsi API pompa
void loadCalibration();
void saveCalibration();
void updateCalibrationRanges();
void displayWaterLevel(float waterLevel, bool motorActivated);
void configModeCallback(WiFiManager *myWiFiManager); // Tambahan: Deklarasi fungsi callback

// ==========================================
// 8. DATA DASHBOARD WEB (HTML/CSS/JS)
// ==========================================
const char WEB_DASHBOARD[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="id">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>Dashboard Tandon Air</title>
  <link href="https://fonts.googleapis.com/css2?family=Inter:wght@400;600;800&display=swap" rel="stylesheet">
  <style>
    :root {
      --bg: #0f172a;
      --panel: #1e293b;
      --text-main: #f8fafc;
      --text-muted: #94a3b8;
      --accent: #0ea5e9;
      --accent-glow: rgba(14, 165, 233, 0.4);
      --danger: #ef4444;
      --success: #10b981;
      --warning: #f59e0b;
    }
    * { box-sizing: border-box; margin: 0; padding: 0; }
    body {
      background-color: var(--bg); color: var(--text-main); font-family: 'Inter', sans-serif;
      display: flex; justify-content: center; align-items: center; min-height: 100vh; padding: 20px;
    }
    .container {
      background: var(--panel); border-radius: 24px; padding: 40px; width: 100%; max-width: 900px;
      box-shadow: 0 25px 50px -12px rgba(0, 0, 0, 0.5); display: grid; grid-template-columns: 1fr 300px;
      gap: 40px; align-items: center; transition: all 0.5s;
    }
    @media (max-width: 768px) {
      .container { grid-template-columns: 1fr; padding: 24px; }
    }
    .header h1 { font-size: 2rem; font-weight: 800; margin-bottom: 8px; letter-spacing: -0.025em; }
    .status-badge {
      display: inline-flex; align-items: center; gap: 8px; background: rgba(16, 185, 129, 0.1);
      color: var(--success); padding: 6px 12px; border-radius: 9999px; font-size: 0.875rem; font-weight: 600;
    }
    .status-badge.offline { background: rgba(239, 68, 68, 0.1); color: var(--danger); }
    .status-badge .dot { width: 8px; height: 8px; background: currentColor; border-radius: 50%; box-shadow: 0 0 8px currentColor; }
    
    .main-reading { margin: 40px 0; }
    .main-reading .label { color: var(--text-muted); font-size: 1rem; font-weight: 600; text-transform: uppercase; letter-spacing: 0.05em; margin-bottom: 8px; }
    .main-reading .value-wrapper { display: flex; align-items: baseline; gap: 4px; }
    .main-reading .value { font-size: 5rem; font-weight: 800; line-height: 1; text-shadow: 0 0 30px var(--accent-glow); color: var(--accent); transition: color 0.5s; }
    .main-reading .unit { font-size: 2rem; font-weight: 600; color: var(--text-muted); }
    
    .grid-stats { display: grid; grid-template-columns: repeat(auto-fit, minmax(140px, 1fr)); gap: 16px; }
    .stat-card { background: rgba(15, 23, 42, 0.5); border: 1px solid rgba(255,255,255,0.05); padding: 16px; border-radius: 16px; }
    .stat-card .stat-label { color: var(--text-muted); font-size: 0.875rem; margin-bottom: 8px; display: flex; align-items: center; gap: 6px;}
    .stat-card .stat-value { font-size: 1.25rem; font-weight: 600; }
    
    /* Tombol Kontrol Pompa */
    .control-group { display: flex; gap: 8px; margin-top: 10px; }
    .btn-ctrl { 
      flex: 1; padding: 10px 0; border: 1px solid rgba(255,255,255,0.1); 
      background: transparent; color: var(--text-muted); border-radius: 10px; 
      font-weight: 600; font-size: 0.875rem; cursor: pointer; transition: all 0.3s ease;
    }
    .btn-ctrl:hover { background: rgba(255,255,255,0.05); }
    .btn-ctrl.active-auto { background: var(--accent); color: #fff; border-color: var(--accent); box-shadow: 0 0 15px var(--accent-glow); }
    .btn-ctrl.active-on { background: var(--success); color: #fff; border-color: var(--success); box-shadow: 0 0 15px rgba(16,185,129,0.4); }
    .btn-ctrl.active-off { background: var(--danger); color: #fff; border-color: var(--danger); box-shadow: 0 0 15px rgba(239,68,68,0.4); }

    /* Konfigurasi Tangki Air */
    .tank-wrapper {
      position: relative; height: 400px; width: 100%; max-width: 260px; margin: 0 auto;
      background: #0f172a; border: 4px solid #334155; border-radius: 30px; border-top-left-radius: 10px; border-top-right-radius: 10px;
      overflow: hidden; box-shadow: inset 0 0 20px rgba(0,0,0,0.5), 0 10px 30px rgba(0,0,0,0.3);
    }
    .tank-marks {
      position: absolute; top: 0; left: 0; right: 0; bottom: 0; display: flex; flex-direction: column;
      justify-content: space-between; padding: 20px 0; pointer-events: none; z-index: 10;
    }
    .tank-marks span { width: 100%; border-bottom: 1px dashed rgba(255,255,255,0.1); text-align: right; padding-right: 12px; font-size: 0.75rem; color: rgba(255,255,255,0.3); position: relative; }
    .tank-marks span::after { content: attr(data-val); position: absolute; right: 12px; bottom: 2px; }
    
    /* Animasi Air & Gelombang */
    .water {
      position: absolute; bottom: 0; left: 0; right: 0; width: 100%; height: 0%;
      background: var(--accent); transition: height 0.5s ease-in-out, background-color 0.5s ease; z-index: 5;
    }
    .water::before, .water::after {
      content: ''; position: absolute; width: 800px; height: 800px; top: -785px; left: 50%; transform: translateX(-50%);
    }
    .water::before { border-radius: 45%; background: #0f172a; animation: spin 6s linear infinite; }
    .water::after { border-radius: 42%; background: rgba(15, 23, 42, 0.8); animation: spin 8s linear infinite reverse; }
    @keyframes spin { 0% { transform: translateX(-50%) rotate(0deg); } 100% { transform: translateX(-50%) rotate(360deg); } }

    /* Pengaturan Warna Status Dinamis */
    .state-low { --accent: var(--danger); --accent-glow: rgba(239, 68, 68, 0.4); }
    .state-high { --accent: var(--warning); --accent-glow: rgba(245, 158, 11, 0.4); }
    .motor-on { color: var(--success) !important; text-shadow: 0 0 10px rgba(16, 185, 129, 0.5); }
  </style>
</head>
<body>
  <div class="container" id="mainContainer">
    <!-- Panel Kiri: Informasi & Data -->
    <div class="info-panel">
      <div class="header">
        <h1>Tandon Air</h1>
        <div id="statusBadge" class="status-badge offline">
          <div class="dot"></div>
          <span id="statusText">Menghubungkan...</span>
        </div>
      </div>
      
      <div class="main-reading">
        <div class="label">Volume Saat Ini</div>
        <div class="value-wrapper">
          <span class="value" id="value">0</span>
          <span class="unit">%</span>
        </div>
      </div>
      
      <div class="grid-stats">
        <div class="stat-card">
          <div class="stat-label">
            <svg width="16" height="16" fill="none" stroke="currentColor" viewBox="0 0 24 24"><path stroke-linecap="round" stroke-linejoin="round" stroke-width="2" d="M19 14l-7 7m0 0l-7-7m7 7V3"></path></svg>
            Jarak Sensor
          </div>
          <div class="stat-value" id="distance">0.0 cm</div>
        </div>
        
        <div class="stat-card">
          <div class="stat-label">
            <svg width="16" height="16" fill="none" stroke="currentColor" viewBox="0 0 24 24"><path stroke-linecap="round" stroke-linejoin="round" stroke-width="2" d="M13 10V3L4 14h7v7l9-11h-7z"></path></svg>
            Status Pompa
          </div>
          <div class="stat-value" id="motor">MATI</div>
        </div>
        
        <div class="stat-card" style="grid-column: 1 / -1;">
          <div class="stat-label">
            <svg width="16" height="16" fill="none" stroke="currentColor" viewBox="0 0 24 24"><path stroke-linecap="round" stroke-linejoin="round" stroke-width="2" d="M12 6V4m0 2a2 2 0 100 4m0-4a2 2 0 110 4m-6 8a2 2 0 100-4m0 4a2 2 0 110-4m0 4v2m0-6V4m6 6v10m6-2a2 2 0 100-4m0 4a2 2 0 110-4m0 4v2m0-6V4"></path></svg>
            Kontrol Pompa Manual
          </div>
          <div class="control-group">
            <button id="btnAuto" class="btn-ctrl active-auto" onclick="setPump('auto')">AUTO</button>
            <button id="btnOn" class="btn-ctrl" onclick="setPump('on')">ON</button>
            <button id="btnOff" class="btn-ctrl" onclick="setPump('off')">OFF</button>
          </div>
        </div>

        <div class="stat-card" style="grid-column: 1 / -1;">
          <div class="stat-label">
            <svg width="16" height="16" fill="none" stroke="currentColor" viewBox="0 0 24 24"><path stroke-linecap="round" stroke-linejoin="round" stroke-width="2" d="M21 12a9 9 0 01-9 9m9-9a9 9 0 00-9-9m9 9H3m9 9a9 9 0 01-9-9m9 9c1.657 0 3-4.03 3-9s-1.343-9-3-9m0 18c-1.657 0-3-4.03-3-9s1.343-9 3-9m-9 9a9 9 0 019-9"></path></svg>
            Alamat IP
          </div>
          <div class="stat-value" id="ip" style="font-family: monospace; color: var(--text-muted);">-</div>
        </div>
      </div>
    </div>
    
    <!-- Panel Kanan: Visualisasi Tangki -->
    <div class="tank-panel">
      <div class="tank-wrapper">
        <div class="tank-marks">
          <span data-val="100%"></span><span data-val="75%"></span><span data-val="50%"></span><span data-val="25%"></span><span data-val="0%"></span>
        </div>
        <div class="water" id="water"></div>
      </div>
    </div>
  </div>

  <script>
    const els = {
      statusBadge: document.getElementById('statusBadge'),
      statusText: document.getElementById('statusText'),
      value: document.getElementById('value'),
      distance: document.getElementById('distance'),
      motor: document.getElementById('motor'),
      ip: document.getElementById('ip'),
      water: document.getElementById('water'),
      container: document.getElementById('mainContainer'),
      btnAuto: document.getElementById('btnAuto'),
      btnOn: document.getElementById('btnOn'),
      btnOff: document.getElementById('btnOff')
    };

    function updateUI(data) {
      const level = Math.max(0, Math.min(Number(data.waterLevel || 0), 100));
      
      // Update Status Koneksi
      els.statusBadge.classList.remove('offline');
      els.statusText.textContent = 'Terhubung';
      
      // Update Nilai Utama dengan 1 angka presisi di belakang koma (Float)
      els.value.textContent = level.toFixed(1);
      els.distance.textContent = Number(data.distanceCm || 0).toFixed(1) + ' cm';
      els.ip.textContent = data.ip || '-';
      
      // Update Status Pompa Motor
      if(data.motor) {
        els.motor.textContent = 'MENYALA';
        els.motor.classList.add('motor-on');
      } else {
        els.motor.textContent = 'MATI';
        els.motor.classList.remove('motor-on');
      }

      // Update Tampilan Tombol Kontrol Pompa
      els.btnAuto.className = 'btn-ctrl' + (data.pumpMode === 'auto' ? ' active-auto' : '');
      els.btnOn.className = 'btn-ctrl' + (data.pumpMode === 'on' ? ' active-on' : '');
      els.btnOff.className = 'btn-ctrl' + (data.pumpMode === 'off' ? ' active-off' : '');
      
      // Animasi Visual Tangki
      els.water.style.height = level + '%';
      
      // Update Warna Sesuai Level Air
      els.container.classList.remove('state-low', 'state-high');
      if (level <= 20) {
        els.container.classList.add('state-low'); // Warna Merah (Krisis)
      } else if (level >= 85) {
        els.container.classList.add('state-high'); // Warna Kuning (Penuh/Siaga)
      }
    }

    async function fetchData() {
      try {
        const res = await fetch('/api/state', { cache: 'no-store' });
        if(!res.ok) throw new Error('Koneksi Gagal');
        const data = await res.json();
        updateUI(data);
      } catch (err) {
        els.statusBadge.classList.add('offline');
        els.statusText.textContent = 'Terputus';
      }
    }

    async function setPump(mode) {
      try {
        await fetch('/api/pump?mode=' + mode);
        fetchData(); // Refresh data langsung setelah kirim perintah
      } catch(err) {
        console.error('Gagal mengirim perintah', err);
      }
    }

    // Eksekusi fetch pertama kali dan ulangi setiap 1 detik
    fetchData();
    setInterval(fetchData, 1000);
  </script>
</body>
</html>
)rawliteral";

// ==========================================
// 9. FUNGSI SETUP (DIJALANKAN SEKALI)
// ==========================================
void setup() {
    Serial.begin(9600);
    
    // a. Inisialisasi Memori dan Kalibrasi
    loadCalibration();

    // b. Inisialisasi Pin I/O
    pinMode(TRIG_PIN, OUTPUT);
    pinMode(ECHO_PIN, INPUT);
    pinMode(LED_OUT, OUTPUT);
    pinMode(LED_MIN, OUTPUT);
    pinMode(LED_AVG, OUTPUT);
    pinMode(LED_MAX, OUTPUT);
    pinMode(CAL_PB, INPUT_PULLUP);

    // Menyalakan LED_OUT di awal (saat startup)
    digitalWrite(LED_OUT, HIGH);

    // c. Inisialisasi Layar OLED
    if (USE_DISPLAY) {
        if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) { 
            Serial.println(F("SSD1306 allocation failed"));
            for (;;); // Stop eksekusi jika layar gagal inisialisasi
        }
        display.clearDisplay();
        display.setTextSize(1);             
        display.setTextColor(SSD1306_WHITE); 
    }

    // d. Inisialisasi Jaringan & Server
    setupWiFiManagerAndUDP();
    setupMdns();
    setupWebServer();
}


// ==========================================
// 10. FUNGSI LOOP (DIJALANKAN BERULANG)
// ==========================================
void loop() {
    // a. Pembacaan Sensor dan Filtering
    float rawDistance = getMedianDistance();
    DISTANCE_READ = applyEMA(rawDistance);
    
    // b. Logika Tombol Kalibrasi
    if ((digitalRead(CAL_PB) == LOW) && (!buttonPressed)) { 
        tankZero = DISTANCE_READ;
        updateCalibrationRanges();
        saveCalibration();

        delay(100); // Debounce delay
        buttonPressed = true; 
        displayCalibrating = true; 
        Serial.printf("Kalibrasi dilakukan. Tinggi tangki %f cm\n", tankZero);
        return;
    } else if ((digitalRead(CAL_PB) == HIGH) && (displayCalibrating)) {
        buttonPressed = false; 
        displayCalibrating = false; 
    }

    // c. Konversi Jarak ke Persentase (0-100%) dengan presisi float
    // Menggunakan rumus pemetaan linear karena fungsi map() bawaan Arduino hanya untuk integer
    float waterLevel = (DISTANCE_READ - tankZero) * (100.0 - 0.0) / (tankFull - tankZero) + 0.0;
    waterLevel = constrain(waterLevel, 0.0, 100.0);
    currentWaterLevel = waterLevel;

    // d. Logika Indikator LED & Motor Pompa (Otomatis & Manual)
    
    // 1) Cek batas air (Indikator Level) & Logika Otomatis
    if (DISTANCE_READ <= MAX_RANGE) {   
        // Kondisi Air Mendekati Penuh
        digitalWrite(LED_MIN, HIGH);
        digitalWrite(LED_AVG, HIGH);
        digitalWrite(LED_MAX, HIGH);
        if (currentPumpMode == MODE_AUTO) motorActivated = false;
    }
    else if (DISTANCE_READ <= MIN_RANGE) {   
        // Kondisi Air Normal/Menengah
        digitalWrite(LED_MIN, HIGH);
        digitalWrite(LED_AVG, HIGH);
        digitalWrite(LED_MAX, LOW);
        // Hysteresis: motorActivated tidak diubah jika sedang AUTO
    }
    else { 
        // Kondisi Air Kosong/Habis
        digitalWrite(LED_MIN, HIGH);
        digitalWrite(LED_AVG, LOW);
        digitalWrite(LED_MAX, LOW);
        if (currentPumpMode == MODE_AUTO) motorActivated = true;
    }

    // 2) Terapkan Override Manual jika aktif (dengan proteksi overfill)
    if (currentPumpMode == MODE_MANUAL_ON) {
        // Sistem Proteksi Meluber (Overfill Protection)
        if (DISTANCE_READ <= MAX_RANGE) {
            motorActivated = false;
            currentPumpMode = MODE_AUTO; // Reset kembali ke otomatis agar tombol di UI ikut sinkron
            Serial.println("Tangki sudah penuh! Pompa dimatikan secara paksa dan mode kembali ke AUTO.");
        } else {
            motorActivated = true;
        }
    } 
    else if (currentPumpMode == MODE_MANUAL_OFF) {
        motorActivated = false;
    }

    // 3) Eksekusi Status Pompa ke Pin Relay (Asumsi LOW = ON, HIGH = OFF)
    if (motorActivated) {
        digitalWrite(LED_OUT, LOW);
    } else {
        digitalWrite(LED_OUT, HIGH);
    }
    
    // e. Tampilkan Data di Serial Monitor Berdasarkan Interval
    if (millis() - DELAY_PRINT >= DELAY_TIME) {
        Serial.print(waterLevel, 1);
        Serial.println("%");
        Serial.println(DISTANCE_READ);
        Serial.println("");
        DELAY_PRINT = millis();
    }

    // f. Kirim Data Telemetri UDP
    if (millis() - lastUdpSend >= UDP_SEND_INTERVAL) {
        sendUdpTelemetry(waterLevel);
        lastUdpSend = millis();
    }
    
    // g. Update Layar OLED
    if (USE_DISPLAY) {
        displayWaterLevel(waterLevel, motorActivated);
    }

    // h. Handle Permintaan Klien Web (Dashboard)
    webServer.handleClient();
    
    delay(100); // Jeda siklus loop
}


// ==========================================
// 11. IMPLEMENTASI FUNGSI PENDUKUNG
// ==========================================

// -- Fungsi Layar OLED --
void displayWaterLevel(float waterLevel, bool motorAct) {
    display.clearDisplay();
    
    int lampX = 55;
    int lampY = 15;
    int lampRadius = 4;

    if (motorAct) {
        display.fillCircle(lampX, lampY, lampRadius, WHITE);
        display.drawCircle(lampX, lampY, lampRadius + 3, WHITE);
        // Efek cahaya nyala
        display.drawLine(lampX, lampY - 10, lampX, lampY - 6, WHITE);
        display.drawLine(lampX, lampY + 10, lampX, lampY + 6, WHITE);
        display.drawLine(lampX - 10, lampY, lampX - 6, lampY, WHITE);
        display.drawLine(lampX + 10, lampY, lampX + 6, lampY, WHITE);
        display.drawLine(lampX - 7, lampY - 7, lampX - 4, lampY - 4, WHITE);
        display.drawLine(lampX + 7, lampY - 7, lampX + 4, lampY - 4, WHITE);
        display.drawLine(lampX - 7, lampY + 7, lampX - 4, lampY + 4, WHITE);
        display.drawLine(lampX + 7, lampY + 7, lampX + 4, lampY + 4, WHITE);
    }
    else {
        // Lampu Mati
        display.drawCircle(lampX, lampY, lampRadius, WHITE);
    }

    display.setCursor(10, 5);
    display.setTextSize(1);
    display.print("Water");
    
    display.setCursor(10, 15);
    display.print("Level");
    
    display.setCursor(0, 30);
    display.setTextSize(3);
    // Mengkonversi float menjadi integer khusus untuk tampilan di layar OLED
    display.print((int)waterLevel);
    display.print("%");
    
    int tankX = 72;  
    int tankY = 5;
    int tankWidth = 55;  
    int tankHeight = 50;
    
    display.drawRoundRect(tankX, tankY, tankWidth, tankHeight, 5, WHITE);
    
    display.drawLine(tankX + 5, tankY - 3, tankX + tankWidth - 5, tankY - 3, WHITE);
    display.drawLine(tankX + 5, tankY - 3, tankX, tankY, WHITE);
    display.drawLine(tankX + tankWidth - 5, tankY - 3, tankX + tankWidth, tankY, WHITE);
    
    display.drawLine(tankX + 8, tankY - 6, tankX + 8, tankY - 12, WHITE);
    display.drawLine(tankX + 8, tankY - 12, tankX + 14, tankY - 12, WHITE);
    display.drawLine(tankX + 14, tankY - 12, tankX + 14, tankY - 6, WHITE);
    
    // Tinggi air di OLED butuh data integer agar pixel gambar bisa di-render
    int waterHeight = map((int)waterLevel, 0, 100, 0, tankHeight);
    display.fillRoundRect(tankX + 2, tankY + tankHeight - waterHeight, tankWidth - 4, waterHeight, 5, WHITE);
    
    display.display();
}

// -- Fungsi Sensor --
float getDistance() { 
    float DISTANCE;
    long DURATION = 0;

    digitalWrite(TRIG_PIN, LOW);
    delayMicroseconds(2);
    
    digitalWrite(TRIG_PIN, HIGH);
    delayMicroseconds(10);
    digitalWrite(TRIG_PIN, LOW);
    
    DURATION = pulseIn(ECHO_PIN, HIGH, 30000); // Batas timeout 30ms
    DISTANCE = DURATION * SOUND_SPEED / 2;
    
    return DISTANCE; 
}

float getMedianDistance() {
    float samples[MEDIAN_SAMPLES];
    
    for (int i = 0; i < MEDIAN_SAMPLES; i++) {
        samples[i] = getDistance();
        delay(10); 
    }
    
    // Bubble sort sederhana
    for (int i = 0; i < MEDIAN_SAMPLES - 1; i++) {
        for (int j = 0; j < MEDIAN_SAMPLES - 1 - i; j++) {
            if (samples[j] > samples[j + 1]) {
                float temp = samples[j];
                samples[j] = samples[j + 1];
                samples[j + 1] = temp;
            }
        }
    }
    return samples[MEDIAN_SAMPLES / 2]; 
}

float applyEMA(float newValue) {
    if (emaDistance < 0) {
        emaDistance = newValue; 
    }
    emaDistance = EMA_ALPHA * newValue + (1 - EMA_ALPHA) * emaDistance;
    return emaDistance;
}

// -- Fungsi Callback WiFiManager (Saat Masuk Mode AP) --
void configModeCallback(WiFiManager *myWiFiManager) {
    Serial.println("");
    Serial.println("[-] Gagal terhubung ke WiFi terdaftar.");
    Serial.println("[+] Masuk ke mode konfigurasi AP (Access Point)");
    Serial.print("    SSID : ");
    Serial.println(myWiFiManager->getConfigPortalSSID());
    Serial.print("    IP AP: ");
    Serial.println(WiFi.softAPIP());
    
    // Menampilkan informasi AP di layar OLED
    if (USE_DISPLAY) {
        display.clearDisplay();
        display.setTextSize(1);
        display.setCursor(0, 0);
        display.println("Pengaturan WiFi (60s)"); // Tambahan info batas waktu
        display.drawLine(0, 9, 128, 9, WHITE); 
        
        display.setCursor(0, 15);
        display.println("Hubungkan ke WiFi:");
        display.print("SSID: ");
        display.println(myWiFiManager->getConfigPortalSSID());
        
        display.setCursor(0, 35);
        display.println("Buka di Browser:");
        display.println("setuptandon.local");
        display.display();
    }

    // Memulai mDNS khusus untuk portal setup
    if (MDNS.begin("setuptandon")) {
        Serial.println("[+] mDNS Setup aktif! Akses pengaturan di: http://setuptandon.local");
    } else {
        Serial.println("[-] Gagal memulai mDNS Setup.");
    }
}

// -- Fungsi WiFiManager (Dynamic AP) --
void setupWiFiManagerAndUDP() {
    WiFiManager wm;
    
    // Mendaftarkan fungsi callback ketika ESP32 masuk mode AP
    wm.setAPCallback(configModeCallback);
    
    // ========================================================
    // SOLUSI MODE OFFLINE: Set batas waktu portal (dalam detik)
    // ========================================================
    // Jika selama 60 detik tidak ada WiFi yang cocok, 
    // sistem akan keluar dari mode portal dan melanjutkan loop() utama.
    wm.setConfigPortalTimeout(60); 

    // Opsi: Hilangkan komentar baris di bawah ini jika ingin me-reset 
    // kredensial wifi lama yang tersimpan untuk keperluan pengetesan.
    // wm.resetSettings();

    Serial.println("Memulai WiFiManager...");
    Serial.println("Mencoba terhubung ke WiFi...");

    // Membuat access point bernama "Tandon_AP" tanpa password jika WiFi tidak tersambung
    bool res = wm.autoConnect("Tandon_AP"); 

    if(!res) {
        // Jika masuk ke kondisi ini, berarti waktu 60 detik sudah habis (timeout)
        // atau memang koneksi gagal.
        Serial.println("[-] Waktu pengaturan WiFi habis atau gagal terhubung.");
        Serial.println("[!] MENJALANKAN MODE OFFLINE (Sensor dan Pompa tetap aktif tanpa Web).");
        udpEnabled = false;
        
        // Membersihkan layar OLED dari pesan setup WiFi
        if (USE_DISPLAY) {
            display.clearDisplay();
            display.display();
        }
    } else {
        // Jika sampai di baris ini, berarti ESP32 sukses terhubung ke jaringan lokal
        udpEnabled = true;
        Serial.println("");
        Serial.println("WiFi berhasil terhubung!");
        Serial.print("ESP32 IP Address: ");
        Serial.println(WiFi.localIP());
        
        Serial.print("Mengirim UDP telemetry ke: ");
        Serial.print(UDP_TARGET_IP);
        Serial.print(":");
        Serial.println(UDP_TARGET_PORT);
    }
}

// -- Fungsi WebServer & UDP --
void setupWebServer() {
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("Web dashboard di-nonaktifkan: WiFi belum terhubung.");
        return;
    }

    webServer.on("/", HTTP_GET, handleRoot);
    webServer.on("/api/state", HTTP_GET, handleApiState);
    webServer.on("/api/pump", HTTP_GET, handlePumpControl); // Tambahan: Route API Pompa
    webServer.onNotFound([]() {
        webServer.send(404, "text/plain", "Not found");
    });
    
    webServer.begin();
    Serial.println("ESP32 Web Dashboard telah dimulai.");
}

void setupMdns() {
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("mDNS di-nonaktifkan: WiFi belum terhubung.");
        return;
    }

    if (MDNS.begin(MDNS_HOSTNAME)) {
        MDNS.addService("http", "tcp", 80);
        Serial.print("mDNS berhasil diaktifkan. Silakan buka dashboard di: http://");
        Serial.print(MDNS_HOSTNAME);
        Serial.println(".local");
    } else {
        Serial.println("mDNS gagal diaktifkan.");
    }
}

void sendUdpTelemetry(float waterLevel) {
    if (!udpEnabled || WiFi.status() != WL_CONNECTED) return;

    char payload[160];
    snprintf(
        payload,
        sizeof(payload),
        "{\"waterLevel\":%.1f,\"distanceCm\":%.2f,\"motor\":%s,\"ip\":\"%s\"}",
        waterLevel,
        DISTANCE_READ,
        motorActivated ? "true" : "false",
        WiFi.localIP().toString().c_str()
    );

    udp.beginPacket(UDP_TARGET_IP, UDP_TARGET_PORT);
    udp.write(reinterpret_cast<const uint8_t*>(payload), strlen(payload));
    udp.endPacket();
}

void handleRoot() {
    webServer.send_P(200, "text/html", WEB_DASHBOARD);
}

void handleApiState() {
    char payload[200]; // Diperbesar dari 160 ke 200
    
    const char* modeStr = "auto";
    if (currentPumpMode == MODE_MANUAL_ON) modeStr = "on";
    else if (currentPumpMode == MODE_MANUAL_OFF) modeStr = "off";

    snprintf(
        payload,
        sizeof(payload),
        "{\"waterLevel\":%.1f,\"distanceCm\":%.2f,\"motor\":%s,\"ip\":\"%s\",\"pumpMode\":\"%s\"}",
        currentWaterLevel,
        DISTANCE_READ,
        motorActivated ? "true" : "false",
        WiFi.localIP().toString().c_str(),
        modeStr
    );

    webServer.sendHeader("Cache-Control", "no-store");
    webServer.send(200, "application/json", payload);
}

void handlePumpControl() {
    if (webServer.hasArg("mode")) {
        String mode = webServer.arg("mode");
        if (mode == "auto") currentPumpMode = MODE_AUTO;
        else if (mode == "on") currentPumpMode = MODE_MANUAL_ON;
        else if (mode == "off") currentPumpMode = MODE_MANUAL_OFF;
    }
    webServer.send(200, "text/plain", "OK");
}

// -- Fungsi EEPROM (Preferences) --
void loadCalibration() {
    preferences.begin("water-level", false);
    tankZero = preferences.getFloat("tankZero", tankZero);
    updateCalibrationRanges();

    Serial.print("Berhasil memuat kalibrasi (tankZero): ");
    Serial.print(tankZero);
    Serial.println(" cm");
}

void saveCalibration() {
    preferences.putFloat("tankZero", tankZero);

    Serial.print("Berhasil menyimpan kalibrasi (tankZero): ");
    Serial.print(tankZero);
    Serial.println(" cm");
}

void updateCalibrationRanges() {
    MIN_RANGE = 0.8 * tankZero;
    MAX_RANGE = tankFull + 0.2 * tankZero;
}