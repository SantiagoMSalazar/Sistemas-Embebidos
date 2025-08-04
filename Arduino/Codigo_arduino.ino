#include <WiFi.h>
#include <HTTPClient.h>
#include <DHT.h>
#include <SPI.h>
#include <MFRC522.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// --- CONFIGURACIÓN: ajusta estos valores ---
const char* SSID = "Red interna";
const char* PASSWORD = "2300528680";
const char* BACKEND_URL = "http://192.168.3.6:8000/api/temp";
const char* ALERT_URL = "http://192.168.3.6:8000/api/alert";
// ------------------------------------------------

// Pines del LED RGB (ánodo común)
const int redPin = 21;
const int greenPin = 22;
const int bluePin = 23;

// Pin del Buzzer
const int buzzerPin = 4;

// Pines I2C para LCD (alternativos)
const int SDA_PIN = 16;
const int SCL_PIN = 17;

// UID autorizado (la única tarjeta válida)
const byte AUTHORIZED_UID[] = {0x20, 0xEA, 0xEF, 0x1B};
const byte AUTHORIZED_UID_SIZE = 4;

// DHT11
#define DHTPIN 32
#define DHTTYPE DHT11
DHT dht(DHTPIN, DHTTYPE);

// RFID MFRC522
constexpr uint8_t RST_PIN = 27;
constexpr uint8_t SS_PIN  = 26;
MFRC522 mfrc522(SS_PIN, RST_PIN);

// LCD I2C - Sintaxis para New-LiquidCrystal library
LiquidCrystal_I2C lcd(0x27, 2, 1, 0, 4, 5, 6, 7, 3, POSITIVE);

// Intervalos y debounce
const unsigned long SEND_INTERVAL_MS = 5000;
unsigned long lastSend = 0;
unsigned long lastToggleMillis = 0;
const unsigned long TOGGLE_DEBOUNCE_MS = 1000;

// Tiempo para mostrar mensajes en LCD
const unsigned long LCD_MESSAGE_DURATION = 3000; // 3 segundos
unsigned long lcdMessageStart = 0;
bool showingMessage = false;

// Cache del estado alert (-1 = desconocido)
int currentAlertState = -1;
bool cardPresent = false;

// PWM config (nuevo API unificado en core 3.x)
const int PWM_FREQ = 5000;
const int PWM_RESOLUTION = 8;

// Configuración del buzzer
const int BUZZER_FREQ = 2000;
const int BUZZER_CHANNEL = 3;

void setup() {
  Serial.begin(115200);
  delay(1000);

  // Inicializa I2C con pines personalizados
  Wire.begin(SDA_PIN, SCL_PIN);
  
  // Inicializa LCD con la sintaxis correcta para New-LiquidCrystal
  lcd.begin(16, 2); // 16 columnas, 2 filas
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Iniciando...");
  lcd.setCursor(0, 1);
  lcd.print("ESP32 RFID");
  
  Serial.println("LCD inicializado");

  // Inicializa DHT
  dht.begin();

  // Configura PWM para RGB
  ledcAttach(redPin, PWM_FREQ, PWM_RESOLUTION);
  ledcAttach(greenPin, PWM_FREQ, PWM_RESOLUTION);
  ledcAttach(bluePin, PWM_FREQ, PWM_RESOLUTION);

  // Configura PWM para el buzzer
  ledcAttach(buzzerPin, BUZZER_FREQ, PWM_RESOLUTION);
  
  // Test inicial del buzzer
  playBeep(200);

  // Conecta WiFi
  connectWiFi();

  // Inicializa SPI y RFID
  Serial.println("Inicializando SPI y RFID...");
  SPI.begin(14, 12, 13);
  mfrc522.PCD_Init();
  
  // Diagnóstico del módulo RFID
  byte version = mfrc522.PCD_ReadRegister(mfrc522.VersionReg);
  Serial.printf("Versión del firmware MFRC522: 0x%02X\n", version);
  
  if (version == 0x00 || version == 0xFF) {
    Serial.println("ERROR: No se detecta el módulo RFID");
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("ERROR RFID!");
    lcd.setCursor(0, 1);
    lcd.print("Check conexiones");
    playErrorBeep();
  } else {
    Serial.println("Módulo RFID detectado correctamente.");
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Sistema Listo");
    lcd.setCursor(0, 1);
    lcd.print("Acerca tarjeta");
    playSuccessBeep();
  }
  
  Serial.println("=== UID AUTORIZADO ===");
  Serial.print("UID válido: ");
  for (byte i = 0; i < AUTHORIZED_UID_SIZE; i++) {
    Serial.printf("%02X", AUTHORIZED_UID[i]);
    if (i < AUTHORIZED_UID_SIZE - 1) Serial.print(" ");
  }
  Serial.println();
  Serial.println("======================");
}

