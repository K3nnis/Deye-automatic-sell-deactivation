#include <WiFiManager.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <ESP8266mDNS.h>
#include <ESP8266WebServer.h>
#include <ModbusMaster.h>
#include <SoftwareSerial.h>
#include <LittleFS.h>
#include <time.h>
#include <ElegantOTA.h>
#include "secrets.h" // Kopier secrets.example.h til secrets.h og ret kodeordet

// MAX485 pins
#define MAX485_DE_RE   16 
ModbusMaster node;
const int softSerialRxPin = 5;  
const int softSerialTxPin = 4;  
SoftwareSerial softSerial(softSerialRxPin, softSerialTxPin);

// Globale variabler
float thresholdValue = 0.10;
String urlDK1 = "https://api.energidataservice.dk/dataset/DayAheadPrices?start=Now-PT15M&columns=TimeDK%2CPriceArea%2CDayAheadPriceDKK&filter=%7B%22PriceArea%22%3A%20%22DK1%22%7D&sort=TimeDK&limit=1";
String urlDK2 = "https://api.energidataservice.dk/dataset/DayAheadPrices?start=Now-PT15M&columns=TimeDK%2CPriceArea%2CDayAheadPriceDKK&filter=%7B%22PriceArea%22%3A%20%22DK2%22%7D&sort=TimeDK&limit=1";
String energiNetAPI;

unsigned long lastUpdateMillis = 0;
const unsigned long apiSafetyDelay = 300000; 
bool firstRun = true;
bool forceUpdate = false;

float spotPrice = 0, totalPriceKrone = 0;
String priceAreaString = "-", hourDkString = "-";
bool dk1Active = true;
bool dk2Active = false;
bool solarsellOn = true;
bool thresholdSaved = false;

ESP8266WebServer server(80);

// --- HUKOMMELSE ---
void saveConfig() {
  File configFile = LittleFS.open("/config.json", "w");
  if (!configFile) return;
  StaticJsonDocument<1024> doc;
  doc["threshold"] = thresholdValue;
  doc["url1"] = urlDK1;
  doc["url2"] = urlDK2;
  serializeJson(doc, configFile);
  configFile.close();
}

void loadConfig() {
  if (LittleFS.exists("/config.json")) {
    File configFile = LittleFS.open("/config.json", "r");
    if (configFile) {
      StaticJsonDocument<1024> doc;
      if (!deserializeJson(doc, configFile)) {
        thresholdValue = doc["threshold"] | 0.10;
        urlDK1 = doc["url1"].as<String>();
        urlDK2 = doc["url2"].as<String>();
      }
      configFile.close();
    }
  }
}

void preTransmission() { digitalWrite(MAX485_DE_RE, HIGH); }
void postTransmission() { softSerial.flush(); digitalWrite(MAX485_DE_RE, LOW); }

void setup() {
  pinMode(MAX485_DE_RE, OUTPUT);
  digitalWrite(MAX485_DE_RE, LOW);
  softSerial.begin(9600, SWSERIAL_8N1);
  node.begin(1, softSerial);
  node.preTransmission(preTransmission);
  node.postTransmission(postTransmission);
  Serial.begin(9600);

  if (LittleFS.begin()) { loadConfig(); } else { LittleFS.format(); LittleFS.begin(); }

  configTime("CET-1CEST,M3.5.0,M10.5.0/3", "pool.ntp.org", "dk.pool.ntp.org");

  WiFiManager wifiManager;
  wifiManager.autoConnect(SETUP_AP_SSID, SETUP_AP_PASSWORD);

  server.on("/", handleRoot);
  server.on("/settings", handleSettings);
  server.on("/save", handleSave);
  server.on("/dk1", handleDK1);
  server.on("/dk2", handleDK2);
  
  // Start OTA system
  ElegantOTA.begin(&server); 

  server.begin();
  MDNS.begin("Autospot");
}

void loop() {
  server.handleClient();
  ElegantOTA.loop();
  MDNS.update();

  time_t now = time(nullptr);
  struct tm* p_tm = localtime(&now);
  long currentQuarterID = (p_tm->tm_mday * 10000) + (p_tm->tm_hour * 100) + p_tm->tm_min;
  static long lastTriggerID = -1;

  bool safetyOk = (millis() - lastUpdateMillis >= apiSafetyDelay) || firstRun;
  bool isTargetMinute = (p_tm->tm_min == 2 || p_tm->tm_min == 17 || p_tm->tm_min == 32 || p_tm->tm_min == 47);
  bool timeToUpdate = (isTargetMinute && currentQuarterID != lastTriggerID);

  if (safetyOk && (timeToUpdate || forceUpdate || (firstRun && now > 1000000))) {
      if (p_tm->tm_sec >= 5 || firstRun || forceUpdate) {
        lastUpdateMillis = millis();
        lastTriggerID = currentQuarterID;
        firstRun = false;
        forceUpdate = false;

        if (WiFi.status() == WL_CONNECTED) {
          energiNetAPI = dk1Active ? urlDK1 : urlDK2;
          String jsonBuffer = httpGETRequest(energiNetAPI.c_str());
          DynamicJsonDocument doc(4096); 
          if (!deserializeJson(doc, jsonBuffer)) {
            if (doc.containsKey("records") && doc["records"].size() > 0) {
              spotPrice = doc["records"][0]["DayAheadPriceDKK"];
              priceAreaString = doc["records"][0]["PriceArea"].as<String>();
              hourDkString = doc["records"][0]["TimeDK"].as<String>();
              totalPriceKrone = (spotPrice * 1.25) / 1000.0;
              sendModbusMessage(totalPriceKrone > thresholdValue ? "solarsell_on" : "solarsell_off");
            }
          }
        }
      }
  }
}

