/*
  ESP32 FINGERPRINT ATTENDANCE CONTROLLER
  ---------------------------------------
  Before uploading, read INSTALL.md in this folder.
  Board: "ESP32 Dev Module", esp32 by Espressif Systems version 2.0.17.

  ESP32 Serial2:
      RX = GPIO16
      TX = GPIO17

  Mega 2560 -> ESP32:
      NoFinger\n
      Finger\n
      A\n
      B\n
      G\n
      <fingerprint ID>\n

  ESP32 -> Mega:
      Connected to: dekut WSS = -xx\n
      No WiFi Connection\n
      READY\n
      CANCELLED\n
      ERROR_CLOCK_MODE\n
      ERROR_FINGER_ID\n
      POST_OK\n
      POST_FAIL\n
      NOT_REGISTERED\n   (the print has no ID number yet)
      CHECK_ID\n         (the ID needs an administrator)
*/

#include <WiFi.h>
#include <HTTPClient.h>
#include <ESPmDNS.h>

#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR != 2
#error "Use esp32 by Espressif Systems version 2.0.17 (Tools > Board > Boards Manager)."
#endif

// ============================================================
//  UNIT LABEL: set in UnitLabel.cpp (the one line there), for each terminal
//  you flash. One letter (A-Z), optionally followed by a letter or digit.
//  It lives in its own small file so that a new label does not recompile
//  the whole program: flash_esp32.ps1 only rebuilds that file and links.
// ============================================================
extern const char unitLabelText[];
#define DEVICE_LABEL unitLabelText

#include "TerminalSync.h"

// ------------------------------------------------------------
// SERIAL2
// ------------------------------------------------------------
#define RXD2 16
#define TXD2 17

// ------------------------------------------------------------
// WIFI
// ------------------------------------------------------------
const char* ssid     = WIFI_SSID;      // set in Secrets.h
const char* password = WIFI_PASSWORD;

// ------------------------------------------------------------
// SERVER
// ------------------------------------------------------------
// Set to 1 to send attendance to attendance_server/server.py on your PC.
// The PC is found by its name (mDNS), so its IP address may change.
#define USE_LOCAL_SERVER 0
#if USE_LOCAL_SERVER
const char* serverURL =
  "http://grand-regent.local:8002/api/StudentStatusTest/stafflog";
#else
const char* serverURL =
  "http://41.89.227.241:8002/api/StudentStatusTest/stafflog";
#endif

// ------------------------------------------------------------
// PROTOCOL
// ------------------------------------------------------------
const String NO_FINGER = "NoFinger";
const String FINGER    = "Finger";

// ------------------------------------------------------------
// GLOBAL VARIABLES
// ------------------------------------------------------------
String wifiStrength;
String wifiName;
String wifiNameStrength;
String fingerAndDeviceID;

int fingerprintID = 0;
int clockMode = 0;
int postCode = 0;

char buffer1[400];

unsigned long lastWiFiAttempt = 0;
// Long enough for a slow association and DHCP to finish before restarting it.
const unsigned long WIFI_RETRY_INTERVAL = 30000;

// ------------------------------------------------------------
// FUNCTION PROTOTYPES
// IMPORTANT: Explicit prototypes avoid Arduino IDE auto-prototype
// problems when functions use Arduino String/reference types.
// ------------------------------------------------------------
bool connectWiFi(unsigned long timeoutMs);
void maintainWiFi();
void getWifiDetails();
bool readSerialLine(String &message, unsigned long timeoutMs, bool quiet = false);
void handleNoFinger();
void handleFinger();
void receiveData();
bool postFingerPrintID(String fingerID, int direction);
String serverAddress(bool fresh);
String describeServer();

