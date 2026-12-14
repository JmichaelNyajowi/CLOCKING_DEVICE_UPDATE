// Mega 2560 half of the attendance terminal. Before uploading, read INSTALL.md
// in the ESP32 project folder.
///Setting up fingerprint sensor


#include <Adafruit_Fingerprint.h>


#if (defined(__AVR__) || defined(ESP8266)) && !defined(__AVR_ATmega2560__)
SoftwareSerial mySerial(18, 19);
#else
#define mySerial Serial1
#endif
Adafruit_Fingerprint finger = Adafruit_Fingerprint(&mySerial);
uint16_t id;
bool enrollmentCancelled=false;
bool enrollmentDuplicate=false;
// Unit label, reported by the ESP32 (set DEVICE_LABEL in its sketch).
String deviceID= "K";
// Firmware version of this sketch, and the one the ESP32 reports.
#define UI_VERSION "1.2"
String espVersion="";
// Attendance number of the last print, as reported by the ESP32.
uint16_t lastPerson=0;
// The ESP32 is keeping changes back until C is pressed.
bool syncHeld=false,personFinal=false;


///declarations for fingerprint sensor
uint8_t getFingerprintEnroll();
bool handleSyncLine(const String &line);
void enrollmentBatch(bool reuseMenu);
void deletionMenu();
uint8_t getFingerprintID(void);
void fingerprint_matched(void);
void fingerprin_not_matched(void);
void tft_clocking_menu(void);
void clock_in(void);
void clock_OUT(void);
int convert(void);
void database_deleted(void);
void delete_data(void);
void showWelcomeScreen();
void showWaitingStatus();
void showSystemTerminals();
void ENROLL_FAILED(void);
void beep_init(void);  
void beep_succesfull(void);
void beep_failed(void);

// ESP32 communication helpers
bool readESP32Line(String &response, unsigned long timeoutMs);
bool waitForESP32Response(const char *expected, unsigned long timeoutMs);

int DID =3;

#include <MCUFRIEND_kbv.h> 
#include <SPI.h> //for SPI communication
//#include <MFRC522.h> //for RFID reader
#include <ArduinoJson.h>

//#define RST_PIN 48 //reset pin on the RFID
#define SS_PIN 53 //slave select pin on the RFID

//setup pin for beep
#define buzzer 46

//MFRC522 mfrc522(SS_PIN, RST_PIN); // Create MFRC522 instance

MCUFRIEND_kbv tft; // Create MCUFRIEND_kbv instance

//Colours used for display on the TFT LCD
//FUNCTION DECLARATIONS FOR TFT
void registration_menu(void);
void scan_1();
void image_taken(void);
void scan_2(void);
void succesfull(int ID);
void unsuccesfull(void);
void invalid_ID(void);
long password(void);
void WRONG_PASSWORD(void);

#define BLACK 0x0000
#define WHITE 0xFFFF
#define DARKGREEN 0x03E0
#define DARKCYAN 0x03EF
#define MAROON 0x7800
#define PURPLE 0x780F
#define YELLOW 0xFFE0
#define ORANGE 0xFD20
#define GREENYELLOW 0xAFE5
#define PINK 0xF81F
#define default_password 1697

//SETTING UP TEH FINGERPRINT

#include <Keypad.h>

const byte ROWS = 4; //four rows
const byte COLS = 4; //four columns
//define the cymbols on the buttons of the keypads
char hexaKeys[ROWS][COLS] = {
{'2', '5', '8', '0'},
  {'1', '4', '7', '*'},
  {'3', '6', '9', '#'},
  {'A', 'B', 'C', 'D'}
};
byte rowPins[ROWS] = {A6, A7, A8, A9}; //connect to the row pinouts of the keypad
byte colPins[COLS] = {A10, A11, A12, A13}; //connect to the column pinouts of the keypad

//initialize an instance of class NewKeypad
Keypad customKeypad = Keypad( makeKeymap(hexaKeys), rowPins, colPins, ROWS, COLS); 

String wifiStrength="Searching for WiFi";
bool headerDirty=true; // Redraw the Wi-Fi header only when needed.

#include "TerminalSyncUI.h"