String httpGETRequest(const char* serverName) {
  WiFiClientSecure client; client.setInsecure();
  HTTPClient http;
  String payload = "{}";
  if (http.begin(client, serverName)) {
    http.setTimeout(8000);
    int code = http.GET();
    if (code == 200) payload = http.getString();
    http.end();
  }
  return payload;
}

void handleRoot() {
  time_t now = time(nullptr);
  struct tm* p_tm = localtime(&now);
  char tidsBuffer[10];
  sprintf(tidsBuffer, "%02d:%02d:%02d", p_tm->tm_hour, p_tm->tm_min, p_tm->tm_sec);

  String html = "<html><head><title>El-Spot Pris</title><meta name='viewport' content='width=device-width, initial-scale=1'><meta charset='UTF-8'>";
  html += "<style>body{font-family:sans-serif;max-width:500px;margin:auto;padding:20px;text-align:center;} .box{background:#fff;padding:20px;border-radius:10px;box-shadow:0 2px 10px rgba(0,0,0,0.1);}";
  html += ".btn{background:#2196F3;color:#fff;padding:10px;border:none;border-radius:4px;width:45%;margin:5px;cursor:pointer;}";
  html += ".green{background:#4CAF50;} .grey{background:#607D8B;}</style></head><body><div class='box'>";
  html += "<h1>El-Spot Pris</h1><p>Tidspunkt: " + hourDkString + "</p><p>Pris Index: " + priceAreaString + "</p>";
  html += "<h2>Inkl. moms: " + String(totalPriceKrone, 2) + " Kr.</h2><p>Lokal tid: " + String(tidsBuffer) + "</p>";
  html += "<p>Salg: <b>" + String(solarsellOn ? "Til" : "Fra") + "</b></p>";
  
  html += "<div style='display:flex;justify-content:center;'><form action='/dk1' method='POST' style='width:100%'><input type='submit' class='btn' value='DK1' " + String(dk1Active?"disabled style='background:#ccc'":"") + "></form>";
  html += "<form action='/dk2' method='POST' style='width:100%'><input type='submit' class='btn' value='DK2' " + String(dk2Active?"disabled style='background:#ccc'":"") + "></form></div>";

  html += "<form action='/save' method='POST'><p>Pris for deaktivering af salg:</p><input type='text' name='threshold' value='" + String(thresholdValue, 2) + "' style='width:92%;padding:10px;margin-bottom:10px;'><br>";
  html += "<input type='submit' class='btn green' style='width:45%' value='Gem Pris'>";
  html += "<input type='button' class='btn grey' style='width:45%' value='Indstillinger' onclick=\"location.href='/settings'\"></form>";
  
  if (thresholdSaved) { html += "<p style='color:green;'>Gemt!</p>"; thresholdSaved = false; }
  html += "<p>2023 Keso-tek - V.1.4</p></div></body></html>";
  server.send(200, "text/html", html);
}

void handleSettings() {
  String html = "<html><head><title>Indstillinger</title><meta name='viewport' content='width=device-width, initial-scale=1'><meta charset='UTF-8'>";
  html += "<style>body{font-family:sans-serif;max-width:500px;margin:auto;padding:20px;} .box{background:#fff;padding:20px;border-radius:10px;box-shadow:0 2px 10px rgba(0,0,0,0.1);}";
  html += "input[type=text]{width:100%;padding:10px;margin:10px 0;} .btn{background:#4CAF50;color:#fff;padding:10px;border:none;width:100%;cursor:pointer;margin-bottom:10px;} .ota-btn{background:#e91e63;}</style></head><body><div class='box'>";
  html += "<h2>Indstillinger</h2><form action='/save' method='POST'>";
  html += "URL DK1:<br><input type='text' name='url1' value='" + urlDK1 + "'>";
  html += "URL DK2:<br><input type='text' name='url2' value='" + urlDK2 + "'>";
  html += "<input type='submit' class='btn' value='Gem og Vend tilbage'></form>";
  html += "<hr><p>Avanceret:</p><input type='button' class='btn ota-btn' value='Opdater Firmware (OTA)' onclick=\"location.href='/update'\">";
  html += "<br><br><a href='/'>Fortryd</a></div></body></html>";
  server.send(200, "text/html", html);
}

void handleSave() {
  if (server.hasArg("threshold")) thresholdValue = server.arg("threshold").toFloat();
  if (server.hasArg("url1")) urlDK1 = server.arg("url1");
  if (server.hasArg("url2")) urlDK2 = server.arg("url2");
  saveConfig();
  thresholdSaved = true;
  server.sendHeader("Location", "/");
  server.send(302);
}

void handleDK1() { dk1Active = true; dk2Active = false; forceUpdate = true; server.sendHeader("Location", "/"); server.send(302); }
void handleDK2() { dk1Active = false; dk2Active = true; forceUpdate = true; server.sendHeader("Location", "/"); server.send(302); }

void sendModbusMessage(String message) {
  uint16_t val;
  if (node.readHoldingRegisters(145, 1) == node.ku8MBSuccess) {
    val = (message == "solarsell_on") ? 1 : 0;
    solarsellOn = (val == 1);
    node.setTransmitBuffer(0, val);
    node.writeMultipleRegisters(145, 1);
  }
}