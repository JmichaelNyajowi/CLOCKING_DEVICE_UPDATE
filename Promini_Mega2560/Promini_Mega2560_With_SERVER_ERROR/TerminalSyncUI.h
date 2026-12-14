#pragma once
// Idle menus return home, because no syncing happens while one is open.
const unsigned long MENU_TIMEOUT_MS=30000UL;
char menuKey(){ // Returns 0 after the idle timeout.
  unsigned long started=millis();
  while(millis()-started<MENU_TIMEOUT_MS){char k=customKeypad.getKey();if(k)return k;}
  return 0;
}
// A key out of those wanted. Returns 0 for * or the idle timeout.
char choose(const char *wanted){
  while(true){char k=menuKey();if(!k||k=='*')return 0;if(strchr(wanted,k))return k;}
}
bool askKey(char yes){const char wanted[]={yes,0};return choose(wanted)==yes;}
bool localSyncRequestActive=false;
// Set while this terminal is not a member of a system.
bool initialSyncWaiting=false;
// Guided setup state reported by the ESP32.
String setupCode="";
bool setupVisible=false;
unsigned long setupHiddenAt=0;
bool guidedSetupActive(){return initialSyncWaiting&&setupCode.length();}
// Prints of this unit that the system does not hold, the ID needing an
// administrator, and whether own prints may clock before joining.
uint16_t ownCount=0,checkID=0;
// Terminals of the system in reach, this one included, how many it knows of, and their
// labels ("A B* J C?"; '*': its records differ from this one's just now; '?': a known
// member not heard just now). Shown at the right of the header.
uint8_t systemCount=0,systemTotal=0;
String systemLabels="";
bool ownClocking=false;
bool unmappedNotice=false;
// Answers to keypad requests.
bool idUsed=false;
long whoSlot=0,whoID=0,whoOther=0,alsoID=0,nextID=0,resetRisk=0;
// The result of sending an enrollment batch: did every terminal take it, and numbers
// that had to change (another terminal gave the same one at the same moment).
bool sentAll=false;
long movedFrom[4],movedTo[4];byte movedCount=0;
// Numbers freed by deleting one person, as listed by the ESP32.
uint16_t freeList[12];uint8_t freeCount=0;
// The slots holding the finger being checked, and their IDs.
long copySlot[4],copyID[4];byte copyCount=0;
bool aloneSeen=false;
int whoState=0;
bool syncPendingScreen=false,syncPendingDismissed=false;
bool syncSuccessScreen=false;
unsigned long syncPendingStarted=0;
// A popup that closed by itself stays away for a while, unless the news changes.
uint8_t pendingKind=0;
unsigned long pendingHiddenAt=0;
// The ESP32 refused a request and the reason is on screen.
bool requestRefused=false;
unsigned long syncSuccessStarted=0;
// UART chunks are 24 bytes (48 hex characters), fitting the AVR 64-byte UART
// buffer. Each chunk is acknowledged before the next one is sent.
uint8_t syncPacket[256];
// UpChar streams without flow control. Capture it at sensor speed before
// returning to the slower, acknowledged inter-board link.
uint8_t exportedTemplate[4096];
uint16_t exportedLength=0,exportedPosition=0;
bool exportAckPending=false;
bool uiReadLine(String &line,unsigned long timeout=5000){
  line="";unsigned long start=millis();
  while(millis()-start<timeout){
    while(Serial2.available()){
      char c=Serial2.read();if(c=='\r')continue;if(c=='\n')return true;
      if(line.length()>=120)return false;line+=c;
    }
  }return false;
}
int uiNibble(char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1;}
bool uiUnhex(const String &s,uint8_t *out,uint16_t n){if(s.length()!=2U*n)return false;for(uint16_t i=0;i<n;++i){int a=uiNibble(s[2*i]),b=uiNibble(s[2*i+1]);if(a<0||b<0)return false;out[i]=(a<<4)|b;}return true;}
void uiPrintHex(const uint8_t *data,uint16_t n){const char *digits="0123456789abcdef";for(uint16_t i=0;i<n;++i){Serial2.write(digits[data[i]>>4]);Serial2.write(digits[data[i]&15]);}}
bool sensorReadByte(uint8_t &out,unsigned long start){while(!Serial1.available())if(millis()-start>2000)return false;out=Serial1.read();return true;}
void sensorWritePacket(uint8_t type,const uint8_t *data,uint16_t n){
  uint16_t len=n+2,sum=type+(len>>8)+(len&255);
  const uint8_t start[]={0xef,1,0xff,0xff,0xff,0xff,type,uint8_t(len>>8),uint8_t(len)};
  Serial1.write(start,9);Serial1.write(data,n);
  for(uint16_t i=0;i<n;++i)sum+=data[i];
  Serial1.write(uint8_t(sum>>8));Serial1.write(uint8_t(sum));Serial1.flush();
}
bool sensorReadPacket(uint8_t &type,uint16_t &n){
  uint8_t h[9],previous=0,current;unsigned long start=millis();
  do{if(!sensorReadByte(current,start))return false;if(previous==0xef&&current==1)break;previous=current;}while(true);
  h[0]=0xef;h[1]=1;
  for(uint8_t i=2;i<9;++i)if(!sensorReadByte(h[i],start))return false;
  if(h[2]!=255||h[3]!=255||h[4]!=255||h[5]!=255)return false;
  uint16_t len=(uint16_t(h[7])<<8)|h[8];if(len<2||len>258)return false;
  type=h[6];n=len-2;uint16_t sum=type+h[7]+h[8];
  for(uint16_t i=0;i<n;++i){if(!sensorReadByte(syncPacket[i],start))return false;sum+=syncPacket[i];}
  uint8_t hi,lo;if(!sensorReadByte(hi,start)||!sensorReadByte(lo,start))return false;
  return sum==((uint16_t(hi)<<8)|lo);
}
void syncScreen(const __FlashStringHelper *title,const __FlashStringHelper *a,const __FlashStringHelper *b){
  syncPendingScreen=false;syncSuccessScreen=false;headerDirty=true;
  setupVisible=false;setupHiddenAt=millis();
  tft.fillScreen(WHITE);tft.setTextColor(BLACK);tft.setTextSize(2);
  tft.setCursor(8,30);tft.println(title);tft.setCursor(8,85);tft.println(a);tft.setCursor(8,135);tft.println(b);
}
// Extra lines of the current screen.
void line3(const __FlashStringHelper *text){tft.setCursor(8,175);tft.println(text);}
void line4(const __FlashStringHelper *text){tft.setCursor(8,210);tft.println(text);}
void subtitle(const __FlashStringHelper *label,long value){tft.setCursor(8,58);tft.print(label);tft.print(value);}
bool isWord(const String &text,const char *word){return !strcmp_P(text.c_str(),word);} // word is in flash.
// Guided setup of a terminal that is not in a system yet. The screen follows
// what the ESP32 sees and asks for a key only when one is needed.
void showSetupScreen(){
  if(isWord(setupCode,PSTR("WIFI")))syncScreen(F("NOT IN A SYSTEM"),F("Connecting to Wi-Fi..."),F("Please wait"));
  else if(isWord(setupCode,PSTR("SEARCH")))syncScreen(F("NOT IN A SYSTEM"),F("Looking for other"),F("terminals..."));
  else if(setupCode.startsWith("SCAN ")){ // "SCAN <percent>": searching the other buildings.
    syncScreen(F("NOT IN A SYSTEM"),F("Searching the other"),F("buildings..."));
    tft.setCursor(8,58);tft.print(setupCode.substring(5));tft.print(F("% searched"));
    line3(F("Keep power on"));line4(F("A: Skip (1st unit only)"));
  }
  else if(isWord(setupCode,PSTR("READING")))syncScreen(F("READING THE SENSOR"),F("Nothing is changed"),F("Please wait"));
  else if(isWord(setupCode,PSTR("WIPING")))syncScreen(F("FIRST START"),F("Clearing this sensor."),F("Keep power on"));
  else if(isWord(setupCode,PSTR("COPYING")))syncScreen(F("COPYING FINGERPRINTS"),F("From the system"),F("Keep power on"));
  else if(isWord(setupCode,PSTR("WAITSRC")))syncScreen(F("COPY PAUSED"),F("Power on the other"),F("terminals"));
  else if(isWord(setupCode,PSTR("STUCK"))){
    syncScreen(F("COPY INCOMPLETE"),F("A: Try again"),F("B: Continue without"));
    line4(F("the missing prints"));
  }
  else if(isWord(setupCode,PSTR("HELD")))syncScreen(F("SYSTEM FOUND"),F("The other terminal"),F("is busy. Wait"));
  else if(isWord(setupCode,PSTR("PEERWAIT")))syncScreen(F("SYSTEM FOUND"),F("Other terminal is not"),F("ready. Check it"));
  else if(isWord(setupCode,PSTR("NONE"))){
    syncScreen(F("NO SYSTEM FOUND"),F("A: Start new system"),F("only if none exists"));
  }
  else if(isWord(setupCode,PSTR("TWOSYS")))syncScreen(F("TWO SYSTEMS FOUND"),F("Nothing joined."),F("Power one system off"));
  else if(isWord(setupCode,PSTR("LABELUSED"))){
    syncScreen(F("LABEL IN USE"),F("Another unit has it."),F("Change this label"));
    tft.setCursor(8,58);tft.print(F("Label: "));tft.print(deviceID);
  }
  else if(isWord(setupCode,PSTR("MISMATCH")))syncScreen(F("OTHER TERMINAL FOUND"),F("Sensor settings differ"),F("Cannot join it"));
  else if(isWord(setupCode,PSTR("KEY")))syncScreen(F("OTHER TERMINAL FOUND"),F("Security key differs"),F("Upload the same code"));
  else if(isWord(setupCode,PSTR("LABEL")))syncScreen(F("NO UNIT LABEL"),F("Set DEVICE_LABEL in"),F("the ESP32 sketch"));
  else if(isWord(setupCode,PSTR("OLDDATA"))){
    syncScreen(F("OLD DATA ON ESP32"),F("Upload ESP32 once with"),F("Erase All Flash"));
    line4(F("The sensor is emptied then"));
  }
  else if(isWord(setupCode,PSTR("SENSOR")))syncScreen(F("SENSOR NOT READY"),F("Check sensor wiring"),F("Retrying..."));
  else syncScreen(F("STORAGE FAULT"),F("Setup cannot continue"),F("Contact support"));
  setupVisible=true;
}
// Redraws after a change of state, or after another message has had time to be read.
void serviceSetupScreen(){
  static String shown="";
  if(!guidedSetupActive()){shown="";return;}
  if(shown!=setupCode||(!setupVisible&&millis()-setupHiddenAt>=4000UL)){shown=setupCode;showSetupScreen();}
}
void showSyncSuccess(bool sent){
  syncScreen(sent?F("UPDATES SENT"):F("UPDATED SUCCESSFULLY"),sent?F("Known terminals agree"):F("Fingerprint verified"),F("Returning home..."));
  syncSuccessStarted=millis();syncSuccessScreen=true;
}
void serviceSyncScreenTimeout(){
  if(syncSuccessScreen&&millis()-syncSuccessStarted>=3000UL){
    syncSuccessScreen=false;showWaitingStatus();
  }
  // Delivery carries on in the background; do not hold the screen for it.
  if(syncPendingScreen&&millis()-syncPendingStarted>=8000UL){
    syncPendingScreen=false;pendingHiddenAt=millis()|1;showWaitingStatus();
  }
}
// kind: 0 nobody to send to, 1 some terminals pending, 2 a terminal not ready.
void showPendingSyncScreen(uint8_t kind){
  if(syncPendingDismissed)return;
  if(pendingHiddenAt&&kind==pendingKind&&millis()-pendingHiddenAt<120000UL)return;
  if(!syncPendingScreen||kind!=pendingKind)syncPendingStarted=millis();
  pendingKind=kind;pendingHiddenAt=0;
  unsigned long started=syncPendingStarted;
  syncScreen(kind==0?F("UPDATES PENDING"):F("SENDING UPDATES"),
    kind==0?F("Waiting for terminals"):kind==1?F("Some terminals pending"):F("A terminal not ready"),
    F("Will retry automatically"));
  tft.fillRect(8,185,304,40,DARKCYAN);
  tft.setTextColor(WHITE);tft.setTextSize(2);tft.setCursor(34,197);
  tft.print(F("*: Cancel screen"));
  syncPendingScreen=true;syncPendingStarted=started;
}
bool closePendingSyncScreen(char key){
  if(key!='*'||!syncPendingScreen)return false;
  // Dismiss the popup only. Do not interrupt a sensor packet or cancel a
  // durable update that another terminal may already be applying.
  syncPendingDismissed=true;syncPendingScreen=false;
  showWaitingStatus();return true;
}
// The nth space-separated number of a line after its first word.
long lineNumber(const String &line,uint8_t at){
  int start=0;
  for(uint8_t i=0;i<=at;++i){start=line.indexOf(' ',start);if(start<0)return 0;++start;}
  return line.substring(start).toInt();
}
void handleNotice(const String &kind){
  Serial.print(F("Notice: "));Serial.println(kind);
    if(isWord(kind,PSTR("UNMAPPED"))){unmappedNotice=true;return;}
  if(isWord(kind,PSTR("INCOMING"))){syncPendingDismissed=false;pendingHiddenAt=0;syncScreen(F("HELLO"),F("Updates being received"),F("Installing fingerprints"));return;}
  if(isWord(kind,PSTR("UPDATED"))){showSyncSuccess(false);return;}
  if(isWord(kind,PSTR("SENT"))){showSyncSuccess(true);return;}
  if(isWord(kind,PSTR("WAITING"))){showPendingSyncScreen(0);return;}
  if(isWord(kind,PSTR("PENDING"))){showPendingSyncScreen(1);return;}
  if(isWord(kind,PSTR("BLOCKED"))){showPendingSyncScreen(2);return;}
  if(isWord(kind,PSTR("JOINED"))){
    initialSyncWaiting=false;setupCode="";
    syncScreen(F("TERMINAL READY"),F("Fingerprints copied"),F("You can clock now"));
  }
  else if(isWord(kind,PSTR("SKIPPED")))syncScreen(F("UPDATE SET ASIDE"),F("One print not applied"),F("Check ESP32 log"));
  else if(isWord(kind,PSTR("OLDFW")))syncScreen(F("OLD TERMINAL NEARBY"),F("It has old firmware"),F("Upload both boards"));
  else if(isWord(kind,PSTR("LABELTWICE")))syncScreen(F("LABEL USED TWICE"),F("Two units share it"),F("Change one label"));
  else if(isWord(kind,PSTR("SAMEFINGER")))syncScreen(F("TWO IDS, ONE FINGER"),F("# menu, then check"),F("that finger"));
  else{
    if(isWord(kind,PSTR("FULL")))syncScreen(F("STORAGE FULL"),F("No more prints fit"),F("Delete unused prints"));
    else if(isWord(kind,PSTR("ALONE"))){aloneSeen=true;syncScreen(F("NO OTHER TERMINALS"),F("None is in reach."),F("Check the network"));}
    else if(isWord(kind,PSTR("SENSOR")))syncScreen(F("SENSOR CHANGED"),F("Restoring prints"),F("Try again soon"));
    else if(isWord(kind,PSTR("NOID")))syncScreen(F("ID NOT FOUND"),F("No person has it"),F("Nothing deleted"));
    else if(isWord(kind,PSTR("USED")))syncScreen(F("ID ALREADY USED"),F("Nothing stored"),F("Check the number"));
    else if(isWord(kind,PSTR("CHECKID")))syncScreen(F("ID NEEDS CHECKING"),F("# menu, then"),F("C: Fix an ID"));
    else if(isWord(kind,PSTR("NOTMEMBER")))syncScreen(F("NOT IN A SYSTEM YET"),F("Wait for setup"),F("to finish"));
    else if(kind.startsWith("NOSYNC")){
      if(kind.length()>7){syncScreen(F("NOT IN SYNC"),F("Wait a moment, then"),F("try again. Slow unit:"));tft.setCursor(8,58);tft.print(F("Unit "));tft.print(kind.substring(7));}
      else syncScreen(F("NOT IN SYNC"),F("Wait a moment,"),F("then try again"));
    }
    else if(isWord(kind,PSTR("BATCHFULL")))syncScreen(F("BATCH IS FULL"),F("20 new people waiting"),F("Send them first"));
    else if(isWord(kind,PSTR("BUSY")))syncScreen(F("STILL DELETING"),F("Try again in a"),F("moment"));
    else if(isWord(kind,PSTR("FAULT")))syncScreen(F("STORAGE FAULT"),F("Do not erase this unit"),F("Contact support"));
    else syncScreen(F("UPDATE NOT COMPLETE"),F("Saved for retry"),F("Check ESP32 diagnostics"));
    if(localSyncRequestActive){requestRefused=true;return;}
  }
  syncSuccessStarted=millis();syncSuccessScreen=true;
}
bool handleSyncLine(const String &line){
  if(line=="@JOIN 1"||line=="@JOIN 0"){
    initialSyncWaiting=line=="@JOIN 1";if(!initialSyncWaiting)setupCode="";return true;
  }
  if(line.startsWith("@SETUP ")){setupCode=line.substring(7);return true;}
  if(line.startsWith("@ID ")){deviceID=line.substring(4);return true;}
  if(line.startsWith("@PERSON ")){lastPerson=line.substring(8).toInt();personFinal=lineNumber(line,1)!=0;return true;}
  if(line=="@HELD 1"||line=="@HELD 0"){
    bool held=line=="@HELD 1";if(held!=syncHeld){syncHeld=held;headerDirty=true;}return true;
  }
  if(line.startsWith("@INFO ")){
    uint16_t own=lineNumber(line,0),check=lineNumber(line,1);ownClocking=lineNumber(line,2)!=0;
    if(own!=ownCount||check!=checkID){ownCount=own;checkID=check;headerDirty=true;}
    return true;
  }
  if(line.startsWith("@PEERS ")){
    // "@PEERS <in reach> <known> <labels...>"
    uint8_t count=lineNumber(line,0),total=lineNumber(line,1);
    int at=line.indexOf(' ',7);if(at>=0)at=line.indexOf(' ',at+1);
    String labels=at<0?String(""):line.substring(at+1);
    if(count!=systemCount||total!=systemTotal||labels!=systemLabels){systemCount=count;systemTotal=total;systemLabels=labels;headerDirty=true;}
    return true;
  }
  if(line.startsWith("@VER ")){if(espVersion!=line.substring(5)){espVersion=line.substring(5);headerDirty=true;}return true;}
  if(line.startsWith("@COPY ")){if(copyCount<4){copySlot[copyCount]=lineNumber(line,0);copyID[copyCount]=lineNumber(line,1);++copyCount;}return true;}
  if(line.startsWith("@ALSO ")){alsoID=lineNumber(line,0);return true;}
  if(line.startsWith("@FREE ")){
    nextID=lineNumber(line,0);long n=lineNumber(line,1);freeCount=n<0?0:n>12?12:n;
    for(uint8_t i=0;i<freeCount;++i)freeList[i]=lineNumber(line,2+i);
    return true;
  }
  if(line.startsWith("@SENT ")){sentAll=lineNumber(line,0)!=0;return true;}
  if(line.startsWith("@MOVED ")){if(movedCount<4){movedFrom[movedCount]=lineNumber(line,0);movedTo[movedCount]=lineNumber(line,1);++movedCount;}return true;}
  if(line.startsWith("@RESET ")){resetRisk=lineNumber(line,0);return true;}
  if(line.startsWith("@USED ")){idUsed=lineNumber(line,0)!=0;return true;}
  if(line.startsWith("@WHO ")){whoSlot=lineNumber(line,0);whoID=lineNumber(line,1);whoState=lineNumber(line,2);whoOther=lineNumber(line,3);return true;}
  if(line.startsWith("@NOTICE ")){handleNotice(line.substring(8));return true;}
  if(line.startsWith("@WRITE ")){
    int split=line.indexOf(' ',7);
    uint16_t n=split<0?0:line.substring(split+1).toInt();
    int type=line.substring(7,split).toInt();
    if(!n||n>256||(type!=1&&type!=2&&type!=8)){Serial2.println(F("@ERR"));return true;}
    String chunk;
    for(uint16_t pos=0;pos<n;pos+=24){
      Serial2.println(F("@NEXT"));uint16_t count=min(uint16_t(24),uint16_t(n-pos));
      if(!uiReadLine(chunk)||!chunk.startsWith("@D")||!uiUnhex(chunk.substring(2),syncPacket+pos,count)){Serial2.println(F("@ERR"));return true;}
    }
    // Each new command starts at a clean packet boundary. Do not clear data
    // packets or an upload's unread response stream.
    if(type==1)while(Serial1.available())Serial1.read();
    bool exporting=type==1&&n==2&&syncPacket[0]==0x08;
    if(type==1){exportedLength=exportedPosition=0;exportAckPending=false;}
    sensorWritePacket(type,syncPacket,n);
    if(exporting){
      uint8_t responseType;uint16_t count;
      if(!sensorReadPacket(responseType,count)||responseType!=7||count!=1){Serial2.println(F("@ERR"));return true;}
      if(syncPacket[0]){Serial2.println(F("@ERR"));return true;}
      do{
        if(!sensorReadPacket(responseType,count)||(responseType!=2&&responseType!=8)||!count||exportedLength+count>sizeof(exportedTemplate)){
          exportedLength=0;Serial2.println(F("@ERR"));return true;
        }
        memcpy(exportedTemplate+exportedLength,syncPacket,count);exportedLength+=count;
      }while(responseType!=8);
      exportAckPending=true;
    }
    Serial2.println(F("@OK"));return true;
  }
  if(line=="@READ"){
    uint8_t type;uint16_t n;
    if(exportAckPending){type=7;n=1;syncPacket[0]=0;exportAckPending=false;}
    else if(exportedPosition<exportedLength){
      n=min(uint16_t(256),uint16_t(exportedLength-exportedPosition));
      memcpy(syncPacket,exportedTemplate+exportedPosition,n);exportedPosition+=n;
      type=exportedPosition==exportedLength?8:2;
    }else if(!sensorReadPacket(type,n)){Serial2.println(F("@ERR"));return true;}
    Serial2.print(F("@PACK "));Serial2.print(type);Serial2.print(' ');Serial2.println(n);
    String ack;
    for(uint16_t pos=0;pos<n;pos+=24){
      if(!uiReadLine(ack)||ack!="@NEXT")return true;
      Serial2.print(F("@D"));uiPrintHex(syncPacket+pos,min(uint16_t(24),uint16_t(n-pos)));Serial2.println();
    }return true;
  }
  return false;
}
// Read the sensor's actual index, including holes after individual deletions.
bool localIndex(uint8_t *bits){
  memset(bits,0,128);
  if(!finger.capacity||finger.capacity>1000)return false;
  for(uint16_t page=0;page<(finger.capacity+255)/256;++page){
    uint8_t cmd[]={0x1f,uint8_t(page)};while(Serial1.available())Serial1.read();
    sensorWritePacket(1,cmd,2);uint8_t type;uint16_t n;
    if(!sensorReadPacket(type,n)||type!=7||n!=33||syncPacket[0])return false;
    memcpy(bits+page*32,syncPacket+1,32);
  }return true;
}
bool localOccupied(const uint8_t *bits,uint16_t slot){return bits[slot/8]&(1U<<(slot%8));}
// Sends a request and waits for its result, serving the sensor bridge meanwhile.
bool exchange(const String &command,unsigned long wait){
  localSyncRequestActive=true;requestRefused=false;
  Serial.print(F("Request: "));Serial.println(command);
  Serial2.println(command);String answer;
  // A previous NoFinger window can leave a Wi-Fi status line queued. Keep
  // servicing the sensor bridge until this request's explicit result arrives.
  bool ok=false;unsigned long started=millis();
  while(millis()-started<wait){
    unsigned long remaining=wait-(millis()-started);
    if(!readESP32Line(answer,remaining))break;
    if(answer=="LOCAL_OK"){ok=true;break;}
    if(answer=="LOCAL_FAIL")break;
  }
  localSyncRequestActive=false;
  return ok;
}
bool syncRequest(const String &command,unsigned long wait=15000UL){
  bool ok=exchange(command,wait);
  Serial.println(ok?F("Request confirmed"):F("Request NOT confirmed"));
  if(!ok){
    if(requestRefused){delay(2500);return false;}
    syncScreen(F("CHANGE NOT CONFIRMED"),F("Keep this terminal on"),F("Check ESP32 diagnostics"));delay(1500);return false;
  }return true;
}
// The ID of a sensor slot (whoID, 0 if none). False when the ESP32 did not answer.
bool peekSlot(long slot){return exchange("LOCAL_PEEK "+String(slot),3000UL);}
void message(const __FlashStringHelper *title,const __FlashStringHelper *a,const __FlashStringHelper *b){
  syncScreen(title,a,b);delay(2000);
}
// After an enrollment (unsent: new people saved here and not sent yet), or a deletion.
char followUp(bool enrollment,uint8_t unsent=0){
  if(enrollment){
    // Saved on this terminal only: the batch is sent with D, at the end.
    syncScreen(F("ENROLLMENT SAVED"),F("A: Enroll another"),F("D: Send updates"));
    subtitle(F("ID number: "),lastPerson);
    tft.setCursor(8,110);tft.println(F("B: 2nd finger, same ID"));
    tft.setCursor(8,175);tft.print(F("Not sent yet: "));tft.print(unsent);tft.println(F(" new"));
    line4(F("*: Later, sends itself"));
  }else{
    syncScreen(F("FINGERPRINT DELETED"),F("A: Delete another"),F("*: Done"));
    tft.setCursor(8,175);tft.println(F("Going out to everyone"));
  }
  while(true){char k=menuKey();if(!k)return '*';if(k=='A'||k=='*'||(enrollment&&(k=='B'||k=='D')))return k;}
}
// Leaving without a new print restores the earlier held state. Quiet if the
// ESP32 is not answering.
void releaseLocalSession(){exchange(F("LOCAL_CANCEL"),3000UL);}
// Sends the people enrolled in this batch to the other terminals, and shows how it went.
void sendBatch(){
  syncScreen(F("SENDING UPDATES"),F("To the other"),F("terminals..."));
  sentAll=false;movedCount=0;
  if(!syncRequest(F("LOCAL_SEND"),40000UL))return; // They go out by themselves later.
  beep_succesfull();
  syncScreen(sentAll?F("UPDATES SENT"):F("STILL SENDING"),sentAll?F("All terminals have"):F("Some terminals have"),sentAll?F("the new people"):F("not taken them yet"));
  if(!sentAll){tft.setCursor(8,58);tft.print(F("They follow by themselves"));}
  for(byte i=0;i<movedCount&&i<2;++i){ // Another terminal gave the same number at the same moment.
    tft.setCursor(8,165+i*22);tft.print(F("ID "));tft.print(movedFrom[i]);tft.print(F(" is now ID "));tft.print(movedTo[i]);
  }
  if(movedCount>2){tft.setCursor(260,187);tft.print(F("+"));}
  tft.setCursor(8,215);tft.print(F("Any key: home"));
  menuKey();
}
// Leaving an enrollment batch: offer to send what is not sent yet. Not sending is
// safe too: the terminal sends it by itself once back on its home screen.
void leaveEnrollment(uint8_t unsent){
  if(unsent){
    syncScreen(F("SEND UPDATES NOW?"),F("D: Send now"),F("*: Later, sends itself"));
    tft.setCursor(8,58);tft.print(F("Not sent yet: "));tft.print(unsent);tft.print(F(" new"));
    if(askKey('D')){sendBatch();return;}
  }
  releaseLocalSession();
}
// The deleted numbers that may be reused, as far as they fit on one line.
void showFreeList(){
  String s;
  for(uint8_t i=0;i<freeCount;++i){
    String one=String(freeList[i]);
    if(s.length()+one.length()+(i+1<freeCount?4:0)>24){s+=F("...");break;}
    if(s.length())s+=' ';
    s+=one;
  }
  tft.setCursor(8,58);tft.print(s);
}
// A number typed on the keypad. Returns -1 when cancelled, and 0 when D is
// pressed on an empty entry and skipping is allowed.
long enterNumber(const __FlashStringHelper *title,long slot,bool skip,bool offerSlot=false,long suggested=0,bool listFree=false){
  String entered="";
  while(true){
    syncScreen(title,skip?F("D: Submit (empty: skip)"):F("D: Submit   B: Erase"),F("*: Cancel"));
    if(suggested&&!entered.length()){tft.setCursor(8,58);tft.print(F("D: Use ID "));tft.print(suggested);line4(F("or type another number"));}
    if(slot>=0)subtitle(F("Sensor slot "),slot);
    if(listFree)showFreeList();
    if(offerSlot&&slot>0)line4(F("C: ID = slot number"));
    tft.setCursor(8,185);tft.print(F("ID: "));tft.print(entered);
    while(true){
      char key=menuKey();
      if(!key||key=='*')return -1;
      if(key>='0'&&key<='9'){
        // Keep one excess digit visible so an overlong ID cannot be submitted
        // as a silently truncated, potentially valid number.
        if(entered.length()<6)entered+=key;
        break;
      }
      if(key=='B'){if(entered.length())entered.remove(entered.length()-1);break;}
      if(key=='C'&&offerSlot&&slot>0&&slot<=65535L)return slot;
      if(key=='D'){
        if(!entered.length()&&skip)return 0;
        if(!entered.length()&&suggested)return suggested;
        long number=entered.toInt();
        if(entered.length()&&entered.length()<=5&&number>0&&number<=65535L)return number;
        message(F("INVALID ID"),F("Use 1 to 65535"),F("Nothing changed"));
        break;
      }
    }
  }
}
// "This number is taken: is it the same person?"
bool confirmSamePerson(long number){
  syncScreen(F("ID ALREADY ENROLLED"),F("A: Same person, add"),F("*: Cancel"));
  subtitle(F("ID number: "),number);line3(F("this finger to it"));
  return askKey('A');
}
void enrollmentBatch(bool reuseMenu){
  long samePerson=0; // Set for another finger of the person just enrolled.
  bool anyway=false; // The user chose to enroll with no other terminal in reach.
  bool signedIn=false; // The password is asked once: "enroll another" goes straight on; going home ends it.
  // New people saved on this terminal and not sent yet: sent together at the end (D).
  uint8_t unsent=0;
  while(true){
    if(!signedIn){
      registration_menu();
      if(password()!=default_password){WRONG_PASSWORD();delay(2000);return;}
      signedIn=true;
    }
    syncScreen(F("PLEASE WAIT"),F("Checking the other"),F("terminals"));
    aloneSeen=false;
    if(!syncRequest(anyway?"LOCAL_BEGIN ANYWAY":"LOCAL_BEGIN")){
      if(!aloneSeen){leaveEnrollment(unsent);return;}
      syncScreen(F("NO OTHER TERMINALS"),F("A: Enroll anyway"),F("*: Cancel"));
      if(!askKey('A')){leaveEnrollment(unsent);return;}
      anyway=true;
      if(!syncRequest("LOCAL_BEGIN ANYWAY")){leaveEnrollment(unsent);return;}
    }
    long number=samePerson; // A new person gets the next number from the system.
    bool add=samePerson!=0;
    long reuse=0; // A number freed by deleting one person, chosen in the reuse menu (key 2).
    if(!add&&reuseMenu){
      freeCount=0;
      if(!syncRequest("LOCAL_FREE")){leaveEnrollment(unsent);return;}
      if(!freeCount){message(F("NO DELETED IDS"),F("Nothing to reuse."),F("Key 1 enrolls new"));leaveEnrollment(unsent);return;}
      while(!reuse){
        long wanted=enterNumber(F("REUSE WHICH ID?"),-1,false,false,0,true);
        if(wanted<0){leaveEnrollment(unsent);return;}
        for(uint8_t i=0;i<freeCount;++i)if(freeList[i]==wanted)reuse=wanted;
        if(!reuse)message(F("NOT AVAILABLE"),F("Pick an ID from"),F("the list shown"));
      }
    }
    uint8_t bits[128];
    if(!localIndex(bits)){message(F("SENSOR INDEX ERROR"),F("No enrollment started"),F("Check sensor"));leaveEnrollment(unsent);return;}
    int available=-1;
    for(uint16_t slot=1;slot<finger.capacity;++slot)if(!localOccupied(bits,slot)){available=slot;break;}
    if(available<0){message(F("SENSOR FULL"),F("Delete a fingerprint"),F("No records overwritten"));leaveEnrollment(unsent);return;}
    id=available;lastPerson=0;
    uint8_t result,attempt=0;
    while(true){
      scan_1();
      result=getFingerprintEnroll();
      if(enrollmentCancelled){leaveEnrollment(unsent);return;}
      if(result==FINGERPRINT_OK||enrollmentDuplicate||attempt++>=1)break;
      // The two scans did not match, or one was unreadable: ask once, rather than going home.
      syncScreen(F("SCAN DID NOT WORK"),F("A: Try once more"),F("*: Cancel"));
      line3(F("Same finger, twice"));
      if(!askKey('A')){leaveEnrollment(unsent);return;}
    }
    if(result!=FINGERPRINT_OK){
      if(enrollmentDuplicate){message(F("ALREADY ENROLLED"),F("This finger is stored."),F("Clock to see its ID"));}
      else{ENROLL_FAILED();delay(1500);}
      leaveEnrollment(unsent);return;
    }
    String request="LOCAL_ENROLL "+String(id)+(add?" "+String(number)+" ADD":reuse?" "+String(reuse)+" NEW":String(""));
    syncScreen(F("SAVING"),F("Saving the new print"),F("on this terminal..."));
    while(!syncRequest(request,40000UL)){
      if(requestRefused){finger.deleteModel(id);leaveEnrollment(unsent);return;} // Not stored.
      syncScreen(F("ESP32 DID NOT ANSWER"),F("A: Try again"),F("*: Cancel this print"));
      if(!askKey('A')){finger.deleteModel(id);leaveEnrollment(unsent);return;}
    }
    number=lastPerson;
    if(!add)++unsent;
    succesfull(lastPerson);menuKey(); // Stays until a key press or the idle timeout.
    char choice=followUp(true,unsent);
    if(choice=='D'){sendBatch();return;}
    samePerson=choice=='B'?number:0;
    if(choice=='A'||choice=='B')continue;
    releaseLocalSession(); // *: the batch goes out by itself once back home.
    return;
  }
}
bool confirmDelete(long number){
  syncScreen(number<0?F("DELETE ALL SHARED?"):F("DELETE THIS PERSON?"),F("A: Confirm deletion"),F("*: Cancel"));
  tft.setCursor(8,58);
  if(number<0)tft.print(F("Everyone, all terminals"));
  else{tft.print(F("ID number: "));tft.print(number);}
  if(number>=0){tft.setCursor(8,190);tft.print(F("Removed on all terminals"));}
  return askKey('A');
}
// A finger of this person may also be stored under another ID, which deleting
// only this one would leave working. False when cancelled or refused.
bool otherIDsDecided(long number){
  while(true){
    alsoID=0;
    if(!syncRequest("LOCAL_ALSO "+String(number)))return false;
    if(!alsoID)return true;
    long other=alsoID;
    syncScreen(F("FINGER HAS 2 IDS"),F("A: Delete both IDs"),F(""));
    tft.setCursor(8,58);tft.print(F("ID "));tft.print(number);tft.print(F(" is also ID "));tft.print(other);
    tft.setCursor(8,135);tft.print(F("B: Delete only ID "));tft.print(number);
    tft.setCursor(8,165);tft.print(F("   finger stays ID "));tft.print(other);
    line4(F("*: Cancel"));
    char k=choose("AB");
    if(!k)return false;
    if(k=='B')return true;
    syncScreen(F("DELETING"),F("Saving deletion update"),F("Please wait..."));
    if(!syncRequest("LOCAL_DELETE_ID "+String(other)))return false;
  }
}
void deletionMenu(){
  while(true){
    syncScreen(F("DELETE FINGERPRINTS"),F("A: Specific ID"),F("B: All shared prints"));
    line4(F("*: Cancel"));
    char k=choose("AB");
    if(!k)return;
    long number=k=='A'?enterNumber(F("DELETE WHICH ID"),-1,false):-1;
    if(k=='A'&&number<0)return;
    if(!confirmDelete(number))return;
    unmappedNotice=false;
    if(number>=0&&!otherIDsDecided(number)){releaseLocalSession();return;}
    syncScreen(F("DELETING"),F("Saving deletion update"),F("Please wait..."));
    if(!syncRequest(number<0?String("LOCAL_CLEAR"):"LOCAL_DELETE_ID "+String(number))){releaseLocalSession();return;}
    if(unmappedNotice)message(F("ID REMOVED"),F("An old print is kept"),F("but no longer clocks"));
    char choice=followUp(false);
    if(choice=='A')continue;return;
  }
}
// Every copy of this finger gets one ID.
bool keepOneID(long slot,long keep){
  syncScreen(F("ARE THEY ONE PERSON?"),F("Every copy of this"),F("finger gets this ID"));
  subtitle(F("ID number: "),keep);line4(F("#: Yes   *: No"));
  if(!askKey('#'))return false;
  syncScreen(F("PLEASE WAIT"),F("Changing the ID"),F(""));
  if(!syncRequest("LOCAL_ONEID "+String(slot)+" "+String(keep)))return false;
  message(F("RESOLVED"),F("All terminals follow"),F("Returning..."));
  return true;
}
// Waits for one finger and returns its sensor slot, or -1.
int scanForSlot(){
  syncScreen(F("CHECK A FINGER"),F("Place the finger"),F("*: Cancel"));
  unsigned long started=millis();
  while(finger.getImage()!=FINGERPRINT_OK)if(customKeypad.getKey()=='*'||millis()-started>MENU_TIMEOUT_MS)return -1;
  if(finger.image2Tz()!=FINGERPRINT_OK||finger.fingerSearch()!=FINGERPRINT_OK){message(F("NOT FOUND"),F("This finger is not"),F("on this unit"));return -1;}
  beep_succesfull();
  return finger.fingerID;
}
void slotLine(long slot){tft.setCursor(8,175);tft.print(F("Sensor slot "));tft.print(slot);}
// A shared print gets a different ID; fingers enrolled with it move too.
void renumberShared(long slot){
  long number=enterNumber(F("NEW ID"),slot,false);
  if(number<0)return;
  if(!syncRequest("LOCAL_CHECK "+String(number)))return;
  bool add=idUsed;
  if(add&&!confirmSamePerson(number))return;
  if(syncRequest("LOCAL_RENUMBER "+String(slot)+" "+String(number)+(add?" ADD":"")))
    message(F("ID CHANGED"),F("All terminals follow"),F("Returning..."));
}
// Everything this unit holds for the finger just checked. true: A was pressed.
bool showFinger(long slot){
  copyCount=0;
  if(!syncRequest("LOCAL_FINGER "+String(slot)))return false;
  syncScreen(F("THIS FINGER"),F(""),F(""));
  for(byte i=0;i<copyCount;++i){
    tft.setCursor(8,58+i*24);
    if(copyID[i]){tft.print(F("ID "));tft.print(copyID[i]);}else tft.print(F("No ID"));
    tft.print(F("  (slot "));tft.print(copySlot[i]);tft.print(F(")"));
  }
  tft.setCursor(8,165);
  if(whoState==1||whoState==6){tft.print(F("Clocks as ID "));tft.print(whoID);}
  else if(whoState==3)tft.print(F("Deleted, will disappear"));
  else if(whoState==5)tft.print(F("Cannot clock: no ID"));
  else tft.print(F("Cannot clock: fix it"));
  if(whoState==3){line4(F("*: Back"));choose("");return false;}
  line4(whoState==5?F("A: Give ID    *: Back"):whoState==1||whoState==6?F("A: Change ID  *: Back"):F("A: Fix        *: Back"));
  return askKey('A');
}
void fixIdMenu(){
  int slot=scanForSlot();
  if(slot<0)return;
  if(!syncRequest("LOCAL_WHO "+String(slot)))return;
  if(!whoState||whoState==9){message(F("UNKNOWN PRINT"),F("Not in the system"),F("Enroll it again"));return;}
  if(!showFinger(slot))return;
  if(whoState==1)renumberShared(slot);
  else if(whoState==2){
    syncScreen(F("ID GIVEN TWICE"),F("A: All are this person"),F("B: New ID for this one"));
    subtitle(F("ID number: "),whoID);line4(F("*: Back"));
    if(whoOther)line3(F("Sensor: same finger"));
    char k=choose("AB");
    if(k=='A'){
      syncScreen(F("SAME PERSON?"),F("Only if every finger"),F("is theirs"));line4(F("#: Yes   *: No"));
      if(askKey('#')&&syncRequest("LOCAL_MERGE "+String(slot)))message(F("RESOLVED"),F("All terminals follow"),F("Returning..."));
    }else if(k=='B')renumberShared(slot);
  }else if(whoState==8){
    long first=whoID,second=whoOther;
    syncScreen(F("SAME FINGER, TWO IDS"),F(""),F(""));
    tft.setCursor(8,85);tft.print(F("A: Keep ID "));tft.print(first);
    tft.setCursor(8,135);tft.print(F("B: Keep ID "));tft.print(second);
    slotLine(slot);line4(F("*: Later"));
    char k=choose("AB");
    if(k)keepOneID(slot,k=='A'?first:second);
  }else message(F("NO ID"),F("This print is not"),F("in the system"));
}
// Every print on this terminal with its ID, six to a page; also written to USB.
void listPrints(){
  long after=-1;
  while(true){
    syncScreen(F("PRINTS AND IDS"),F(""),F(""));
    uint8_t rows=0;bool end=false;
    while(rows<6){
      if(!exchange("LOCAL_LIST "+String(after),5000UL)){message(F("NO ANSWER"),F("Try again"),F(""));return;}
      if(whoState==9){end=true;break;}
      after=whoSlot;
      tft.setCursor(8,60+rows*24);tft.print(F("Slot "));tft.print(whoSlot);tft.print(F(": "));
      if(whoID){tft.print(F("ID "));tft.print(whoID);}else tft.print(F("no ID"));
      if(whoState==2||whoState==7||whoState==8)tft.print(F(" CHECK"));else if(whoState==4)tft.print(F(" HELD"));else if(whoState==6)tft.print(F(" local"));
      Serial.print(F("Slot "));Serial.print(whoSlot);Serial.print(F(" ID "));Serial.println(whoID);
      ++rows;
    }
    if(!rows){tft.setCursor(8,60);if(after<0)tft.print(F("No prints on this unit"));else tft.print(F("End of the list"));}
    tft.setCursor(8,212);if(end)tft.print(F("*: Back"));else tft.print(F("A: More      *: Back"));
    if(!choose(end?"":"A"))return;
  }
}
// The password-protected # menu of a member.
// Erases this unit's prints and memory; it then starts as a new unit and joins the system again.
// True when the reset was started (the unit restarts by itself).
bool resetUnit(){
  resetRisk=0;
  if(!syncRequest(F("LOCAL_RESETINFO")))return false;
  syncScreen(F("RESET THIS UNIT?"),F("Erases its prints and"),F("memory. It starts as"));
  line3(F("new and joins again"));line4(F("A: Continue   *: Cancel"));
  if(!askKey('A'))return false;
  if(resetRisk>0){
    syncScreen(F("PRINTS WILL BE LOST"),F("Only on this unit:"),F("No other copy exists"));
    subtitle(F("Prints: "),resetRisk);line4(F("D: Reset anyway  *: No"));
  }else{
    syncScreen(F("ARE YOU SURE?"),F("This cannot be undone"),F("The sensor is emptied"));
    line4(F("D: Yes, reset   *: No"));
  }
  if(!askKey('D'))return false;
  syncScreen(F("RESETTING"),F("Keep the power on"),F("This unit restarts"));
  if(!syncRequest(F("LOCAL_RESET")))return false;
  delay(2500);
  return true;
}
void adminMenu(){
  while(true){ // Every page that fails or is cancelled comes back here; * leaves.
    syncScreen(F("ADMIN MENU"),F("A: Delete prints"),F("B: Check / fix finger"));
    tft.setCursor(8,58);tft.print(F("*: Exit"));
    line3(F("C: List prints and IDs"));line4(F("D: Reset this unit"));
    char k=choose("ABCD");
    if(!k)return;
    if(k=='A')deletionMenu();else if(k=='B')fixIdMenu();else if(k=='C')listPrints();else if(resetUnit())return;
  }
}
// Keypad confirmation of a brand-new system. skipSearch: the search of the other
// buildings is still running and is given up.
void startNewSystem(bool skipSearch=false){
  if(skipSearch){
    syncScreen(F("SEARCH NOT FINISHED"),F("A system may exist in"),F("another building"));
    line3(F("Only for the first unit"));line4(F("A: Start new   *: No"));
  }else{
    syncScreen(F("START NEW SYSTEM?"),F("Only if no other"),F("system exists"));
    line4(F("A: Yes     *: No"));
  }
  if(!askKey('A'))return;
  // A second, different key: two systems are never merged later.
  syncScreen(F("ARE YOU SURE?"),F("If another terminal is"),F("already set up, press *"));
  line4(F("D: Yes, start   *: No"));
  if(!askKey('D'))return;
  syncScreen(F("PLEASE WAIT"),F("Setting up"),F("Keep power on"));
  if(!syncRequest(skipSearch?F("LOCAL_FIRST SKIPSCAN"):F("LOCAL_FIRST")))return;
  initialSyncWaiting=false;setupCode="";
  syncScreen(F("TERMINAL READY"),F("Press 1 to enroll"),F("Returning home..."));
  delay(2500);
}
void guidedSetupKey(char key){
  if(key=='A'&&isWord(setupCode,PSTR("STUCK"))){
    if(syncRequest(F("LOCAL_RETRY")))setupCode="COPYING";
    showSetupScreen();return;
  }
  bool finish=key=='B'&&isWord(setupCode,PSTR("STUCK"));
  bool skip=key=='A'&&setupCode.startsWith("SCAN ");
  if(!finish&&!skip&&(key!='A'||setupCode!="NONE"))return;
  registration_menu();
  long entered=password();
  if(entered!=default_password){if(entered>=0){WRONG_PASSWORD();delay(2000);}showSetupScreen();return;}
  if(finish){
    syncScreen(F("CONTINUE WITHOUT?"),F("Some prints will be"),F("missing here"));line4(F("A: Yes     *: No"));
    if(askKey('A')&&syncRequest(F("LOCAL_FINISH"))){initialSyncWaiting=false;setupCode="";}
  }else startNewSystem(skip);
  if(guidedSetupActive())showSetupScreen();else showWaitingStatus();
}
