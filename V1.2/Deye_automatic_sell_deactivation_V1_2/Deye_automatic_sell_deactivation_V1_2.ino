#include <WiFiManager.h>
#include <strings_en.h>
#include <wm_consts_en.h>
#include <wm_strings_en.h>
#include <wm_strings_es.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecure.h>
#include <WiFiClient.h>
#include <ArduinoJson.h>
#include <ESP8266mDNS.h>
#include <ESP8266WebServer.h>
#include <ModbusMaster.h>
#include <SoftwareSerial.h>
#include "secrets.h" // Kopier secrets.example.h til secrets.h og ret kodeordet

// MAX485 board transmitter activation setting for DE and RE. They need to be shorted
#define MAX485_DE_RE   16 // D0 on ESP8266 board

// instantiate ModbusMaster object
ModbusMaster node;

// Define SoftwareSerial pins
const int softSerialRxPin = 5;  // D1 on ESP8266 board RX
const int softSerialTxPin = 4;  // D2 on ESP8266 board TX

// SoftwareSerial object
SoftwareSerial softSerial(softSerialRxPin, softSerialTxPin);

void preTransmission()
{
  digitalWrite(MAX485_DE_RE, HIGH); // Set DE and -RE to HIGH for transmission
}

void postTransmission()
{
  softSerial.flush();  // Use softSerial.flush() instead of Serial.flush()
  digitalWrite(MAX485_DE_RE, LOW); // Set DE and -RE to LOW for reception
}

// URL til Energinet API - DK1 er default
String energiNetAPI = "https://api.energidataservice.dk/dataset/DayAheadPrices?start=Now-PT15M&columns=TimeDK,PriceArea,DayAheadPriceDKK&filter=%7B%22PriceArea%22:[%22DK1%22]%7D&sort=TimeDK&limit=1";

unsigned long lastTime = 0;
unsigned long timerDelay = 300000; //Value in milliseconds ex. 120000 = 2 minutes - 300000 = 5 minutes

float spotPrice;
String spotPriceString;
float totalPriceKrone;
float PriceKrone;
String priceAreaString;
String hourDkString;

bool dk1Active = true; // Start with DK1 button active
bool dk2Active = false;
bool solarsellOn = true; // Assume the initial state is ON


ESP8266WebServer server(80);

// Threshold value to determine when to turn on or off the solarsell
float thresholdValue = 0.10; // Change this value to your desired threshold
bool thresholdSaved = false; // Flag to indicate if the threshold value is saved


void setup() 
{
  pinMode(MAX485_DE_RE, OUTPUT);
  // Init in receive mode
  digitalWrite(MAX485_DE_RE, LOW);

  // Modbus communication runs at 9600 baud, 1 stop bit, No parity (N)
  softSerial.begin(9600, SWSERIAL_8N1);

  // Modbus slave ID 1
  node.begin(1, softSerial);  // Use softSerial instead of Serial
  // Callbacks allow us to configure the RS485 transceiver correctly
  node.preTransmission(preTransmission);
  node.postTransmission(postTransmission);

  // Initialize Serial Monitor for debugging
  Serial.begin(9600);
    
  //Auto Wi-Fi connection setup
    WiFiManager wifiManager;
    wifiManager.autoConnect(SETUP_AP_SSID, SETUP_AP_PASSWORD);
    if (MDNS.begin("Autospot")) { // 'Autospot' will be used as the domain name

  Serial.println("");
  Serial.print("Connected to WiFi network with IP address: ");
  Serial.println(WiFi.localIP());

   server.on("/", handleRoot);
  server.on("/dk1", handleDK1); // Handle DK1 button click
  server.on("/dk2", handleDK2); // Handle DK2 button click
  server.begin();

  //Serial.println("Timer set to 10 minutes (timerDelay variable), it will take 10 minutes before the first data publication from EnergiNet.");

  server.on("/save", handleSave); // Handle Save button click   
  }
}