// ============================================================
// SETUP
// ============================================================
void setup()
{
  Serial.setRxBufferSize(8192); // Whole ID lists can be pasted.
  Serial.begin(115200);

  Serial2.begin(115200, SERIAL_8N1, RXD2, TXD2);
  Serial2.setTimeout(1000);
  setupTerminalSync();

  delay(500);

  Serial.println();
  Serial.println("==========================================");
  Serial.println(" ESP32 ATTENDANCE CONTROLLER");
  Serial.println("==========================================");

  Serial.print("Firmware: ");
  Serial.println(FIRMWARE_VERSION);

  Serial.print("Unit label: ");
  Serial.println(deviceID);

  Serial.print("Serial2 RX: GPIO");
  Serial.println(RXD2);

  Serial.print("Serial2 TX: GPIO");
  Serial.println(TXD2);

  // WiFi configuration
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);

  // Keep WiFi responsive for an always-on attendance terminal.
  WiFi.setSleep(false);

  Serial.println();
  WiFi.begin(ssid, password);

  Serial.println();
  Serial.println("Waiting for Mega 2560...");
  Serial.println("==========================================");

  // Restart if the program ever stops making progress for two minutes.
  esp_task_wdt_init(120, true);
  esp_task_wdt_add(NULL);
}

// ============================================================
// LOOP
// ============================================================
void loop()
{
  esp_task_wdt_reset();
  serviceSyncConsole();
  maintainWiFi();
  // Advertise readiness continuously; consume TCP sync requests only inside
  // the Mega's NoFinger service window so ready peers are not rejected Busy.
  tickPeerDiscovery();

  if (Serial2.available() > 0)
  {
    String message;

    if (readSerialLine(message, 3000))
    {
      // The idle poll repeats continuously; logging it would bury sync events.
      if (!message.equals(NO_FINGER) && !message.startsWith("UI_CAPS"))
      {
        Serial.print("Received from Mega: [");
        Serial.print(message);
        Serial.println("]");
      }

      if (handleTerminalCommand(message)) {}
      else if (message.equals(NO_FINGER))
      {
        handleNoFinger();
      }
      else if (message.equals(FINGER))
      {
        handleFinger();
      }
      else
      {
        Serial.print("Unknown message: ");
        Serial.println(message);
      }
    }
  }

  delay(5);
}

// ============================================================
// WIFI CONNECTION
// ============================================================
bool connectWiFi(unsigned long timeoutMs)
{
  if (WiFi.status() == WL_CONNECTED)
  {
    return true;
  }

  Serial.println("Connecting to WiFi...");
  Serial.print("SSID: ");
  Serial.println(ssid);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);

  WiFi.begin(ssid, password);

  unsigned long startTime = millis();

  while (WiFi.status() != WL_CONNECTED &&
         millis() - startTime < timeoutMs)
  {
    delay(500);
    Serial.print(".");
  }

  Serial.println();

  if (WiFi.status() == WL_CONNECTED)
  {
    Serial.println("WiFi connected.");

    Serial.print("SSID: ");
    Serial.println(WiFi.SSID());

    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());

    Serial.print("Gateway: ");
    Serial.println(WiFi.gatewayIP());

    Serial.print("WiFi RSSI: ");
    Serial.print(WiFi.RSSI());
    Serial.println(" dBm");

    Serial.print("MAC Address: ");
    Serial.println(WiFi.macAddress());

    lastWiFiAttempt = millis();
    return true;
  }

  Serial.print("WiFi connection failed. Status = ");
  Serial.println(WiFi.status());

  lastWiFiAttempt = millis();
  return false;
}

// ============================================================
// WIFI MAINTENANCE
// ============================================================
void maintainWiFi()
{
  if (WiFi.status() == WL_CONNECTED) return;
  if (millis() - lastWiFiAttempt < WIFI_RETRY_INTERVAL) return;
  lastWiFiAttempt = millis();
  WiFi.disconnect(false, false);
  WiFi.begin(ssid, password);
}