void setup() {
  Serial.begin(9600); 
  Serial2.begin(115200);
  Serial2.setTimeout(1000); 
  SPI.begin();
// pinMode(indicatorLED, OUTPUT);
// digitalWrite(indicatorLED,LOW);  
// set up the tft and its homescreen
  tft.reset();
  Serial.print(F("TFT driver ID 0x"));Serial.println(tft.readID(),HEX); // 0x9341 expected
  tft.begin(0x9341);
  tft.setRotation(1);
  showWelcomeScreen();
  delay(2000);
  showWaitingStatus();
  beep_init();
//starting up fingerprint sensor

delay(100);
  Serial.println(F("\n\nAdafruit Fingerprint sensor enrollment"));

  // set the data rate for the sensor serial port
  finger.begin(57600);

  if (!finger.verifyPassword()) {
    Serial.println(F("Did not find fingerprint sensor, retrying"));
    syncScreen(F("SENSOR NOT FOUND"), F("Check sensor wiring"), F("Retrying..."));
    while (!finger.verifyPassword()) delay(2000);
    showWaitingStatus();
  }
  Serial.println(F("Found fingerprint sensor!"));

  Serial.println(F("Reading sensor parameters"));
  // A failed read would leave the library assuming only 64 slots.
  while (finger.getParameters() != FINGERPRINT_OK || !finger.capacity) {
    syncScreen(F("SENSOR NOT READY"), F("Reading its settings"), F("Retrying..."));
    delay(1000);
  }
  showWaitingStatus();
  Serial.print(F("Status: 0x")); Serial.println(finger.status_reg, HEX);
  Serial.print(F("Sys ID: 0x")); Serial.println(finger.system_id, HEX);
  Serial.print(F("Capacity: ")); Serial.println(finger.capacity);
  Serial.print(F("Security level: ")); Serial.println(finger.security_level);
  Serial.print(F("Device address: ")); Serial.println(finger.device_addr, HEX);
  Serial.print(F("Packet len: ")); Serial.println(finger.packet_len);
  Serial.print(F("Baud rate: ")); Serial.println(finger.baud_rate);
}
char menu ='1';
char reuse_menu ='2'; // Enrolls under a number freed by deleting one person.
char enter = 'D';
int finger_ID=0;
char delete_data_base ='#';
char cancel = 'B';
char select = 'A';

bool readESP32Line(String &response, unsigned long timeoutMs)
{
  response = "";
  unsigned long startTime = millis();

  while (millis() - startTime < timeoutMs)
  {
    while (Serial2.available() > 0)
    {
      char c = (char)Serial2.read();

      if (c == '\n')
      {
        response.trim();
        if (handleSyncLine(response)) { response = ""; startTime = millis(); continue; }
        return true;
      }

      if (c != '\r')
      {
        response += c;
      }

      if (response.length() >= 120) { response = ""; return false; }
    }

    delay(2);
  }

  response.trim();
  return false;
}

bool waitForESP32Response(const char *expected, unsigned long timeoutMs)
{
  String response;

  if (!readESP32Line(response, timeoutMs))
  {
    Serial.println(F("ERROR: No response from ESP32."));
    return false;
  }

  Serial.print(F("ESP32 response: ["));
  Serial.print(response);
  Serial.println(F("]"));

  return response.equals(expected);
}

void loop() {
  serviceSyncScreenTimeout();
  serviceSetupScreen();
  showWifiNetwork();
  getFingerprintID();
  serviceSyncScreenTimeout();
  serviceSetupScreen();
  char key = customKeypad.getKey();
  if (closePendingSyncScreen(key)) {
    // Continue normal clocking; background delivery remains available.
  } else if (guidedSetupActive()) {
    guidedSetupKey(key);
  } else if (initialSyncWaiting&&(key==menu||key==reuse_menu||key==delete_data_base)) {
    syncScreen(F("NOT IN A SYSTEM YET"),F("Wait for setup to"),F("finish"));
    delay(1500);showWaitingStatus();
  } else if (key == delete_data_base) {
    syncSuccessScreen=false;
    registration_menu();
    if (password() == default_password) adminMenu();
    else { WRONG_PASSWORD(); delay(2000); }
    showWaitingStatus();
  } else if (key == menu) {
    syncSuccessScreen=false;
    enrollmentBatch(false);
    showWaitingStatus();
  } else if (key == reuse_menu) {
    syncSuccessScreen=false;
    enrollmentBatch(true);
    showWaitingStatus();
  }
  delay(50);
}

