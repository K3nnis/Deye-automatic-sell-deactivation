#include <WiFiManager.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <ESP8266mDNS.h>
#include <ESP8266WebServer.h>
#include <ModbusMaster.h>
#include <SoftwareSerial.h>
#include <LittleFS.h> // Bruges til at gemme indstillinger permanent
#include "secrets.h" // Kopier secrets.example.h til secrets.h og ret kodeordet

// MAX485 board transmitter aktivering
#define MAX485_DE_RE   16 // D0 på ESP8266

ModbusMaster node;
const int softSerialRxPin = 5;  // D1 på ESP8266
const int softSerialTxPin = 4;  // D2 på ESP8266
SoftwareSerial softSerial(softSerialRxPin, softSerialTxPin);

// Globale variabler med standardværdier
float thresholdValue = 0.10;
String urlDK1 = "https://api.energidataservice.dk/dataset/DayAheadPrices?start=now-PT15M&columns=TimeDK%2CPriceArea%2CDayAheadPriceDKK&filter=%7B%22PriceArea%22:%5B%22DK1%22%5D%7D&sort=TimeDK&limit=1&timezone=DK";
String urlDK2 = "https://api.energidataservice.dk/dataset/DayAheadPrices?start=now-PT15M&columns=TimeDK%2CPriceArea%2CDayAheadPriceDKK&filter=%7B%22PriceArea%22:%5B%22DK2%22%5D%7D&sort=TimeDK&limit=1&timezone=DK";
String energiNetAPI;

unsigned long lastTime = 0;
unsigned long timerDelay = 300000; // 5 minutter

float spotPrice, totalPriceKrone, PriceKrone;
String spotPriceString, priceAreaString, hourDkString;
bool dk1Active = true;
bool dk2Active = false;
bool solarsellOn = true;
bool thresholdSaved = false;

ESP8266WebServer server(80);

// --- FUNKTIONER TIL HUKOMMELSE (LittleFS) ---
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
      deserializeJson(doc, configFile);
      if (doc.containsKey("threshold")) thresholdValue = doc["threshold"];
      if (doc.containsKey("url1")) urlDK1 = doc["url1"].as<String>();
      if (doc.containsKey("url2")) urlDK2 = doc["url2"].as<String>();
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

  // Start filsystem og indlæs gemte data
  if (LittleFS.begin()) {
    loadConfig();
  } else {
    Serial.println("LittleFS fejl!");
  }

  WiFiManager wifiManager;
  wifiManager.autoConnect(SETUP_AP_SSID, SETUP_AP_PASSWORD);
  
  if (MDNS.begin("Autospot")) {
    server.on("/", handleRoot);
    server.on("/dk1", handleDK1);
    server.on("/dk2", handleDK2);
    server.on("/save", handleSave);
    server.begin();
  }
}

void loop() {
  server.handleClient();
  MDNS.update();

  if ((millis() - lastTime) > timerDelay) {
    thresholdSaved = false; // Nulstil besked på skærmen efter opdatering
    if (WiFi.status() == WL_CONNECTED) {
      energiNetAPI = dk1Active ? urlDK1 : urlDK2;

      String jsonBuffer = httpGETRequest(energiNetAPI.c_str());
      DynamicJsonDocument doc(2048);
      deserializeJson(doc, jsonBuffer);

      if (doc.containsKey("records") && doc["records"].size() > 0) {
        spotPrice = doc["records"][0]["DayAheadPriceDKK"];
        priceAreaString = doc["records"][0]["PriceArea"].as<String>();
        hourDkString = doc["records"][0]["TimeDK"].as<String>();
        
        float taxPercentage = 0.25;
        float totalPrice = spotPrice * (1 + taxPercentage);
        totalPriceKrone = totalPrice / 1000.0;
        PriceKrone = spotPrice / 1000.0;

        if (totalPriceKrone > thresholdValue) {
          sendModbusMessage("solarsell_on");
        } else {
          sendModbusMessage("solarsell_off");
        }
      }
    }
    lastTime = millis();
  }
}