// ============================================================
// GET WIFI DETAILS
// ============================================================
void getWifiDetails()
{
  // Background maintainWiFi() handles reconnect.
  if (WiFi.status() == WL_CONNECTED)
  {
    wifiStrength = String(WiFi.RSSI());
    wifiName = WiFi.SSID();

    wifiNameStrength =
      "Connected to: " +
      wifiName +
      " WSS = " +
      wifiStrength;
  }
  else
  {
    wifiNameStrength = "No WiFi Connection";
  }

  // Report connection changes only, not every signal reading.
  static int lastState = -1;
  int state = WiFi.status() == WL_CONNECTED;
  if (state != lastState)
  {
    lastState = state;
    Serial.print("WiFi status: ");
    Serial.println(wifiNameStrength);
  }
}

// ============================================================
// READ ONE LINE FROM SERIAL2
// ============================================================
bool readSerialLine(String &message, unsigned long timeoutMs, bool quiet)
{
  message = "";

  unsigned long startTime = millis();

  while (millis() - startTime < timeoutMs)
  {
    while (Serial2.available() > 0)
    {
      char c = (char)Serial2.read();

      if (c == '\n')
      {
        message.trim();
        return true;
      }

      if (c != '\r')
      {
        message += c;
      }

      if (message.length() > 100)
      {
        Serial.println("ERROR: Serial2 message too long.");
        message = "";
        return false;
      }
    }

    delay(1);
  }

  if (!quiet) Serial.println("ERROR: Serial2 receive timeout.");
  return false;
}

// ============================================================
// HANDLE NoFinger
// ============================================================
void handleNoFinger()
{
  serviceTerminalSync();
  getWifiDetails();

  Serial2.println(wifiNameStrength);
}

// ============================================================
// HANDLE Finger
// ============================================================
void handleFinger()
{
  Serial.println("Finger detected.");

  // The Mega displays the clocking menu immediately after sending
  // Finger. Do not send an extra READY line because that line can
  // become stale data in the Mega UART receive buffer.
  receiveData();
}