// Returns -1 when cancelled with * or left idle. Typed digits are never logged.
long password(void)
{
 long finger_ID=0;
 int position_cursor = 120;
 char customKey_1='t';
    unsigned long lastKey=millis();
    while(customKey_1!= enter)
    {
      customKey_1 = customKeypad.getKey();
      // An abandoned screen would stop this terminal from syncing.
      if(customKey_1)lastKey=millis();
      else if(millis()-lastKey>MENU_TIMEOUT_MS)return -1;
      if(customKey_1=='*')return -1;
      if(customKey_1>='0'&&customKey_1<='9'&&finger_ID<100000L)
      {
   tft.setCursor(position_cursor,170); 
   tft.setTextSize(3);
   tft.setTextColor(WHITE);
   tft.println(F("*"));
   finger_ID = (finger_ID*10)+ (customKey_1 - '0');
        position_cursor+=20;
      } 
}
 return finger_ID;
}
  
void beep_init(void)
{
  //set buzzer as high to ring
  pinMode(buzzer, OUTPUT);
}
  
void beep_succesfull(void)
{
  //beep once if succesfull
  digitalWrite(buzzer, HIGH); // turn the LED on (HIGH is the voltage level)   
  delay(100); // wait for a second // wait for a second
  digitalWrite(buzzer, LOW); // turn the LED off by making the voltage LOW
} 

void beep_failed(void)
{
  //beep thrice if not succefull
  digitalWrite(buzzer, HIGH); // turn the LED on (HIGH is the voltage level)   
  delay(100); // wait for a second // wait for a second
  digitalWrite(buzzer, LOW); // turn the LED off by making the voltage LOW
  delay(100); 
  //beep once if succesfull
  digitalWrite(buzzer, HIGH); // turn the LED on (HIGH is the voltage level)   
  delay(100); // wait for a second // wait for a second
  digitalWrite(buzzer, LOW); // turn the LED off by making the voltage LOW
  delay(100); 
  
  //beep once if succesfull
  digitalWrite(buzzer, HIGH); // turn the LED on (HIGH is the voltage level)   
  delay(100); // wait for a second // wait for a second
  digitalWrite(buzzer, LOW); // turn the LED off by making the voltage LOW
  delay(100); 
}
void showWelcomeScreen(){
  tft.fillScreen(BLACK);
  tft.setTextSize(3);
  tft.setCursor(40,100);
  tft.setTextColor(ORANGE);
  tft.println(F("W E L C O M E"));  
}
void showWifiNetwork(){
   if(!headerDirty)return;
   headerDirty=false;
   tft.fillRect(0, 0, 320,25, BLACK);
   tft.setCursor(60,12);
   tft.setTextSize(1);
   tft.setTextColor(ORANGE);
   tft.println(wifiStrength);
   tft.setCursor(2,12);tft.print(deviceID);
   tft.setCursor(2,2);tft.print(F("v" UI_VERSION));
   tft.setCursor(60,2);
   if(espVersion.length()&&espVersion!=UI_VERSION)tft.println(F("Boards differ: upload both"));
   else if(syncHeld)tft.println(F("Changes not sent yet"));
   else if(checkID){tft.print(F("ID "));tft.print(checkID);tft.println(F(" needs checking (# menu)"));}
   showSystemTerminals();
}
// Far right of the Wi-Fi line: how many terminals of the system are in reach, this
// one included, out of how many it knows of, and their labels, e.g. "5/6: A C D E G B?"
// ('?': not heard just now). Labels that do not fit become "+".
void showSystemTerminals(){
   if(!systemCount)return;
   const int right=318,charWidth=6; // Text size 1.
   int room=(right-(60+int(wifiStrength.length())*charWidth))/charWidth-1;
   String shown=String(systemCount);
   if(systemTotal>systemCount){shown+='/';shown+=systemTotal;}
   shown+=':';
   int at=0;
   while(at<(int)systemLabels.length()){
     int end=systemLabels.indexOf(' ',at);if(end<0)end=systemLabels.length();
     bool last=end>=(int)systemLabels.length();
     String next=shown+' '+systemLabels.substring(at,end);
     if((int)next.length()+(last?0:2)>room){shown+=F(" +");break;}
     shown=next;at=end+1;
   }
   tft.setTextSize(1);tft.setTextColor(WHITE);
   tft.setCursor(right-int(shown.length())*charWidth,12);tft.print(shown);
}
void showWaitingStatus(){
   if(guidedSetupActive()){showSetupScreen();return;}
   syncPendingScreen=false;syncSuccessScreen=false;headerDirty=true;
   tft.fillScreen(WHITE); 
   tft.setCursor(60,40);
   tft.setTextSize(2);
   tft.setTextColor(PURPLE);
   tft.println(F("CLOCKING DEVICE"));
   tft.setCursor(60,50);
   tft.println(F("_______________"));
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.setCursor(70,85);tft.println(F("PLACE YOUR"));
   tft.setCursor(106,113);tft.println(F("FINGER"));
   tft.setCursor(34,141);tft.println(F("ON THE SCANNER"));
}