void loop() {
  server.handleClient();
  MDNS.update();

  if ((millis() - lastTime) > timerDelay) {
    // Reset the thresholdSaved flag to false after the next refresh
    thresholdSaved = false;

    if (WiFi.status() == WL_CONNECTED) {
      // Use the appropriate URL based on the active button
      if (dk1Active) {
        energiNetAPI = "https://api.energidataservice.dk/dataset/DayAheadPrices?start=Now-PT15M&columns=TimeDK,PriceArea,DayAheadPriceDKK&filter=%7B%22PriceArea%22:[%22DK1%22]%7D&sort=TimeDK&limit=1";
      } else if (dk2Active) {
        energiNetAPI = "https://api.energidataservice.dk/dataset/DayAheadPrices?start=Now-PT15M&columns=TimeDK,PriceArea,DayAheadPriceDKK&filter=%7B%22PriceArea%22:[%22DK2%22]%7D&sort=TimeDK&limit=1";
      }

      String jsonBuffer = httpGETRequest(energiNetAPI.c_str());
      DynamicJsonDocument doc(1024);
      deserializeJson(doc, jsonBuffer);

      // Extract the spot price
      spotPrice = doc["records"][0]["DayAheadPriceDKK"];
      spotPriceString = String(spotPrice, 2);

      // Extract the Price Area
      String priceArea = doc["records"][0]["PriceArea"];
      priceAreaString = String(priceArea);

      // Extract the Hour DK
      String hourDk = doc["records"][0]["TimeDK"];
      hourDkString = String(hourDk);

      // Calculate the total price including 25% tax
      float taxPercentage = 0.25; // 25% tax
      float totalPrice = spotPrice * (1 + taxPercentage);
      totalPriceKrone = totalPrice / 1000.0;
      PriceKrone = spotPrice / 1000.0;

      // Check if the threshold value has changed and print it to the Serial Monitor
      if (thresholdSaved) {
        thresholdValue = thresholdValue;
      }

      // Check if spot price is higher or lower than thresholdValue      
      if (totalPriceKrone > thresholdValue) {
        // Send Modbus message to receiver with solarsell on (assuming you have code to do this)
        sendModbusMessage("solarsell_on");
      } else {
        // Send Modbus message to receiver with solarsell off (assuming you have code to do this)
        sendModbusMessage("solarsell_off");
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

  String payload = "{}";

  if (httpResponseCode > 0) {
    payload = http.getString();
  }

  http.end();
  return payload;
}

void handleRoot() {
  String html =
    "<html>\
      <head>\
        <title>El-Spot Pris</title>\
        <meta name='viewport' content='width=device-width, initial-scale=1'>\
        <meta http-equiv='refresh' content='10'>\
        <style>\
          body { font-family: Arial, Helvetica, sans-serif; margin: 0; }\
          h1 { text-align: center; }\
          p { text-align: center; }\
          .container { max-width: 600px; margin: auto; padding: 20px; }\
          .button-container { display: flex; justify-content: center; }\
          form { margin: 10px; }\
        </style>\
      </head>\
      <body>\
        <div class='container'>\
          <h1>El-Spot Pris</h1>\
          <p>Tidspunkt: ";
  html += hourDkString;
  html += "</p>\
          <p>Pris Index: ";
  html += priceAreaString;
 // html += "</p>\
          <p>Spot Pris Ekskl. moms: ";
 // html += String(PriceKrone, 2);
 
  html += " </p>\
          <p>Spot Pris Inkl. moms: ";
  html += "<b>" + String(totalPriceKrone, 2) + "</b>";
  html += " Kr.</p>\
          <p>Salg: ";
  if (solarsellOn) {
    html += "<b>Til</b>";
  } else {
    html += "<b>Fra</b>";
  }
  html += " </p>\
          <div class='button-container'>\
            <form action='/dk1' method='POST'>\
              <input type='submit' value='DK1' ";
  if (dk1Active) {
    html += "disabled";
  }
  html += ">\
            </form>\
            <form action='/dk2' method='POST'>\
              <input type='submit' value='DK2' ";
  if (dk2Active) {
    html += "disabled";
  }
  html += ">\
            </form>\
          </div>\
          <div class='button-container'>\
          <form action='/save' method='POST'>\
            <p><label for='threshold'>Pris for deaktivering af salg:</label></p>\
            <input type='text' id='threshold' name='threshold' value='";
  html += String(thresholdValue, 2); // Display the current threshold value in the input field
  html += "'>\
            <input type='submit' value='Gem'>\
          </form>\
          </div>\
          <p>";
  if (thresholdSaved) {
    html += "Pris gemt succesfuldt!";
  } 
  html += "</p>\
          <p>&copy; 2023 Keso-tek - V.1.2</p>\
        </div>\
      </body>\
    </html>";

  server.send(200, "text/html", html);
}

void handleSave() {
  if (server.hasArg("threshold")) {
    // Read the threshold value from the submitted form
    String thresholdStr = server.arg("threshold");
    thresholdValue = thresholdStr.toFloat();

    // Set the thresholdSaved flag to true for displaying confirmation
    thresholdSaved = true;
  }
  server.sendHeader("Location", "/");
  server.send(302);
}

void handleDK1() {
  dk1Active = true;
  dk2Active = false;
  server.sendHeader("Location", "/");
  server.send(302);
}

void handleDK2() {
  dk1Active = false;
  dk2Active = true;
  server.sendHeader("Location", "/");
  server.send(302);
}

// Send Modbus message to slave device
void sendModbusMessage(String message) {
  uint16_t holdingRegisterValue;
  uint8_t result = node.readHoldingRegisters(145, 1); // Read value of register 145

  if (result == node.ku8MBSuccess) {
    holdingRegisterValue = node.getResponseBuffer(0); // Get value of register 145
    Serial.print("Solarsell: ");
    Serial.println(holdingRegisterValue);

    // Set solarsell On or Off according to spotprice
    if (message == "solarsell_on") {
      solarsellOn = true;
      holdingRegisterValue = 1; // Set 0x01 in register
    } else if (message == "solarsell_off") {
      solarsellOn = false;
      holdingRegisterValue = 0; // Set 0x00 in register
    }

    // Write value to slave device
    node.setTransmitBuffer(0, holdingRegisterValue);
    result = node.writeMultipleRegisters(145, 1);
    if (result != node.ku8MBSuccess) {
      Serial.print("Fejl ved skrivning til Modbus: ");
      Serial.println(result, HEX);
    }
  } else {
    Serial.print("Fejl ved læsning fra Modbus: ");
    Serial.println(result, HEX);
  }
}