void loop() {
  // Revalidar conexión WiFi
  if (WiFi.status() != WL_CONNECTED) {
    connectWiFi();
  }

  // Actualizar pantalla LCD si hay mensaje temporal
  updateLcdDisplay();

  // Lectura de temperatura y envío periódico
  float temp = dht.readTemperature();
  if (!isnan(temp)) {
    setColorByTemperature(temp);
    if (millis() - lastSend >= SEND_INTERVAL_MS) {
      sendTemperature(temp);
      lastSend = millis();
      
      // Mostrar temperatura en LCD si no hay mensaje activo
      if (!showingMessage) {
        updateTemperatureDisplay(temp);
      }
    }
  } else {
    Serial.println("Error leyendo temperatura");
  }

  // RFID: verificar tarjeta y toggle alert
  if (mfrc522.PICC_IsNewCardPresent()) {
    if (mfrc522.PICC_ReadCardSerial()) {
      
      // Verificar si la tarjeta es autorizada
      bool isAuthorized = checkAuthorizedCard();
      
      if (isAuthorized) {
        Serial.println("✓ TARJETA AUTORIZADA");
        
        if (millis() - lastToggleMillis >= TOGGLE_DEBOUNCE_MS) {
          // Mostrar UID en consola
          Serial.print("UID autorizado: ");
          for (byte i = 0; i < mfrc522.uid.size; i++) {
            Serial.printf("%02X", mfrc522.uid.uidByte[i]);
            if (i < mfrc522.uid.size - 1) Serial.print(" ");
          }
          Serial.println();

          // Sonido y mensaje de éxito
          playCardDetectedBeep();
          showLcdMessage("TARJETA VALIDA", "Procesando...");

          // Ejecutar toggle
          Serial.println(">>> EJECUTANDO TOGGLE ALERT <<<");
          toggleAlertState();
          lastToggleMillis = millis();
          Serial.println(">>> TOGGLE COMPLETADO <<<");
          
          showLcdMessage("ACCESO", "CONCEDIDO");
        } else {
          Serial.println("DEBOUNCE ACTIVO - Tarjeta autorizada");
          playBeep(50);
          showLcdMessage("TARJETA VALIDA", "Espere...");
        }
      } else {
        // *** TARJETA NO AUTORIZADA ***
        Serial.println("✗ TARJETA NO AUTORIZADA");
        
        // Mostrar UID no autorizado en consola
        Serial.print("UID rechazado: ");
        for (byte i = 0; i < mfrc522.uid.size; i++) {
          Serial.printf("%02X", mfrc522.uid.uidByte[i]);
          if (i < mfrc522.uid.size - 1) Serial.print(" ");
        }
        Serial.println();
        
        // Sonido de error y mensaje en LCD
        playErrorBeep();
        showLcdMessage("TARJETA", "INCORRECTA!");
        
        // Parpadear LED rojo
        blinkRedLed();
      }
      
      cardPresent = true;
      mfrc522.PICC_HaltA();
    } else {
      Serial.println("Error leyendo el UID de la tarjeta.");
      playErrorBeep();
      showLcdMessage("ERROR LECTURA", "Intente otra vez");
    }
  } else {
    if (cardPresent) {
      Serial.println("Tarjeta removida.");
      cardPresent = false;
    }
  }

  delay(100);
}

// ===== FUNCIONES DEL LCD =====

void showLcdMessage(String line1, String line2) {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(line1);
  lcd.setCursor(0, 1);
  lcd.print(line2);
  
  lcdMessageStart = millis();
  showingMessage = true;
}