void registration_menu(void)
{
  
   tft.fillScreen(PURPLE); 
   tft.setCursor(60,20);
   tft.setTextSize(2);
   tft.setTextColor(WHITE);
   tft.println(F("ENTER PASSWORD"));
   tft.setCursor(60,28);
   tft.println(F("______________"));
   tft.setCursor(120,180); 
   tft.setTextSize(3);
   tft.setTextColor(WHITE);
   tft.println(F("____"));
  
 }

void scan_1(void)
{
  
   tft.fillScreen(ORANGE); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.setCursor(70,60);tft.println(F("PLACE YOUR"));
   tft.setCursor(106,90);tft.println(F("FINGER"));
   tft.setCursor(34,120);tft.println(F("ON THE SCANNER"));
   tft.setTextSize(2);tft.setCursor(90,210);
   tft.println(F("*: Cancel"));
  
 }
 void delete_data(void)
{ 
   tft.fillScreen(ORANGE); 
    tft.setCursor(110,60); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("DELETE"));
   tft.setCursor(80,130); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("A= DELETE"));
   tft.setCursor(80,180); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("B= CANCEL"));
  
 }
void image_taken(void)
{
   tft.fillScreen(ORANGE); 
    tft.setCursor(50,80); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("IMAGE TAKEN"));
   tft.setCursor(40,130); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("REMOVE FINGER"));
   tft.setTextSize(2);tft.setCursor(90,210);
   tft.println(F("*: Cancel"));

  }

  
void scan_2(void)
{
  
   tft.fillScreen(ORANGE); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.setCursor(70,40);tft.println(F("PLACE SAME"));
   tft.setCursor(106,70);tft.println(F("FINGER"));
   tft.setCursor(34,100);tft.println(F("ON THE SCANNER"));
   tft.setCursor(108,140);tft.println(F("AGAIN"));
   tft.setTextSize(2);tft.setCursor(90,220);
   tft.println(F("*: Cancel"));
  
 }

 void succesfull(int ID)
 {
   tft.fillScreen(ORANGE); 
    tft.setTextColor(BLACK);
   tft.setTextSize(2);
   tft.setCursor(50,40);
   tft.println(F("FINGERPRINT STORED"));
   tft.setTextSize(5);
   tft.setCursor(60,100);
   tft.print(F("ID: "));
   if(ID>0)tft.println(ID);else tft.println(F("--"));
   tft.setTextSize(2);
   tft.setCursor(90,170);
   if(deviceID.length()){tft.print(F("Device "));tft.println(deviceID);}
   tft.setCursor(30,215);
   tft.println(F("Press any key to go on"));

 }


 void unsuccesfull(void)
{
  // This function is used AFTER a fingerprint has already matched.
  // Therefore a POST/server failure must NOT be displayed as
  // "fingerprint images did not match".
  tft.fillScreen(ORANGE);

  tft.setCursor(80, 60);
  tft.setTextSize(2);
  tft.setTextColor(BLACK);
  tft.println(F("CLOCKING"));

  tft.setCursor(70, 105);
  tft.setTextSize(2);
  tft.setTextColor(BLACK);
  tft.println(F("UNSUCCESSFUL"));

  tft.setCursor(70, 155);
  tft.setTextSize(2);
  tft.setTextColor(BLACK);
  tft.println(F("SERVER ERROR"));

  tft.setCursor(90, 200);
  tft.setTextSize(1);
  tft.setTextColor(BLACK);
  tft.println(F("PLEASE TRY AGAIN"));
}

 void fingerprint_matched(void)
 {
   tft.fillScreen(ORANGE); 
    tft.setCursor(30,60); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("SCAN SUCCESSFUL"));
   tft.setCursor(100,120); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("WELCOME"));
  }
  
 void tft_clocking_menu(void)//fingerprin_not_matched
 { 
  //beep_succesfull(); transferred to image converted function
   tft.fillScreen(ORANGE); 
    tft.setCursor(30,12); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("SCAN SUCCESSFUL"));
   
    tft.setCursor(40,60); 
   tft.setTextSize(3);
   tft.setTextColor(PURPLE);
   tft.println(F("SELECT OPTION:"));
   
   tft.setCursor(50,110); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("A = CLOCK IN"));
   
   tft.setCursor(50,150); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("B = CLOCK OUT"));
   
   tft.setCursor(50,190); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("* = CANCEL"));
  }

   void fingerprin_not_matched(void)
{
  // This screen is ONLY used when finger.fingerSearch()
  // returns FINGERPRINT_NOTFOUND.
  beep_failed();

  tft.fillScreen(ORANGE);

  tft.setCursor(90, 60);
  tft.setTextSize(3);
  tft.setTextColor(BLACK);
  tft.println(F("ERROR!"));

  tft.setCursor(80, 120);
  tft.setTextSize(2);
  tft.setTextColor(BLACK);
  tft.println(F("FINGERPRINT"));

  tft.setCursor(90, 160);
  tft.setTextSize(2);
  tft.setTextColor(BLACK);
  tft.println(F("NOT FOUND"));

  tft.setCursor(90, 200);
  tft.setTextSize(2);
  tft.setTextColor(BLACK);
  tft.println(F("TRY AGAIN"));
}

 void ENROLL_FAILED(void)
 {
   tft.fillScreen(ORANGE); 
    tft.setCursor(120,60); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("ERROR!"));
   tft.setCursor(50,120); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("ENROLL FAILED"));
   tft.setCursor(80,170); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("TRY AGAIN"));
  }


 void WRONG_PASSWORD(void)
 {
   tft.fillScreen(ORANGE); 
    tft.setCursor(120,60); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("ERROR!"));
   tft.setCursor(50,120); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("WRONG PASSWORD"));
   tft.setCursor(80,170); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("TRY AGAIN"));
  }