String httpGETRequest(const char* serverName) {
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.begin(client, serverName);
  int httpResponseCode = http.GET();
  String payload = (httpResponseCode > 0) ? http.getString() : "{}";
  http.end();
  return payload;
}

void handleRoot() {
  String html = "<html><head><title>El-Spot Pris</title>";
  html += "<meta name='viewport' content='width=device-width, initial-scale=1'><meta charset='UTF-8'>";
  html += "<style>body{font-family:Arial,sans-serif;max-width:600px;margin:20px auto;padding:15px;background:#f4f4f4;}";
  html += ".card{background:white;padding:20px;border-radius:10px;box-shadow:0 2px 5px rgba(0,0,0,0.1);}";
  html += "input[type=text]{width:100%;padding:10px;margin:10px 0;border:1px solid #ccc;border-radius:5px;}";
  html += "input[type=submit]{padding:10px 20px;cursor:pointer;border-radius:5px;border:none;background:#2196F3;color:white;}";
  html += ".btn-area{display:flex;gap:10px;margin-bottom:20px;}</style></head><body>";
  
  html += "<div class='card'><h1>El-Spot Pris</h1>";
  html += "<p>Tid: <b>" + hourDkString + "</b> (" + priceAreaString + ")</p>";
  html += "<p>Pris Inkl. moms: <b style='font-size:1.5em;'>" + String(totalPriceKrone, 2) + " Kr.</b></p>";
  html += "<p>Salg: <b>" + String(solarsellOn ? "TIL (Sælger)" : "FRA (Stopper)") + "</b></p>";
  
  html += "<div class='btn-area'><form action='/dk1' method='POST'><input type='submit' value='Skift til DK1' " + String(dk1Active?"disabled style='background:#ccc'":"") + "></form>";
  html += "<form action='/dk2' method='POST'><input type='submit' value='Skift til DK2' " + String(dk2Active?"disabled style='background:#ccc'":"") + "></form></div>";

  html += "<hr><h3>Indstillinger (Gemmes permanent)</h3><form action='/save' method='POST'>";
  html += "Pris grænse for salg (Kr): <input type='text' name='threshold' value='" + String(thresholdValue, 2) + "'>";
  html += "Energinet URL (DK1): <input type='text' name='url1' value='" + urlDK1 + "'>";
  html += "Energinet URL (DK2): <input type='text' name='url2' value='" + urlDK2 + "'>";
  html += "<input type='submit' value='Gem alle ændringer' style='background:#4CAF50;width:100%;font-weight:bold;'>";
  html += "</form>";
  
  if (thresholdSaved) html += "<p style='color:green;text-align:center;'><b>Indstillinger gemt og aktiveret!</b></p>";
  html += "<p style='font-size:0.8em;text-align:center;margin-top:20px;'>&copy; 2023 Keso-tek - V.1.3 (Dynamisk URL)</p></div>";
  html += "</body></html>";
  server.send(200, "text/html", html);
}

void handleSave() {
  if (server.hasArg("threshold")) thresholdValue = server.arg("threshold").toFloat();
  if (server.hasArg("url1")) urlDK1 = server.arg("url1");
  if (server.hasArg("url2")) urlDK2 = server.arg("url2");
  saveConfig(); // Gemmer til LittleFS
  thresholdSaved = true;
  server.sendHeader("Location", "/");
  server.send(302);
}

void handleDK1() { dk1Active = true; dk2Active = false; server.sendHeader("Location", "/"); server.send(302); }
void handleDK2() { dk1Active = false; dk2Active = true; server.sendHeader("Location", "/"); server.send(302); }

void sendModbusMessage(String message) {
  uint16_t val;
  if (node.readHoldingRegisters(145, 1) == node.ku8MBSuccess) {
    val = (message == "solarsell_on") ? 1 : 0;
    solarsellOn = (val == 1);
    node.setTransmitBuffer(0, val);
    node.writeMultipleRegisters(145, 1);
  }
}