void updateLcdDisplay() {
  if (showingMessage && (millis() - lcdMessageStart >= LCD_MESSAGE_DURATION)) {
    showingMessage = false;
    // Volver a mostrar pantalla principal
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Sistema Listo");
    lcd.setCursor(0, 1);
    lcd.print("Acerca tarjeta");
  }
}

void updateTemperatureDisplay(float temp) {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Temp: ");
  lcd.print(temp, 1);
  lcd.print("C");
  lcd.setCursor(0, 1);
  lcd.print("Acerca tarjeta");
}

// ===== FUNCIONES DE AUTORIZACIÓN =====

bool checkAuthorizedCard() {
  // Verificar si el UID coincide con el autorizado
  if (mfrc522.uid.size != AUTHORIZED_UID_SIZE) {
    return false;
  }
  
  for (byte i = 0; i < AUTHORIZED_UID_SIZE; i++) {
    if (mfrc522.uid.uidByte[i] != AUTHORIZED_UID[i]) {
      return false;
    }
  }
  
  return true;
}

void blinkRedLed() {
  // Parpadear LED rojo 3 veces
  for (int i = 0; i < 3; i++) {
    setColor(255, 0, 0); // Rojo
    delay(200);
    setColor(0, 0, 0);   // Apagar
    delay(200);
  }
}

// ===== FUNCIONES DEL BUZZER =====

void playBeep(int duration) {
  ledcWrite(buzzerPin, 128);
  delay(duration);
  ledcWrite(buzzerPin, 0);
}

void playCardDetectedBeep() {
  // Secuencia para tarjeta válida
  playBeep(300);
  delay(100);
  playBeep(200);
}

void playSuccessBeep() {
  ledcChangeFrequency(buzzerPin, 1500, PWM_RESOLUTION);
  playBeep(150);
  delay(100);
  ledcChangeFrequency(buzzerPin, 2500, PWM_RESOLUTION);
  playBeep(150);
  ledcChangeFrequency(buzzerPin, BUZZER_FREQ, PWM_RESOLUTION);
}

void playErrorBeep() {
  // Triple beep para tarjeta incorrecta
  ledcChangeFrequency(buzzerPin, 1000, PWM_RESOLUTION);
  playBeep(200);
  delay(100);
  ledcChangeFrequency(buzzerPin, 800, PWM_RESOLUTION);
  playBeep(200);
  delay(100);
  ledcChangeFrequency(buzzerPin, 600, PWM_RESOLUTION);
  playBeep(250);
  ledcChangeFrequency(buzzerPin, BUZZER_FREQ, PWM_RESOLUTION);
}

void playToggleSuccessBeep() {
  ledcChangeFrequency(buzzerPin, 3000, PWM_RESOLUTION);
  playBeep(100);
  delay(50);
  playBeep(100);
  ledcChangeFrequency(buzzerPin, BUZZER_FREQ, PWM_RESOLUTION);
}

// ===== RESTO DE FUNCIONES ORIGINALES =====

void connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;

  Serial.printf("Conectando a WiFi %s\n", SSID);
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Conectando WiFi");
  lcd.setCursor(0, 1);
  lcd.print(SSID);
  
  WiFi.mode(WIFI_STA);
  WiFi.begin(SSID, PASSWORD);

  unsigned long start = millis();
  const unsigned long timeout = 15000;
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeout) {
    Serial.print(".");
    delay(500);
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi conectado.");
    Serial.print("IP: ");
    Serial.println(WiFi.localIP());
    
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("WiFi OK");
    lcd.setCursor(0, 1);
    lcd.print(WiFi.localIP().toString());
    delay(2000);
    
    playSuccessBeep();
  } else {
    Serial.println("\nFallo en conexión WiFi");
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("WiFi ERROR");
    lcd.setCursor(0, 1);
    lcd.print("Reintentando...");
    playErrorBeep();
  }
}

void sendTemperature(float temp) {
  if (WiFi.status() != WL_CONNECTED) return;

  HTTPClient http;
  http.begin(BACKEND_URL);
  http.addHeader("Content-Type", "application/json");

  String payload = "{\"value\": ";
  payload += String(temp, 2);
  payload += "}";

  int code = http.POST(payload);
  if (code > 0) {
    String resp = http.getString();
    Serial.printf("Temp enviada (%d): %s\n", code, resp.c_str());
  } else {
    Serial.printf("Error POST temp: %s\n", http.errorToString(code).c_str());
  }
  http.end();
}