void clock_in(void)
{
   tft.fillScreen(ORANGE); 
    tft.setCursor(100,60); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("CLOCK-IN"));
   tft.setCursor(80,100);  
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("SUCCESSFUL"));
   tft.setCursor(100,180); 
   tft.setTextSize(3);
   tft.setTextColor(DARKCYAN);
   tft.println(F("WELCOME"));
  
}


void clock_OUT(void)
{
 
   tft.fillScreen(ORANGE); 
    tft.setCursor(100,60); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("CLOCK-OUT"));
   tft.setCursor(80,100);  
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("SUCCESSFUL"));
   tft.setCursor(80,180); 
   tft.setTextSize(3);
   tft.setTextColor(DARKCYAN);
   tft.println(F("THANK YOU"));
}

  

void database_deleted(void)
{
 
   tft.fillScreen(ORANGE); 
    tft.setCursor(20,60); 
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("DATABASE DELETED"));
   tft.setCursor(60,100);  
   tft.setTextSize(3);
   tft.setTextColor(BLACK);
   tft.println(F("SUCCESSFULLY"));
   tft.setCursor(80,180); 
   tft.setTextSize(3);
   tft.setTextColor(DARKCYAN);
   tft.println(F("THANK YOU"));
}

unsigned long scanStarted=0;
bool cancelEnrollmentRequested(){
  if(customKeypad.getKey()!='*'&&millis()-scanStarted<MENU_TIMEOUT_MS)return false;
  enrollmentCancelled=true;
  return true;
}

  uint8_t getFingerprintEnroll() {
  enrollmentCancelled=false;
  enrollmentDuplicate=false;
  scanStarted=millis();

  int p = -1;
  Serial.print(F("Waiting for valid finger to enroll as #")); Serial.println(id);
  while (p != FINGERPRINT_OK) {
    if(cancelEnrollmentRequested())return FINGERPRINT_NOFINGER;
    p = finger.getImage();
    switch (p) {
    case FINGERPRINT_OK:
    image_taken();
      Serial.println(F("Image taken"));
      break;
    case FINGERPRINT_NOFINGER:
      break;
    case FINGERPRINT_PACKETRECIEVEERR:
      Serial.println(F("Communication error"));
      break;
    case FINGERPRINT_IMAGEFAIL:
      Serial.println(F("Imaging error"));
      break;
    default:
      Serial.println(F("Unknown error"));
      break;
    }
  }

  // OK success!

  p = finger.image2Tz(1);
  switch (p) {
    case FINGERPRINT_OK:
      Serial.println(F("Image converted"));
      break;
    case FINGERPRINT_IMAGEMESS:
      Serial.println(F("Image too messy"));
      return p;
    case FINGERPRINT_PACKETRECIEVEERR:
      Serial.println(F("Communication error"));
      return p;
    case FINGERPRINT_FEATUREFAIL:
      Serial.println(F("Could not find fingerprint features"));
      return p;
    case FINGERPRINT_INVALIDIMAGE:
      Serial.println(F("Could not find fingerprint features"));
      return p;
    default:
      Serial.println(F("Unknown error"));
      return p;
  }

  if (finger.fingerSearch(1) == FINGERPRINT_OK) {
    Serial.println(F("This finger is already enrolled"));
    enrollmentDuplicate = true;
    return FINGERPRINT_ENROLLMISMATCH;
  }

  Serial.println(F("Remove finger"));
  unsigned long removeStarted=millis();
  while(millis()-removeStarted<2000UL){
    if(cancelEnrollmentRequested())return FINGERPRINT_NOFINGER;
    delay(10);
  }
  p = 0;
  while (p != FINGERPRINT_NOFINGER) {
    if(cancelEnrollmentRequested())return FINGERPRINT_NOFINGER;
    p = finger.getImage();
  }
  scan_2();
  scanStarted=millis();
  Serial.print(F("ID ")); Serial.println(id);
  p = -1;
  Serial.println(F("Place same finger again"));
  while (p != FINGERPRINT_OK) {
    if(cancelEnrollmentRequested())return FINGERPRINT_NOFINGER;
    p = finger.getImage();
    switch (p) {
    case FINGERPRINT_OK:
    //place code for succesfull here
   
    Serial.println(F("Image taken"));
      break;
    case FINGERPRINT_NOFINGER:
      Serial.print(F("."));
      break;
    case FINGERPRINT_PACKETRECIEVEERR:
      Serial.println(F("Communication error"));
      break;
    case FINGERPRINT_IMAGEFAIL:
      Serial.println(F("Imaging error"));
      break;
    default:
      Serial.println(F("Unknown error"));
      break;
    }
  }

  // OK success!

  p = finger.image2Tz(2);
  switch (p) {
    case FINGERPRINT_OK:
      Serial.println(F("Image converted"));
      break;
    case FINGERPRINT_IMAGEMESS:
      Serial.println(F("Image too messy"));
   
      return p;
    case FINGERPRINT_PACKETRECIEVEERR:
      Serial.println(F("Communication error"));
  
      return p;
    case FINGERPRINT_FEATUREFAIL:
      Serial.println(F("Could not find fingerprint features"));
      return p;
    case FINGERPRINT_INVALIDIMAGE:
      Serial.println(F("Could not find fingerprint features"));
      return p;
    default:
      Serial.println(F("Unknown error"));
      return p;
  }

  // OK converted!
  Serial.print(F("Creating model for #")); Serial.println(id);

  p = finger.createModel();
  if (p == FINGERPRINT_OK) {
    Serial.println(F("Prints matched!"));
    

  } else if (p == FINGERPRINT_PACKETRECIEVEERR) {
    Serial.println(F("Communication error"));
    return p;
  } else if (p == FINGERPRINT_ENROLLMISMATCH) {
    Serial.println(F("ENROLL FAILED"));
    return p; // The caller offers one more try.
  } else {
    Serial.println(F("Unknown error"));
    return p;
  ENROLL_FAILED();
  }

  Serial.print(F("ID ")); Serial.println(id);
  if(cancelEnrollmentRequested())return FINGERPRINT_NOFINGER;
  p = finger.storeModel(id);
  if (p == FINGERPRINT_OK) {
    Serial.println(F("Stored!"));
  } else if (p == FINGERPRINT_PACKETRECIEVEERR) {
    Serial.println(F("Communication error"));
    return p;
  } else if (p == FINGERPRINT_BADLOCATION) {
    Serial.println(F("Could not store in that location"));
    return p;
  } else if (p == FINGERPRINT_FLASHERR) {
    Serial.println(F("Error writing to flash"));
    return p;
  } else {
    Serial.println(F("Unknown error"));
    return p;
  }

  return FINGERPRINT_OK;
}