// ============================================================
// RECEIVE CLOCK MODE AND FINGERPRINT ID
// ============================================================
void receiveData()
{
  String clockModeString;
  String fingerprintIDString;

  Serial.println("Waiting for clock mode...");

  // Wait for a valid clock command. If a stale NoFinger message
  // arrives, ignore it and keep waiting for A, B, or G.
  unsigned long clockStart = millis();

  while (millis() - clockStart < 15000)
  {
    // Quiet: the user has simply not pressed A or B yet.
    if (!readSerialLine(clockModeString, 1000, true))
    {
      continue;
    }

    Serial.print("Clock mode candidate: ");
    Serial.println(clockModeString);

    if (clockModeString.equals("NoFinger"))
    {
      Serial.println("Ignoring stale NoFinger message.");
      continue;
    }

    if (clockModeString.equals("G"))
    {
      Serial.println("Clocking cancelled.");
      Serial2.println("CANCELLED");
      return;
    }

    if (clockModeString.equals("A") || clockModeString.equals("B"))
    {
      break;
    }

    Serial.println("Ignoring unknown clock command.");
  }

  if (!clockModeString.equals("A") &&
      !clockModeString.equals("B"))
  {
    Serial.println("ERROR: Clock mode timeout.");
    Serial2.println("ERROR_CLOCK_MODE");
    return;
  }

  Serial.print("Clock mode received: ");
  Serial.println(clockModeString);

  // Preserve original server mapping:
  // A = direction 1
  // B = direction 0
  if (clockModeString.equals("A"))
  {
    clockMode = 1;
  }
  else if (clockModeString.equals("B"))
  {
    clockMode = 0;
  }
  else
  {
    Serial.println("ERROR: Invalid clock mode.");
    Serial2.println("ERROR_CLOCK_MODE");
    return;
  }

  Serial.println("Waiting for fingerprint ID...");

  if (!readSerialLine(fingerprintIDString, 10000))
  {
    Serial.println("ERROR: Fingerprint ID timeout.");
    Serial2.println("ERROR_FINGER_ID");
    return;
  }

  Serial.print("Fingerprint ID received: ");
  Serial.println(fingerprintIDString);

  // The Mega sends the sensor slot. Attendance is reported under the ID number
  // the organisation gave this print, which is the same on every terminal.
  bool digits = fingerprintIDString.length() > 0;
  for (size_t i = 0; i < fingerprintIDString.length(); ++i)
    digits = digits && isDigit(fingerprintIDString[i]);

  if (!digits)
  {
    Serial.println("ERROR: Invalid fingerprint ID.");
    Serial2.println("ERROR_FINGER_ID");
    return;
  }

  uint16_t person = 0;
  long slot = fingerprintIDString.toInt();
  // The keypad asks about the slot first; that is when the sensor is checked.
  if (slot != peekedSlot || millis() - peekedAt > 60000UL)
  {
    Serial.println("ERROR: The sensor was not checked for this finger; nothing sent.");
    Serial2.println("ERROR_SENSOR_CHECK");
    return;
  }
  peekedSlot = -1;
  ClockResult result = slot < MAX_SLOTS && labelOK(deviceID) && catalogReady
                         ? resolveSlot(slot, person)
                         : CLOCK_UNMAPPED;
  if (result == CLOCK_UNMAPPED)
  {
    Serial.println("ERROR: This print has no ID number yet; nothing sent.");
    Serial2.println("NOT_REGISTERED");
    return;
  }
  if (result == CLOCK_CHECK)
  {
    // Posting the wrong person is worse than not posting.
    Serial.println("ERROR: ID " + String(person) + " needs checking; nothing sent.");
    Serial2.println("@PERSON " + String(person));
    Serial2.println("CHECK_ID");
    return;
  }
  Serial2.println("@PERSON " + String(person)); // For the result screen.
  fingerprintID = person;
  fingerAndDeviceID =
    String(fingerprintID) + deviceID;

  Serial.println("------------------------------------------");
  Serial.print("Clock Mode: ");
  Serial.println(clockMode);

  Serial.print("Fingerprint ID: ");
  Serial.println(fingerprintID);

  Serial.print("Device ID: ");
  Serial.println(deviceID);

  Serial.print("Fingerprint + Device ID: ");
  Serial.println(fingerAndDeviceID);
  Serial.println("------------------------------------------");

  Serial.println("POSTING DATA STARTED");

  bool success =
    postFingerPrintID(fingerAndDeviceID, clockMode);

  Serial.println("POSTING DATA ENDED");

  if (success)
  {
    Serial2.println("POST_OK");
  }
  else
  {
    Serial2.println("POST_FAIL");
  }
}

// ============================================================
// SERVER ADDRESS
// ============================================================
// The server may be given as an IP address, a domain name, an mDNS name
// (pc-name.local) or a bare PC name.
String urlHost(const String &url)
{
  int start = url.indexOf("://") + 3;
  int end = start;
  while (end < (int)url.length() && url[end] != ':' && url[end] != '/') ++end;
  return url.substring(start, end);
}