int getCurrentAlertState() {
  if (WiFi.status() != WL_CONNECTED) {
    return (currentAlertState != -1) ? currentAlertState : 0;
  }

  HTTPClient http;
  http.begin(ALERT_URL);
  int code = http.GET();
  if (code != 200) {
    Serial.printf("GET alert falló (%d). Usando cache: %d\n", code, currentAlertState);
    http.end();
    return (currentAlertState != -1) ? currentAlertState : 0;
  }

  String resp = http.getString();
  http.end();

  int parsed = -1;
  int idx = resp.indexOf("state");
  if (idx >= 0) {
    int colon = resp.indexOf(":", idx);
    if (colon >= 0) {
      int endBrace = resp.indexOf("}", colon);
      int comma = resp.indexOf(",", colon);
      int end = -1;
      if (comma != -1 && endBrace != -1) end = min(comma, endBrace);
      else if (endBrace != -1) end = endBrace;
      else if (comma != -1) end = comma;

      if (end > colon) {
        String val = resp.substring(colon + 1, end);
        val.trim();
        parsed = val.toInt();
        if (parsed == 0 || parsed == 1) {
          currentAlertState = parsed;
        } else {
          parsed = -1;
        }
      }
    }
  }

  if (parsed == -1) {
    Serial.printf("No se pudo parsear GET alert. Resp: %s. Usando cache: %d\n", resp.c_str(),
                  currentAlertState);
    return (currentAlertState != -1) ? currentAlertState : 0;
  }

  Serial.printf("Estado actual obtenido: %d\n", parsed);
  return parsed;
}

void toggleAlertState() {
  int current = getCurrentAlertState();
  int target = (current == 1) ? 0 : 1;

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi no conectado, no se puede hacer toggle.");
    showLcdMessage("ERROR WiFi", "Sin conexion");
    playErrorBeep();
    return;
  }

  HTTPClient http;
  http.begin(ALERT_URL);
  http.addHeader("Content-Type", "application/json");

  String payload = "{\"state\": ";
  payload += String(target);
  payload += "}";

  int code = http.POST(payload);
  if (code > 0) {
    String resp = http.getString();
    Serial.printf("Toggle alert (%d): %s\n", code, resp.c_str());

    int parsed = -1;
    int idx = resp.indexOf("state");
    if (idx >= 0) {
      int colon = resp.indexOf(":", idx);
      if (colon >= 0) {
        int endBrace = resp.indexOf("}", colon);
        int comma = resp.indexOf(",", colon);
        int end = -1;
        if (comma != -1 && endBrace != -1) end = min(comma, endBrace);
        else if (endBrace != -1) end = endBrace;
        else if (comma != -1) end = comma;

        if (end > colon) {
          String val = resp.substring(colon + 1, end);
          val.trim();
          parsed = val.toInt();
          if (parsed == 0 || parsed == 1) {
            currentAlertState = parsed;
          } else {
            parsed = -1;
          }
        }
      }
    }

    if (parsed == -1) {
      currentAlertState = target;
    }
    
    playToggleSuccessBeep();
    showLcdMessage("TOGGLE OK", "Estado: " + String(currentAlertState));
  } else {
    Serial.printf("Error POST alert: %s\n", http.errorToString(code).c_str());
    showLcdMessage("ERROR TOGGLE", "Reintentando...");
    playErrorBeep();
  }
  http.end();
}

void setColorByTemperature(float temp) {
  int r = 0, g = 0, b = 0;
  if (temp <= 20) {
    r = 0; g = 0; b = 255;
  } else if (temp <= 25) {
    float f = (temp - 20) / 5.0;
    r = 0;
    g = int(255 * f);
    b = int(255 * (1 - f));
  } else if (temp <= 29) {
    float f = (temp - 25) / 4.0;
    r = int(255 * f);
    g = 255;
    b = 0;
  } else {
    r = 255; g = 0; b = 0;
  }
  setColor(r, g, b);
}

void setColor(int r, int g, int b) {
  ledcWrite(redPin, 255 - constrain(r, 0, 255));
  ledcWrite(greenPin, 255 - constrain(g, 0, 255));
  ledcWrite(bluePin, 255 - constrain(b, 0, 255));
}