// Signal readings change constantly; show only what a user needs to know.
String describeWifi(const String &raw) {
  int mark = raw.indexOf(F(" WSS = "));
  if (mark < 0) return raw;
  static bool weak = false;
  int signal = raw.substring(mark + 7).toInt();
  if (signal <= -82) weak = true;
  else if (signal >= -76) weak = false;
  String text = raw.substring(0, mark);
  if (weak) text += F(" (weak signal)");
  return text;
}

uint8_t getFingerprintID() {
  uint8_t p = finger.getImage();

  switch (p) {
    case FINGERPRINT_OK:
      Serial.println(F("Image taken"));
      break;

    case FINGERPRINT_NOFINGER: {
      // No debug print here: this path repeats continuously and 9600 baud
      // output would slow every sync window.

      // Request current WiFi status from ESP32.
      Serial2.println(F("UI_CAPS INITIAL_SYNC"));
      Serial2.println(F("UI_CAPS GUIDED_SETUP"));
      Serial2.println(F("NoFinger"));

      String wifiResponse;

      if (!readESP32Line(wifiResponse, 2000)) {
        wifiResponse = F("WiFi status unavailable");
      }
      wifiResponse = describeWifi(wifiResponse);
      if (wifiResponse != wifiStrength) {
        wifiStrength = wifiResponse;
        headerDirty = true;
        Serial.print(F("WiFi status: "));
        Serial.println(wifiStrength);
      }

      return p;
    }

    case FINGERPRINT_PACKETRECIEVEERR:
      Serial.println(F("Communication error"));
      return p;

    case FINGERPRINT_IMAGEFAIL:
      Serial.println(F("Imaging error"));
      return p;

    default:
      Serial.println(F("Unknown error"));
      return p;
  }

  // ----------------------------------------------------------
  // CONVERT IMAGE
  // ----------------------------------------------------------

  p = finger.image2Tz();

  switch (p) {
    case FINGERPRINT_OK:
      Serial.println(F("Image converted"));
      break;

    case FINGERPRINT_IMAGEMESS:
      Serial.println(F("Image too messy"));
      return p;

    case FINGERPRINT_PACKETRECIEVEERR:
      Serial.println(F("Communication error"));
      return p;

    case FINGERPRINT_FEATUREFAIL:
      Serial.println(F("Could not find fingerprint features"));
      return p;

    case FINGERPRINT_INVALIDIMAGE:
      Serial.println(F("Could not find fingerprint features"));
      return p;

    default:
      Serial.println(F("Unknown error"));
      return p;
  }

  // ----------------------------------------------------------
  // SEARCH FINGERPRINT
  // ----------------------------------------------------------

  p = finger.fingerSearch();

  if (p == FINGERPRINT_OK) {

    beep_succesfull();

    Serial.print(F("Found ID #"));
    Serial.print(finger.fingerID);
    Serial.print(F(" with confidence of "));
    Serial.println(finger.confidence);

    // Whose finger this is, shown before anything else happens.
    bool known = peekSlot(finger.fingerID);
    if (known && whoState == 11) { // A replaced sensor is still being rebuilt.
      syncScreen(F("SENSOR CHANGED"), F("Not recorded."), F("Try again soon"));
      delay(3000);
      showWaitingStatus();
      return finger.fingerID;
    }
    if (known && whoState == 8) { // Either number could be the wrong one.
      syncScreen(F("TWO IDS, ONE FINGER"), F("Not recorded."), F("To fix: # menu,"));
      tft.setCursor(8, 58); tft.print(F("ID ")); tft.print(whoID); tft.print(F(" and ID ")); tft.print(whoOther);
      line3(initialSyncWaiting ? F("B: Check a finger") : F("C: Check / fix finger"));
      delay(3000);
      showWaitingStatus();
      return finger.fingerID;
    }
    if (known && !whoID) {
      syncScreen(F("NO ID NUMBER YET"), F("Not recorded."), F("To give one: # menu,"));
      subtitle(F("Sensor slot: "), finger.fingerID);
      line3(initialSyncWaiting ? F("B: Check a finger") : F("C: Check / fix finger"));
      delay(3000);
      showWaitingStatus();
      return finger.fingerID;
    }
    if (initialSyncWaiting && !ownClocking) { // Nothing may clock until set up.
      syncScreen(F("SETUP NOT FINISHED"), F("Clocking is not"), F("available yet"));
      if (known) subtitle(F("ID number: "), whoID);
      delay(3000);
      showWaitingStatus();
      return finger.fingerID;
    }

    // Tell ESP32 that a valid fingerprint was found.
    // The ESP32 will now wait for A, B, or G.
    Serial2.println(F("Finger"));
    Serial.println(F("Sent Finger to ESP32"));

    // IMPORTANT:
    // Do not wait for a READY response here.
    // Waiting for READY previously allowed the Mega to return to
    // the main loop and send a new "NoFinger" message while the
    // ESP32 was already waiting for the clock mode.
    tft_clocking_menu();
    if (known) { tft.setTextSize(2); tft.setTextColor(BLACK); tft.setCursor(90, 39); tft.print(F("ID: ")); tft.print(whoID); }
    unsigned long choiceStarted = millis();

    while (true)
    {
      char cincout = customKeypad.getKey();
      if (millis() - choiceStarted > 12000) cincout = '*';

      if (!cincout)
      {
        continue;
      }

      Serial.print(F("Key selected: "));
      Serial.println(cincout);

      // ------------------------------------------------------
      // CLOCK IN / CLOCK OUT
      // ------------------------------------------------------

      if (cincout == 'A' || cincout == 'B')
      {
        // Anything still queued belongs to an earlier request.
        String stale;
        while (Serial2.available()) readESP32Line(stale, 5);
        lastPerson = 0;

        // Send clock mode first.
        Serial2.println(cincout);

        // Then send fingerprint ID as a separate line.
        Serial2.println(finger.fingerID);

        Serial.print(F("Sent clock mode: "));
        Serial.println(cincout);

        Serial.print(F("Sent fingerprint ID: "));
        Serial.println(finger.fingerID);

        // Only a clock result counts; other lines are skipped.
        String serverResponse;
        bool answered = false;
        unsigned long waitStarted = millis();
        while (!answered && millis() - waitStarted < 40000UL) {
          if (!readESP32Line(serverResponse, 40000UL - (millis() - waitStarted))) break;
          answered = serverResponse.equals("POST_OK") || serverResponse.equals("POST_FAIL") ||
                     serverResponse.equals("NOT_REGISTERED") || serverResponse.equals("CHECK_ID") ||
                     serverResponse.startsWith("ERROR_");
        }
        Serial.print(F("ESP32 result: "));
        if (answered) Serial.println(serverResponse); else Serial.println(F("none"));

        if (answered && serverResponse.equals("POST_OK")) {
          if (cincout == 'A') clock_in(); else clock_OUT();
          if (lastPerson) {
            tft.setTextSize(3); tft.setTextColor(BLACK); tft.setCursor(80, 140);
            tft.print(F("ID: ")); tft.print(lastPerson);
          }
        } else if (answered && serverResponse.equals("NOT_REGISTERED")) {
          syncScreen(F("NO ID NUMBER"), F("This print is not"), F("in the system"));
          delay(2000);
        } else if (answered && serverResponse.equals("CHECK_ID")) {
          syncScreen(F("ID NEEDS CHECKING"), F("Not recorded."), F("Admin: # menu, Fix ID"));
          tft.setCursor(8, 58); tft.print(F("ID number: ")); tft.print(lastPerson);
          delay(3000);
        } else {
          Serial.println(F("CLOCKING FAILED after a successful fingerprint match"));
          unsuccesfull();
        }
        delay(2000);

        showWaitingStatus();
        return finger.fingerID;
      }

      // ------------------------------------------------------
      // CANCEL
      // ------------------------------------------------------

      if (cincout == '*')
      {
        Serial2.println(F("G"));
        Serial.println(F("Clocking cancelled."));

        String cancelResponse;
        readESP32Line(cancelResponse, 2000);

        showWaitingStatus();
        delay(500);
        return finger.fingerID;
      }
    }
  }

  if (p == FINGERPRINT_PACKETRECIEVEERR) {
    Serial.println(F("Communication error"));
    return p;
  }

  if (p == FINGERPRINT_NOTFOUND) {
    Serial.println(F("Did not find a match"));
    fingerprin_not_matched();
    delay(2000);
    showWaitingStatus();
    return p;
  }

  Serial.println(F("Unknown error"));
  return p;
}