// Returns the URL to post to. IP addresses and domain names are left for the
// network stack (a domain keeps its name, so virtual hosts work). Local names
// are replaced by the address that answers on this Wi-Fi; the last answer is
// kept, so one missed lookup does not stop clocking. Empty when a local name
// has never been found.
String serverAddress(bool fresh)
{
  String url = serverOverride.length() ? serverOverride : String(serverURL);
  String host = urlHost(url);
  String name = host;
  name.toLowerCase();
  bool mdnsName = name.endsWith(".local");
  if (!mdnsName && name.indexOf('.') >= 0) return url; // IP address or domain
  if (mdnsName) name.remove(name.length() - 6);

  static String known;
  static uint32_t address = 0;
  static unsigned long foundAt = 0;
  if (known != name)
  {
    known = name;
    foundAt = 0;
    address = settings.getString("srvhost", "") == name ? settings.getUInt("srvip", 0) : 0;
  }

  if (fresh || !foundAt || millis() - foundAt > 300000UL)
  {
    // A bare name may be known to the network's DNS; otherwise ask by mDNS.
    IPAddress answer((uint32_t)0);
    if (!mdnsName && !WiFi.hostByName(host.c_str(), answer)) answer = IPAddress((uint32_t)0);
    if (!uint32_t(answer))
    {
      static bool started = false;
      if (!started) started = MDNS.begin(("terminal-" + hexText(selfID, 6)).c_str());
      if (started) answer = MDNS.queryHost(name.c_str(), 2000);
    }
    // Some networks publish .local names in ordinary DNS.
    if (!uint32_t(answer) && mdnsName && !WiFi.hostByName(host.c_str(), answer)) answer = IPAddress((uint32_t)0);

    if (uint32_t(answer))
    {
      if (uint32_t(answer) != address || settings.getString("srvhost", "") != name)
      {
        settings.putUInt("srvip", uint32_t(answer));
        settings.putString("srvhost", name);
        Serial.println("Found " + host + " at " + answer.toString());
      }
      address = uint32_t(answer);
      foundAt = nonzeroTimestamp(millis());
    }
    else
    {
      Serial.println("No answer for " + host + (address ? "; using the last address" : ""));
    }
  }

  if (!address) return String();
  int at = url.indexOf("://") + 3;
  return url.substring(0, at) + IPAddress(address).toString() + url.substring(at + host.length());
}

// For SYNC_STATUS: what the server address currently points to.
String describeServer()
{
  String url = serverOverride.length() ? serverOverride : String(serverURL);
  if (WiFi.status() != WL_CONNECTED) return url + " (not checked: no Wi-Fi)";
  String usable = serverAddress(true);
  IPAddress address;
  if (!usable.length() || !WiFi.hostByName(urlHost(usable).c_str(), address)) return url + " NOT FOUND";
  return url + " -> " + address.toString();
}

// ============================================================
// POST FINGERPRINT ID TO SERVER
// ============================================================
bool postFingerPrintID(String fingerID, int direction)
{
  Serial.println("Get Authentication");

  if (WiFi.status() != WL_CONNECTED)
  {
    Serial.println("WiFi disconnected before HTTP POST.");
    Serial.println("Attempting WiFi reconnection...");

    if (!connectWiFi(15000))
    {
      Serial.println("ERROR: WiFi connection unavailable.");
      return false;
    }
  }

  String base = serverAddress(false);

  for (int attempt = 0; ; ++attempt)
  {
    if (!base.length())
    {
      Serial.println("ERROR: Server not found on this Wi-Fi.");
      return false;
    }

    snprintf(buffer1, sizeof(buffer1), "%s?fingerId=%s&direction=%d",
             base.c_str(), fingerID.c_str(), direction);

    Serial.println("Server URL:");
    Serial.println(buffer1);

    WiFiClient client;
    HTTPClient http;

    if (!http.begin(client, buffer1))
    {
      Serial.println("ERROR: HTTP begin failed.");
      return false;
    }

    http.setTimeout(10000);
    http.addHeader("Content-Type", "application/json");

    // Send a non-empty JSON body so the server receives an explicit
    // Content-Length instead of rejecting the request with HTTP 411.
    postCode = http.POST("{}");

    // Nothing was sent if the connection failed: the PC may have a new address.
    if (postCode == HTTPC_ERROR_CONNECTION_REFUSED && !attempt)
    {
      http.end();
      String latest = serverAddress(true);
      if (latest != base) { base = latest; continue; }
      return false;
    }

    Serial.print("HTTP Response Code: ");
    Serial.println(postCode);

    bool success = false;

    if (postCode > 0)
    {
      String payload = http.getString();

      Serial.println("Server Response:");
      Serial.println(payload);

      if (postCode >= 200 && postCode < 300)
      {
        success = true;
      }
    }
    else
    {
      Serial.print("HTTP POST Error: ");
      Serial.println(postCode);
    }

    http.end();
    return success;
  }
}
