# AutoSpot – Automatisk stop af solcellesalg på Deye-invertere

AutoSpot er en lille ESP8266-boks, der hver 15. minut henter den aktuelle elspotpris fra
[Energinets Energi Data Service](https://www.energidataservice.dk/) og automatisk **slår salg
af solcellestrøm fra**, når prisen er for lav (eller negativ), og **til igen**, når prisen stiger.

Styringen sker direkte på inverteren via **Modbus RS485** gennem et MAX485-modul.

![AutoSpot-enheden](docs/billeder/autospot-enhed.jpg)

## Funktioner

- Henter dagens spotpris (DayAheadPrices) for **DK1** (Vestdanmark) eller **DK2** (Østdanmark)
- Beregner prisen inkl. 25 % moms i kr./kWh
- Skriver til Deye-inverterens **register 145** (solar sell): `1` = salg til, `0` = salg fra
- Webside på `http://autospot.local` med aktuel pris, status og indstillinger
- Grænseprisen og API-adresserne gemmes permanent (LittleFS), så de overlever strømsvigt
- Wi-Fi-opsætning via telefonen, så der ikke skal stå Wi-Fi-kodeord i koden (WiFiManager)
- **V1.4:** Opdatering af firmware over Wi-Fi (OTA) og præcis tidsstyring via NTP

## Hardware

| Komponent | Bemærkning |
|---|---|
| ESP8266 NodeMCU v2 (ESP-12E/F) | Mikrocontroller med Wi-Fi |
| MAX485 TTL-til-RS485-modul | Oversætter til Modbus RS485 |
| Netværkskabel (RJ45, T-568B) | Til inverterens RS485/BMS-port |
| USB-strømforsyning (5 V) | Strøm til ESP8266 |

### Forbindelser

![Forbindelsesdiagram](docs/billeder/diagram.png)

| MAX485 | ESP8266 |
|---|---|
| VCC | VIN (5 V) |
| GND | GND |
| RO | D1 (GPIO5) |
| DE + RE (forbundet sammen) | D0 (GPIO16) |
| DI | D2 (GPIO4) |
| A / B | RS485 A/B på inverteren via RJ45 (se diagrammet) |

Diagrammet findes også som redigerbar fil i [`docs/diagram.drawio`](docs/diagram.drawio) (åbnes på [diagrams.net](https://app.diagrams.net)) og som [PDF](docs/diagram.pdf).

## Mappestruktur

```
AutoSpot/
  AutoSpot.ino           Firmware (åbnes i Arduino IDE)
  secrets.example.h      Skabelon til secrets.h
docs/
  billeder/              Billeder til README
  diagram.drawio / .pdf  Forbindelsesdiagram
  api-noter.txt          Noter og eksempler på Energinet API-URL'er
```

## Software og afhængigheder

Projektet bygges med **Arduino IDE** (eller arduino-cli).

1. Tilføj ESP8266-boards: *Filer → Indstillinger → Yderligere board-URL'er*:
   `https://arduino.esp8266.com/stable/package_esp8266com_index.json`
2. Installer **esp8266** via Boards Manager, og vælg boardet **NodeMCU 1.0 (ESP-12E Module)**.
3. Installer disse biblioteker via Library Manager:

| Bibliotek | Forfatter | Bruges i |
|---|---|---|
| WiFiManager | tzapu | Wi-Fi-opsætning |
| ArduinoJson (v6.x) | Benoit Blanchon | Læser API-svaret |
| ModbusMaster | Doc Walker | Modbus til inverteren |
| ElegantOTA | Ayush Sharma | Firmwareopdatering over Wi-Fi |

`ESP8266WiFi`, `ESP8266HTTPClient`, `ESP8266WebServer`, `ESP8266mDNS`, `SoftwareSerial` og `LittleFS`
følger med ESP8266-boardpakken.

## Opsætning

1. **Kopier `AutoSpot/secrets.example.h` til `AutoSpot/secrets.h`**, og vælg dit eget kodeord til
   opsætnings-hotspottet (mindst 8 tegn). `secrets.h` bliver aldrig uploadet til GitHub.
2. Åbn `AutoSpot/AutoSpot.ino` i Arduino IDE, og upload til ESP8266.

### Alternativ: færdig firmware

Under [Releases](../../releases/latest) ligger en færdigkompileret `.bin`-fil til V1.4 (NodeMCU 1.0).
Den kan flashes med fx [ESP Flasher](https://esp.huhn.me/) eller uploades via OTA på
`http://autospot.local/update`. Den færdige firmware bruger standardkodeordet **`Deye1234`** til
opsætnings-hotspottet. Vil du have dit eget kodeord, skal du kompilere selv som beskrevet ovenfor.

### Første gang: forbind til Wi-Fi

1. Tilslut enheden til strøm. Den opretter et Wi-Fi-hotspot, der hedder **AutoSpotSetup**.
2. Forbind med telefonen og brug kodeordet fra din `secrets.h` (eller `Deye1234` med den færdige firmware).
3. Gå til `http://192.168.4.1`, tryk **Configure WiFi**, vælg dit netværk og indtast kodeordet.

| | |
|---|---|
| ![WiFiManager](docs/billeder/wifimanager-start.jpg) | ![Gemt](docs/billeder/wifimanager-gemt.jpg) |

## Brug

Åbn `http://autospot.local` i en browser på samme netværk.

![Webside](docs/billeder/webside.jpg)

- **DK1 / DK2:** Vælg dit prisområde.
- **Pris for deaktivering af salg:** Når prisen inkl. moms (kr./kWh) er *lig med eller under*
  denne værdi, slås salg fra. Standard er `0.10` kr.
- **Indstillinger:** Ret Energinet API-adresserne, hvis API'et ændrer sig, og opdater
  firmware via `http://autospot.local/update`.

> **Bemærk:** Prisen er den rå spotpris + moms. Nettarif, afgifter og elselskabets tillæg er
> ikke medregnet.

> **Sikkerhed:** Websiden og OTA-opdateringen har ingen login. Enheden bør kun være tilgængelig
> på dit lokale netværk og aldrig åbnes direkte mod internettet.

## Versioner

| Version | Ændringer |
|---|---|
| **V1.4** | OTA-opdatering, NTP-tid, opdaterer på minut 2/17/32/47 (15-minutters priser), separat indstillingsside |
| V1.3 | Indstillinger gemmes permanent (LittleFS), redigerbare API-URL'er, nyt design |
| V1.2 | Opdatering hvert 5. minut, nyt API-filter (`Now-PT15M`) |
| V1.1 | Første version |

Koden i `AutoSpot/` er altid den nyeste version. Ældre versioner kan hentes under
[Releases](../../releases).

## API

Data kommer fra datasættet `DayAheadPrices` hos Energi Data Service. Eksempel (DK1):

```
https://api.energidataservice.dk/dataset/DayAheadPrices?start=Now-PT15M&columns=TimeDK%2CPriceArea%2CDayAheadPriceDKK&filter=%7B%22PriceArea%22%3A%20%22DK1%22%7D&sort=TimeDK&limit=1
```

Se [`docs/api-noter.txt`](docs/api-noter.txt) for flere varianter af URL'en.

## Ansvarsfraskrivelse

Brug på eget ansvar. Forkerte Modbus-skrivninger kan ændre inverterens indstillinger. Kontroller,
at register 145 passer til din Deye-model, før du tager enheden i brug.

## Licens

Udgivet under [MIT-licensen](LICENSE).
