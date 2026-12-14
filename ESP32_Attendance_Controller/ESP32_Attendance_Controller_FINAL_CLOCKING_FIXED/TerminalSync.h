#pragma once
// Sensor ownership: the Mega grants one service window with NoFinger or a
// LOCAL_* request. Never send bridge commands outside that window.
//
// A system is a set of terminals sharing one 64-bit system ID. A terminal gets
// into a system only by founding it (keypad or USB) or by copying it first, and
// records are accepted only from members of the same system. Prints a terminal
// already holds stay its own until an administrator gives them an ID and shares
// them. Syncing never overwrites or erases a print.
#include <WiFiUdp.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <esp_random.h>
#include <esp_mac.h>
#include <esp_partition.h>
#include <esp_task_wdt.h>
#include <mbedtls/sha256.h>
#include <mbedtls/gcm.h>
#include <new>
#include "Types.h"
#include "Secrets.h"

constexpr uint16_t MAX_TEMPLATE_BYTES=4096, MAX_SLOTS=1000, MAX_RECORDS=1000;
// Prints that fit in the storage partition (see partitions.csv), one file each.
constexpr uint16_t MAX_PEOPLE=550;
constexpr uint8_t MAX_TERMINALS=64, MAX_PEERS=MAX_TERMINALS-1;
constexpr uint8_t MAX_INCOMING_PEER_STREAMS=4;
constexpr uint32_t SENSOR_PASSWORD=0;
// Sync timing. One service window runs several steps until the budget is spent.
// Each blocking network wait must stay below the Mega's 2 s line timeout.
constexpr uint32_t SERVICE_BUDGET_MS=500, SERVICE_LINGER_MS=80, SLOW_STEP_MS=500;
constexpr uint32_t PEER_CONNECT_TIMEOUT_MS=1500, PEER_IO_TIMEOUT_MS=1500;
constexpr uint32_t HELLO_INTERVAL_MS=2000, DELETE_SLICE_MS=400, INVENTORY_SLICE_MS=400;
constexpr uint16_t PEER_RETRY_MS=5000, PEER_BUSY_RETRY_MS=500, PEER_VERIFY_RETRY_MS=300, PEER_IDLE_RETRY_MS=30000;
// Time to hear other terminals before joining one, or offering to start a system.
constexpr uint32_t JOIN_LISTEN_MS=8000, FOUND_WAIT_MS=20000;
// A unit still joining that hears only another system, for this long, drops the join and copies that one.
constexpr uint32_t STALE_JOIN_MS=60000;
// Before an ID is given out, every member heard this recently must be covered.
constexpr uint32_t FRESH_WINDOW_MS=60000, CATCH_UP_MS=6000;
// Shown on the keypad screen; both boards of a terminal should show the same.
constexpr const char *FIRMWARE_VERSION="production-1.2-20261212",*SHORT_VERSION="1.2";
// New people are numbered from 1, one above the highest number ever used.
constexpr uint16_t AUTO_ID_FIRST=1;
constexpr uint8_t MAX_FREE_LIST=12; // Deleted numbers sent to the keypad.
// How long an enrollment waits for the other terminals to hold the new print.
constexpr uint32_t ENROLL_CONFIRM_MS=20000;
Preferences settings;
WiFiUDP discovery;
WiFiServer peerListener(4141);
Entry *entries=nullptr;
uint16_t entryCount=0;
Peer peers[MAX_PEERS];
uint8_t selfID[6],stateDigest[32];
String peerDeviceID,lastError,lastLoggedError;
String incomingSender;
bool fsReady=false,connected=false,sensorSelected=true,networkReady=false;
bool heldChanges=false,serviceWindow=false,localService=false,sendRequested=false;
// System membership: 0 none, 1 joining (copying only), 2 member.
uint64_t fleetID=0;
uint8_t memberState=0;
// Data left by an earlier release, which this one cannot read.
bool oldData=false;
String describeServer(); // In the sketch.
uint32_t keyMismatchAt=0;
bool initialSyncNoticePending=false;
bool initialSyncUIReady=false;
// Set when the Mega can show the guided setup screens.
bool guidedSetupUI=false;
// The label comes from DEVICE_LABEL in the sketch. The USB console can also set
// it, or the server address, without rebuilding.
#ifndef DEVICE_LABEL
#define DEVICE_LABEL "A"
#endif
String deviceID=DEVICE_LABEL,serverOverride;
bool sensorBridgeOK=true,inventoryAdopted=false,incomingPopup=false,catchingUp=false;
uint16_t capacity=0,systemID=0,securityLevel=0,packetBytes=128,replyLength=0;
uint8_t templateData[MAX_TEMPLATE_BYTES],verifyData[MAX_TEMPLATE_BYTES],reply[256];
uint8_t recordBuffer[4500],ioBuffer[4600],cipherBuffer[4700];
uint16_t recordLength=0,ioLength=0;
uint64_t logicalClock=0;
uint8_t enrollState=0;
bool fail(const String &s) {lastError=s;return false;}
uint16_t be16(const uint8_t *p){return (uint16_t(p[0])<<8)|p[1];}
uint32_t be32(const uint8_t *p){return (uint32_t(p[0])<<24)|(uint32_t(p[1])<<16)|(uint32_t(p[2])<<8)|p[3];}
uint64_t be64(const uint8_t *p){return (uint64_t(be32(p))<<32)|be32(p+4);}
void put16(uint8_t *p,uint16_t n){p[0]=n>>8;p[1]=n;}
void put64(uint8_t *p,uint64_t n){for(int i=7;i>=0;--i){p[i]=n;n>>=8;}}
String hexText(const uint8_t *p,size_t n){String s;s.reserve(2*n);const char *d="0123456789abcdef";while(n--){s+=d[*p>>4];s+=d[*p++&15];}return s;}
void hashBytes(const uint8_t *p,size_t n,uint8_t *out){mbedtls_sha256(p,n,out,0);}
void notice(const String &s){if(serviceWindow)Serial2.println("@NOTICE "+s);}
// Any handled bridge line restarts the Mega's wait, so send one before blocking
// on the network. Only Megas that announced UI_CAPS understand this line.
void bridgeHeartbeat(){if(serviceWindow&&initialSyncUIReady)Serial2.println(memberState!=2?"@JOIN 1":"@JOIN 0");}
void logEvent(const String &kind,const String &detail){
  Serial.println("["+peerDeviceID+"]["+kind+"] "+detail);
  if(!localService&&kind=="RX_RECORD"&&detail.startsWith("from=ESP-"))incomingSender=detail.substring(9,21);
  if(!localService && (kind=="OPERATION_START"||kind=="OPERATION_COMPLETE") && memcmp(recordBuffer+24,selfID,6)) {
    if(!incomingPopup)notice("INCOMING");incomingPopup=true;
  }
}
void reportError(){if(lastError!=lastLoggedError){logEvent("ERROR",lastError);lastLoggedError=lastError;}if(incomingPopup){notice("FAILED");incomingPopup=false;}}
bool bridgeLine(String &line,uint32_t timeout=5000){
  line="";uint32_t start=millis();
  while(millis()-start<timeout){
    while(Serial2.available()){
      char c=Serial2.read();if(c=='\r')continue;
      if(c=='\n')return true;
      if(line.length()>=120)return fail("Mega bridge line overflow");
      line+=c;
    }delay(1);
  }return fail("Mega bridge timeout; update retained for retry");
}
int hexNibble(char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1;}
bool unhex(const String &s,uint8_t *out,uint16_t n){if(s.length()!=2U*n)return false;for(uint16_t i=0;i<n;++i){int a=hexNibble(s[2*i]),b=hexNibble(s[2*i+1]);if(a<0||b<0)return false;out[i]=(a<<4)|b;}return true;}
bool bridgeExpect(const char *expected){String line;return bridgeLine(line)&& (line==expected || fail("Unexpected Mega bridge reply: "+line));}
void sendPacket(uint8_t type,const uint8_t *data,uint16_t n){
  sensorBridgeOK=false;
  if(!serviceWindow||n>256){fail("Sensor bridge unavailable");return;}
  Serial2.println("@WRITE "+String(type)+" "+String(n));
  if(!bridgeExpect("@NEXT"))return;
  for(uint16_t pos=0;pos<n;pos+=24){uint16_t count=min(uint16_t(24),uint16_t(n-pos));Serial2.println("@D"+hexText(data+pos,count));if(!bridgeExpect(pos+count==n?"@OK":"@NEXT"))return;}
  sensorBridgeOK=true;
}
bool receivePacket(uint8_t &type,uint8_t *data,uint16_t &n){
  if(!sensorBridgeOK||!serviceWindow)return false;
  Serial2.println("@READ");String line;
  if(!bridgeLine(line)||!line.startsWith("@PACK "))return fail("Mega could not read sensor packet");
  int split=line.indexOf(' ',6);if(split<0)return fail("Invalid Mega packet header");
  type=line.substring(6,split).toInt();n=line.substring(split+1).toInt();
  if(!n||n>256)return fail("Invalid Mega packet length");
  for(uint16_t pos=0;pos<n;pos+=24){
    uint16_t count=min(uint16_t(24),uint16_t(n-pos));Serial2.println("@NEXT");
    if(!bridgeLine(line)||!line.startsWith("@D")||!unhex(line.substring(2),data+pos,count))return fail("Invalid Mega packet chunk");
  }return true;
}
int command(const uint8_t *data,uint16_t n){
  esp_task_wdt_reset(); // Long sensor jobs are progress, not a hang.
  sendPacket(1,data,n);uint8_t type;
  if(!receivePacket(type,reply,replyLength))return -1;
  if(type!=7||!replyLength)return fail("Expected sensor ACK"),-1;
  if(reply[0])lastError="Sensor command "+String(data[0])+" error "+String(reply[0]);
  return reply[0];
}
bool sensorDue=true; // Check the sensor against the records before trusting it.
bool alone();
#include "SensorTransport.h"
#include "RecordStore.h"
#include "IdRegister.h"
#include "SensorGuard.h"
void handleDashboardNetwork(WiFiClient &client,uint8_t type,const uint8_t *id,const uint8_t *,uint16_t);
void completeJoin(const char *how);
#include "PeerNetwork.h"
void handleDashboardNetwork(WiFiClient &client,uint8_t type,const uint8_t *id,const uint8_t *,uint16_t){replyStatus(client,type,id,3,"Use terminal keypad");}

bool persistHold(bool value){
  if(settings.putBool("hold",value)!=1)return fail("Cannot persist Send updates state");
  heldChanges=value;return true;
}
// A new person's number is final only once the other terminals hold the print.
#ifndef HOST_TEST
inline void pauseMs(unsigned long ms){delay(ms);} // The tests let the other terminals run meanwhile.
#endif
// New people enrolled here whose number is not final yet: a whole batch of them is
// enrolled first and sent at the end (LOCAL_SEND). Kept across a restart ("tent").
constexpr uint8_t MAX_TENTATIVE=20;
uint8_t tentUids[MAX_TENTATIVE][16];uint8_t tentCount=0;
void saveTentative(){if(tentCount)settings.putBytes("tent",tentUids,16*tentCount);else settings.remove("tent");}
void clearTentative(){tentCount=0;settings.remove("tent");}
void addTentative(const uint8_t *uid){if(tentCount<MAX_TENTATIVE){memcpy(tentUids[tentCount++],uid,16);saveTentative();}}
void dropTentative(uint8_t at){for(uint8_t i=at+1;i<tentCount;++i)memcpy(tentUids[i-1],tentUids[i],16);--tentCount;saveTentative();}
// The batch enrolled in the open session, with the number each was given, so that a
// number changed when the batch is sent can be shown. In memory only.
uint8_t batchUids[MAX_TENTATIVE][16];uint16_t batchFirst[MAX_TENTATIVE];uint8_t batchCount=0;
void kickPeers(){for(Peer &p:peers)if(p.used)p.attempt=0;lastHello=millis()-6000;}
// ---------- Membership ----------
// The marker ties the files to the system, so lost storage is noticed.
bool writeMarker(uint64_t fleet){
  uint8_t bytes[8];put64(bytes,fleet);
  File f=LittleFS.open("/at-fleet.tmp","w");
  bool ok=f&&f.write(bytes,8)==8;f.close();
  return (ok&&LittleFS.rename("/at-fleet.tmp","/at-fleet"))||fail("Cannot save system membership");
}
bool markerMatches(uint64_t fleet){
  File f=LittleFS.open("/at-fleet","r");uint8_t bytes[8];
  return f&&f.read(bytes,8)==8&&be64(bytes)==fleet;
}
// Set once another member has been heard: from then on silence means cut off.
bool hadCompany=false;
bool setMembership(uint64_t fleet,uint8_t state){
  if(fleet){
    // The ID is written before the state, so a power cut leaves no membership.
    if(!writeMarker(fleet))return false;
    if(settings.putULong64("sysid",fleet)!=8||settings.putUChar("member",state)!=1)return fail("Cannot save system membership");
  }else{
    if(settings.putUChar("member",0)!=1)return fail("Cannot save system membership");
    settings.remove("sysid");
    hadCompany=false;settings.putBool("company",false);
    // Out of the system: what was known of its terminals no longer applies.
    clearRoster();
    for(Probe &q:probes)q.added=0;
    scanDone=false;rescans=0;
  }
  fleetID=fleet;memberState=state;lastHello=millis()-6000;return true;
}
// Leaves the system and becomes a clean unit again: the sensor is emptied (slot
// by slot) before it can join. Also finishes a leave that a power cut interrupted.
bool leaveSystem(){
  if(!fsReady||!catalogReady)return fail("Sync storage unavailable");
  if(LittleFS.exists("/at-pending")||LittleFS.exists("/at-clear"))return fail("An update is still being applied; try again shortly");
  localCount=0;
  if(!saveLocals()||settings.putBool("inventoried",false)!=1||!setMembership(0,0))return false;
  for(uint16_t i=0;i<entryCount;++i)LittleFS.remove(recordPath(entries[i].uid));
  entryCount=0;updateDigest();
  LittleFS.remove("/at-fleet");
  persistHold(false);sendRequested=false;settings.putBool("sending",false);clearTentative();
  for(Peer &p:peers)p=Peer();
  syncPeer=-1;setAsideCount=setAsideNext=0;inventoryAdopted=false;
  logEvent("SYSTEM_LEFT","a clean unit again; its sensor is emptied before it joins");
  return true;
}
bool visibleMember(const Peer &p){return p.used&&p.member==2&&p.fleet&&millis()-p.seen<30000;}
bool anyMemberSeen(){for(const Peer &p:peers)if(visibleMember(p))return true;return false;}
// The one system visible, 0 for none. Two or more: nothing is joined.
uint64_t visibleFleet(bool &several){
  uint64_t found=0;several=false;
  for(const Peer &p:peers)if(visibleMember(p)){if(found&&found!=p.fleet)several=true;found=p.fleet;}
  return found;
}
bool labelUsed(uint64_t fleet){
  for(const Peer &p:peers)if(p.used&&p.member&&p.fleet==fleet&&millis()-p.seen<30000&&deviceID==p.label)return true;
  return false;
}
bool keyMismatchSeen(){return keyMismatchAt&&millis()-keyMismatchAt<60000;}
// A terminal outside any system copies the one it sees. Nothing of its own is
// touched: incoming prints only go into empty sensor slots.
void maybeJoin(){
  if(memberState||oldData||!inventoryAdopted||!labelOK(deviceID)||!networkReady||millis()-networkSince<JOIN_LISTEN_MS)return;
  bool several;uint64_t fleet=visibleFleet(several);
  if(!fleet||several||(!settings.getBool("takelabel",false)&&labelUsed(fleet)))return;
  bool source=false;for(const Peer &p:peers)if(visibleMember(p)&&p.fleet==fleet&&p.ready&&p.compatible)source=true;
  if(!source||!persistHold(false)||!setMembership(fleet,1))return;
  logEvent("JOIN_START","system="+String(uint32_t(fleet>>32),HEX)+String(uint32_t(fleet),HEX)+" own prints="+String(localCount));
}
// The system a joining unit chose may be gone (its members were reset, replaced or left for another
// system). Waiting for it never ends, while another system is in plain view. A unit that holds none
// of its own prints gives the join up and, now clean, copies the system it can see. One with prints
// of its own keeps waiting: leaving would empty its sensor.
uint32_t staleSince=0;
void abandonStaleJoin(){
  if(memberState!=1){staleSince=0;return;}
  bool ours=false,other=false;
  for(const Peer &p:peers)if(visibleMember(p)){if(p.fleet==fleetID)ours=true;else other=true;}
  if(ours||!other){staleSince=0;return;}
  if(!staleSince){staleSince=nonzeroTimestamp(millis());return;}
  if(millis()-staleSince<STALE_JOIN_MS||localCount||LittleFS.exists("/at-pending")||LittleFS.exists("/at-clear"))return;
  logEvent("JOIN_STALE","the system being joined is not visible, another is; joining that one instead");
  if(leaveSystem())staleSince=0;
}
void becomeMember(const char *how){
  if(!setMembership(fleetID,2)){reportError();return;}
  settings.remove("takelabel");
  initialSyncNoticePending=true;
  logEvent("JOIN_COMPLETE",String(how)+"; records="+String(entryCount)+" own prints="+String(localCount)+(sensorFull?"; SENSOR FULL, some prints not copied":""));
}
void completeJoin(const char *how){
  if(memberState!=1||!localPeerReady()||LittleFS.exists("/at-pending")||LittleFS.exists("/at-clear"))return;
  becomeMember(how);
}
// Keypad- or USB-confirmed start of a new system. The terminal's own prints stay
// its own until they are given IDs and shared.
bool foundSystem(){
  if(!fsReady||!catalogReady)return fail("Sync storage unavailable");
  if(!labelOK(deviceID))return fail("Unit label not set");
  if(memberState)return fail("This unit already belongs to a system");
  // Allow time to hear a system before claiming there is none.
  if(!networkReady||millis()-networkSince<FOUND_WAIT_MS)return fail("Connect Wi-Fi and wait 20 seconds, then retry");
  if(anyMemberSeen())return fail("A system is already visible; this unit joins it by itself");
  // A system may be in another building: not before that search is over (or skipped).
  if(scanning||!scanDone)return fail("Still searching the other subnets; wait, or skip the search (SCAN_STOP)");
  if(keyMismatchSeen())return fail("A terminal with a different key is nearby");
  if(!inventoryAdopted)return fail("Own prints are still being read");
  uint64_t fleet=0;while(!fleet)esp_fill_random(reinterpret_cast<uint8_t *>(&fleet),8);
  if(!persistHold(false)||!setMembership(fleet,2))return false;
  logEvent("SYSTEM_FOUNDED","own prints="+String(localCount)+" (not shared)");
  return true;
}
// A copy that cannot complete: try the missing records again, or go on without them.
bool retryCopy(){
  setAsideCount=setAsideNext=0;for(Peer &p:peers)if(p.used){p.attempt=0;p.resume=false;}
  return true;
}
bool finishCopy(){
  if(memberState!=1||!setAsideCount||LittleFS.exists("/at-pending"))return fail("Nothing to finish");
  uint8_t missing=setAsideCount;
  becomeMember("finished without some records");
  logEvent("COPY_FINISHED","missing="+String(missing));
  return memberState==2;
}
// ---------- This terminal's own prints ----------
// Lists sensor prints that no record accounts for. Reads only.
uint16_t inventoryCursor=0;
bool catalogOwnPrints(bool oneSlice){
  uint8_t bits[128];if(!readIndex(bits))return false;
  if(!inventoryCursor){
    bool changed=false;
    for(int i=int(localCount)-1;i>=0;--i){
      int owner=entryForSlot(locals[i].slot);
      if(!occupied(bits,locals[i].slot)||(owner>=0&&!memcmp(entries[owner].uid,locals[i].uid,16))){eraseLocalAt(i);changed=true;}
    }
    if(changed&&!saveLocals())return false;
  }
  uint32_t started=millis();
  bool firstTime=!settings.getBool("inventoried",false);
  if(firstTime){ // A clean install: whatever the sensor holds is cleared, slot by slot.
    for(uint16_t slot=inventoryCursor;slot<capacity;++slot){
      if(!occupied(bits,slot))continue;
      if(oneSlice&&millis()-started>=INVENTORY_SLICE_MS){inventoryCursor=slot;return true;}
      bridgeHeartbeat();
      uint8_t del[]={0x0C,uint8_t(slot>>8),uint8_t(slot),0,1},check[128];
      if(command(del,5)||!readIndex(check)||occupied(check,slot))return fail("Sensor deletion did not verify");
      logEvent("SENSOR_WIPED","slot="+String(slot)+"; clean install");
    }
    inventoryCursor=0;inventoryAdopted=true;sensorFull=false;
    if(!settings.putBool("inventoried",true))return fail("Cannot save the clean install");
    logEvent("INVENTORY","clean install: sensor emptied");
    return true;
  }
  for(uint16_t slot=inventoryCursor;slot<capacity;++slot){
    if(!occupied(bits,slot)||findLocalSlot(slot)>=0||entryForSlot(slot)>=0)continue;
    if(oneSlice&&millis()-started>=INVENTORY_SLICE_MS){inventoryCursor=slot;return true;}
    bridgeHeartbeat();
    uint16_t n;if(!loadTemplate(slot,templateData,n))return false;
    uint8_t digest[32];hashBytes(templateData,n,digest);
    if(!addLocal(digest,slot,0,0)||!saveLocals())return false;
    logEvent("OWN_PRINT","slot="+String(slot)+" is in this sensor but in no record; it has no ID and does not clock");
    rescanTwins(); // It may be a copy of another print here.
    inventoryCursor=slot+1;
  }
  inventoryCursor=0;inventoryAdopted=true;
  logEvent("INVENTORY","own prints="+String(localCount));
  return true;
}
// ---------- Deleting shared prints ----------
// The records to delete are saved first, so a power cut resumes the job. Each
// print is removed by its own slot; the sensor is never emptied blindly.
bool beginClearBatch(uint16_t person){ // 0 means every shared print.
  if(LittleFS.exists("/at-clear"))return true;
  // Wiping everything marks its deletion records: those numbers are not offered for reuse.
  LittleFS.remove("/at-wipe");
  if(!person){File w=LittleFS.open("/at-wipe","w");if(!w)return fail("Cannot save deletion list");w.close();}
  File f=LittleFS.open("/at-clear.tmp","w");if(!f)return fail("Cannot save deletion list");
  bool ok=true;
  for(uint16_t i=0;i<entryCount;++i)if(entries[i].op==1&&(!person||entries[i].person==person))ok=ok&&f.write(entries[i].uid,16)==16;
  f.close();
  return (ok&&LittleFS.rename("/at-clear.tmp","/at-clear"))||fail("Cannot persist deletion list");
}
// Set when a restart interrupted a deletion.
bool clearFromBoot=false;
bool resumeClearBatch(bool oneStep){
  if(!LittleFS.exists("/at-clear"))return true;
  if(LittleFS.exists("/at-pending")){
    if(!recoverPending(oneStep))return false;
    if(LittleFS.exists("/at-pending"))return true;
  }
  File f=LittleFS.open("/at-clear","r");
  if(!f||f.size()%16)return fail("Invalid deletion list");
  uint8_t uid[16];
  uint32_t sliceStarted=millis();
  bool wipe=LittleFS.exists("/at-wipe");
  while(f.available()){
    if(f.read(uid,16)!=16){f.close();return fail("Truncated deletion list");}
    int index=findEntry(uid);if(index<0){f.close();return fail("Missing record to delete");}
    if(entries[index].op!=1)continue;
    bridgeHeartbeat();
    uint16_t slot=entries[index].slot,person=entries[index].person;
    uint32_t group=entries[index].group;
    bool remove=slot<capacity&&findLocalSlot(slot)<0;
    if(remove&&clearFromBoot){
      // The slot may have been freed before the restart and filled since.
      uint8_t bits[128];
      if(!readIndex(bits)){f.close();return false;}
      remove=occupied(bits,slot);
      if(remove){
        int held=loadRecord(index)?slotHolds(slot,uid,recordBuffer+35,be16(recordBuffer+31)):-1;
        if(held<0){f.close();return false;}
        remove=held;
      }
    }
    if(remove){
      uint8_t del[]={0x0C,uint8_t(slot>>8),uint8_t(slot),0,1},bits[128];
      if(command(del,5)||!readIndex(bits)||occupied(bits,slot)){f.close();return fail("Deletion did not verify");}
      sensorFull=false;
    }
    Entry e;
    if(!silenceCopies(uid)||!makeLocalRecord(nullptr,0,deletionProfile(person,group,wipe),2,uid)||!decodeRecord(recordBuffer,recordLength,e)||!writeStored(recordPath(uid),recordBuffer,recordLength,e)||!upsertEntry(e)||!unmapLocals(person)){f.close();return false;}
    logEvent("LOCAL_DELETE","uid="+hexText(uid,16)+" id="+String(person));
    clearFromBoot=false;
    if(oneStep&&millis()-sliceStarted>=DELETE_SLICE_MS){f.close();return true;}
  }
  f.close();
  bool done=LittleFS.remove("/at-clear");
  LittleFS.remove("/at-wipe");
  return done||fail("Could not finalize deletion");
}
// ---------- Start-up ----------
// A blank partition may be formatted: nothing is lost, and a member that lost
// its files copies the system again. Anything else is preserved.
bool mountSyncStorage(){
  if(LittleFS.begin(false))return true;
  const esp_partition_t *partition=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_SPIFFS,"spiffs");
  if(!partition)return fail("Sync filesystem partition missing");
  uint8_t block[256];
  for(size_t offset=0;offset<partition->size;offset+=sizeof(block)){
    size_t count=min(sizeof(block),size_t(partition->size-offset));
    if(esp_partition_read(partition,offset,block,count)!=ESP_OK)return fail("Cannot inspect sync storage; preserved");
    for(size_t i=0;i<count;++i)if(block[i]!=0xff)return fail("Sync storage is damaged or from older firmware; preserved");
    esp_task_wdt_reset();
  }
  if(!LittleFS.format()||!LittleFS.begin(false))return fail("First-use sync storage initialization failed");
  logEvent("STORAGE_INITIALIZED","Verified erased first-use ESP metadata; sensor unchanged");
  return true;
}
void checkSchema(){
  oldData=false;
  if(settings.getUChar("schema",0)==4)return;
  if(settings.isKey("schema")||settings.isKey("joining")||settings.isKey("imported")||settings.isKey("joinstarted")||entryCount){
    oldData=true;catalogReady=false;
    fail("Data from an older release; this is a clean install: upload once with Erase All Flash (the sensor is emptied on the first start)");reportError();return;
  }
  settings.putUChar("schema",4);
}
// The state before an open enrollment screen, kept across a restart.
bool localSessionOpen=false,holdBeforeSession=false,sessionFromBoot=false;
void setSession(bool open){
  localSessionOpen=open;settings.putBool("session",open);
  if(open)settings.putBool("heldbefore",holdBeforeSession);
}
// Clears everything held in memory about sensor and network, then loads.
void setupTerminalSync(){
  esp_read_mac(selfID,ESP_MAC_WIFI_STA);peerDeviceID="ESP-"+hexText(selfID,6);
  settings.begin("attendance",false);
  // Every upload is a clean install: the records and settings of an earlier build are
  // erased here, and the sensor is emptied at this first start (catalogOwnPrints).
  {
#ifndef BUILD_STAMP
#define BUILD_STAMP __DATE__ " " __TIME__
#endif
    String stamp=BUILD_STAMP;
    if(settings.getString("stamp","")!=stamp){
      // The filesystem must be mounted before it can be formatted (a blank one is formatted by begin).
      if(LittleFS.begin(true)&&LittleFS.format()&&LittleFS.begin(false)&&settings.clear()&&settings.putString("stamp",stamp)==stamp.length())Serial.println("CLEAN_INSTALL records and settings erased; the sensor is cleared next");
      else Serial.println("CLEAN_INSTALL could not erase the old data; it will be tried again at the next start");
    }
  }
  logicalClock=settings.getULong64("clock",0);
  heldChanges=settings.getBool("hold",false);
  hadCompany=settings.getBool("company",false);
  loadRoster();
  // A changed label in a newly flashed sketch replaces one typed earlier.
  if(settings.getString("built","")!=DEVICE_LABEL){settings.remove("devid");settings.putString("built",DEVICE_LABEL);}
  deviceID=settings.getString("devid",DEVICE_LABEL);
  serverOverride=settings.getString("server","");
  sendRequested=settings.getBool("sending",false);
  tentCount=settings.isKey("tent")?settings.getBytes("tent",tentUids,sizeof(tentUids))/16:0;
  entries=new(std::nothrow)Entry[MAX_RECORDS];
  locals=new(std::nothrow)LocalPrint[MAX_SLOTS];
  twins=new(std::nothrow)Twin[MAX_TWINS];
  fsReady=mountSyncStorage();
  if(!fsReady)reportError();
  if(fsReady&&(!loadCatalog()||!loadLocals())){catalogReady=false;reportError();}
  if(fsReady)loadTwins();
  checkSchema();
  fleetID=settings.getULong64("sysid",0);memberState=settings.getUChar("member",0);
  if(!fleetID||memberState>2)memberState=0;
  if(!memberState)fleetID=0;
  localSessionOpen=settings.getBool("session",false);holdBeforeSession=settings.getBool("heldbefore",false);
  sessionFromBoot=localSessionOpen;
  updateDigest();
  if(fsReady&&catalogReady){
    if(!memberState&&entryCount&&!leaveSystem())reportError();
    if(memberState==2&&!markerMatches(fleetID)){
      logEvent("STORAGE_LOST","Copying the system again; sensor prints are kept");
      if(!setMembership(fleetID,1))reportError();
    }
    pendingFromBoot=LittleFS.exists("/at-pending");clearFromBoot=LittleFS.exists("/at-clear");
  }
}
bool prepareSensor(){
  if(!fsReady)return false; // Preserve the mount/inspection failure reason.
  if(!catalogReady)return oldData?false:fail("Sync catalog unavailable; inspect stored metadata before repair");
  if((!connected||sensorDue)&&!sensorTrusted())return false;
  if(guardActive){
    if(!sensorStep())return false;
    if(guardSwapped)return true; // Nothing else touches it until it is rebuilt.
  }
  if(LittleFS.exists("/at-pending")&&!recoverPending(true))return false;
  if(LittleFS.exists("/at-clear")){
    if(!persistHold(true)||!resumeClearBatch(true))return false;
  }
  if(!inventoryAdopted&&!LittleFS.exists("/at-pending")&&!catalogOwnPrints(true))return false;
  maybeJoin();abandonStaleJoin();
  return true;
}
// ---------- Being up to date ----------
void noteCompany(){
  if(memberState!=2||hadCompany)return;
  // One still joining counts: it will be a member that can be out of reach.
  for(const Peer &p:peers)if(p.used&&sameSystem(p)&&p.member){hadCompany=true;settings.putBool("company",true);return;}
}
// A member that has had company and now hears none of it.
bool alone(){
  if(memberState!=2||!hadCompany)return false;
  for(const Peer &p:peers)if(systemPeer(p)&&millis()-p.seen<FRESH_WINDOW_MS)return false;
  return true;
}
// An ID may be given out only when every member heard lately holds nothing this
// terminal has not seen.
bool inSync(String &who){
  who="";
  if(networkReady&&millis()-networkSince<JOIN_LISTEN_MS)return false;
  for(const Peer &p:peers)if(systemPeer(p)&&millis()-p.seen<FRESH_WINDOW_MS&&(p.readiness&3)==3&&
      memcmp(p.digest,stateDigest,32)&&memcmp(p.covered,p.digest,32)){who=p.label;return false;}
  return true;
}
bool requireFresh(){
  String who;tickPeerDiscovery();
  if(inSync(who))return true;
  catchingUp=true;for(Peer &p:peers)if(p.used)p.attempt=0;
  uint32_t started=millis(),beat=0;bool fresh=false;
  while(!fresh&&millis()-started<CATCH_UP_MS){
    esp_task_wdt_reset();
    if(millis()-beat>=500){bridgeHeartbeat();beat=millis();}
    tickPeerNetwork();
    if(LittleFS.exists("/at-pending"))recoverPending(true);
    fresh=!LittleFS.exists("/at-pending")&&inSync(who);
    delay(5);
  }
  catchingUp=false;
  if(fresh)return true;
  notice("NOSYNC "+who);
  return fail("Not in sync"+(who.length()?" with unit "+who:String(""))+"; nothing stored");
}
bool incomingBatchVerified(){
  if(memberState!=2||heldChanges||LittleFS.exists("/at-pending"))return false;
  for(const Peer &p:peers)if(systemPeer(p)&&p.ready&&p.compatible&&millis()-p.seen<30000&&
      (!incomingSender.length()||hexText(p.id,6)==incomingSender)&&!memcmp(p.digest,stateDigest,32))return true;
  return false;
}
// Read-only audit: sensor access runs only inside the Mega's idle window.
bool auditRequested=false,auditRunning=false;
uint16_t auditCursor=0,auditSlots=0,auditCatalogCount=0;
uint8_t auditSeen[128],auditDigest[32];
void serviceSensorAudit(){
  if(!auditRequested)return;
  if(!auditRunning){
    auditRunning=true;auditCursor=auditSlots=0;auditCatalogCount=entryCount;
    memset(auditSeen,0,sizeof(auditSeen));memcpy(auditDigest,stateDigest,32);
    logEvent("AUDIT_START","Read-only sensor/catalog comparison");
    for(uint16_t i=0;i<entryCount;++i)logEvent("AUDIT_RECORD","uid="+hexText(entries[i].uid,16)+" op="+String(entries[i].op)+" id="+String(entries[i].person)+" slot="+String(entries[i].slot)+" action="+actionText(entries[i]));
  }
  if(auditCatalogCount!=entryCount||memcmp(auditDigest,stateDigest,32)){
    logEvent("AUDIT_RETRY","Catalog changed during audit; restarting");auditRunning=false;return;
  }
  uint8_t bits[128];
  if(!readIndex(bits)){reportError();return;}
  for(uint16_t slot=auditCursor;slot<capacity;++slot)if(occupied(bits,slot)){
    uint16_t n;if(!loadTemplate(slot,templateData,n)){reportError();return;}
    uint8_t digest[32];hashBytes(templateData,n,digest);
    int listed=entryForSlot(slot),index=listed>=0?listed:findEntry(digest);
    String state=findLocalSlot(slot)>=0?"own_not_shared":listed>=0?(memcmp(digest,entries[listed].uid,16)?"shared_adjusted_by_sensor":"shared"):index<0?"unlisted":entries[index].op==2?"DELETED_BUT_PRESENT":"shared";
    logEvent("AUDIT_SLOT","slot="+String(slot)+" uid="+hexText(digest,16)+" state="+state);
    if(index>=0)auditSeen[index/8]|=1U<<(index%8);
    ++auditSlots;auditCursor=slot+1;return;
  }
  uint16_t missing=0,stale=0;
  for(uint16_t i=0;i<entryCount;++i){
    bool present=auditSeen[i/8]&(1U<<(i%8));
    if(entries[i].op==1&&!present){++missing;logEvent("AUDIT_MISSING","uid="+hexText(entries[i].uid,16)+" listed but absent from sensor");}
    if(entries[i].op==2&&present)++stale;
  }
  logEvent("AUDIT_COMPLETE","sensor_slots="+String(auditSlots)+" listed_missing="+String(missing)+" deleted_still_present="+String(stale));
  auditRequested=auditRunning=false;
}
// ---------- Publishing, and the number of a new person ----------
// Every terminal of the system in reach holds exactly this list.
bool holdersAgree(){
  for(const Peer &p:peers)if(systemPeer(p)&&millis()-p.seen<FRESH_WINDOW_MS&&memcmp(p.digest,stateDigest,32))return false;
  return true;
}
// Two prints took one number at the same moment: the one made later gives way.
bool losesNumber(int mine){
  for(uint16_t i=0;i<entryCount;++i){
    const Entry &o=entries[i];
    if(o.op!=1||o.person!=entries[mine].person||o.group==entries[mine].group)continue;
    if(o.version<entries[mine].version||(o.version==entries[mine].version&&memcmp(o.uid,entries[mine].uid,16)<0))return true;
  }
  return false;
}
// A new person's prints given another number: the first one and any further finger
// enrolled with it (same group) move together.
bool moveGroup(int mine,uint16_t id){
  uint16_t person=entries[mine].person;uint32_t group=entries[mine].group;
  uint8_t uids[MAX_ID_PRINTS][16];uint8_t n=0;
  for(uint16_t i=0;i<entryCount&&n<MAX_ID_PRINTS;++i)if(entries[i].op==1&&entries[i].person==person&&entries[i].group==group)memcpy(uids[n++],entries[i].uid,16);
  for(uint8_t i=0;i<n;++i){int at=findEntry(uids[i]);if(at<0||!reissue(at,id,group,nullptr,0))return false;}
  return true;
}
// A number counts as final when nobody else holds it and the others have the print.
void serviceTentative(){
  if(!tentCount)return;
  if(LittleFS.exists("/at-pending")||LittleFS.exists("/at-clear"))return;
  bool agreed=!heldChanges&&holdersAgree();
  for(int i=tentCount-1;i>=0;--i){
    int mine=findEntry(tentUids[i]);
    if(mine<0||entries[mine].op!=1){dropTentative(i);continue;}
    uint16_t person=entries[mine].person;
    if(idConflict(person)){
      if(!losesNumber(mine))continue; // The other print moves, not this one.
      uint16_t id=nextFreeID();if(!id)continue;
      logEvent("ID_MOVED","ID "+String(person)+" was taken at the same moment; this print is now ID "+String(id));
      if(moveGroup(mine,id))kickPeers();
      return; // The catalog changed: look again next time.
    }
    if(agreed)dropTentative(i);
  }
}
// Changes are never kept back: with no screen open and nothing half done they go out.
void serviceAutoPublish(){
  if(memberState!=2)return;
  serviceTentative();
  if(!heldChanges||localSessionOpen||sessionFromBoot||LittleFS.exists("/at-clear")||LittleFS.exists("/at-pending"))return;
  if(persistHold(false))kickPeers();
}
// Publishes what was just stored and waits until the others hold it.
bool publishAndWait(bool &final){
  final=false;
  if(!persistHold(false))return false;
  kickPeers();
  uint32_t started=millis(),beat=0;catchingUp=true;
  while(millis()-started<ENROLL_CONFIRM_MS){
    esp_task_wdt_reset();
    if(millis()-beat>=500){bridgeHeartbeat();beat=millis();}
    tickPeerNetwork();serviceTentative();
    if(!tentCount&&holdersAgree()&&!LittleFS.exists("/at-pending")){final=true;break;}
    pauseMs(5);
  }
  catchingUp=false;
  if(!final){
    String who;for(const Peer &p:peers)if(systemPeer(p)&&millis()-p.seen<FRESH_WINDOW_MS&&memcmp(p.digest,stateDigest,32))who+=String(p.label)+" ";
    logEvent("ENROLL_UNCONFIRMED","waiting for: "+who+(tentCount?"(numbers not final)":"")+(heldChanges?" (changes held)":""));
  }
  return true;
}
// ---------- What the Mega shows ----------
const char *setupState(){
  if(!labelOK(deviceID))return "LABEL";
  if(oldData)return "OLDDATA";
  if(!fsReady||!catalogReady)return "FAULT";
  if(memberState==1){
    if(setAsideCount)return "STUCK";
    if(!connected)return "SENSOR";
    if(!inventoryAdopted)return "READING";
    bool source=false,sending=false;
    for(const Peer &p:peers)if(systemPeer(p)&&p.ready&&p.compatible&&millis()-p.seen<30000){
      source=true;if(!peerHeld(p)||!memcmp(p.digest,stateDigest,32))sending=true;
    }
    if(!source)return "WAITSRC";
    if(!sending)return "HELD";
    return localCount?"FOREIGN":"COPYING";
  }
  if(!networkReady||WiFi.status()!=WL_CONNECTED)return "WIFI";
  if(!connected)return "SENSOR";
  if(!inventoryAdopted)return settings.getBool("inventoried",false)?"READING":"WIPING";
  bool several;uint64_t fleet=visibleFleet(several);
  if(several)return "TWOSYS";
  if(fleet){
    if(!settings.getBool("takelabel",false)&&labelUsed(fleet))return "LABELUSED";
    bool compatible=false,ready=false;
    for(const Peer &p:peers)if(visibleMember(p)&&p.fleet==fleet){compatible=compatible||p.compatible;ready=ready||p.ready;}
    return !compatible?"MISMATCH":!ready?"PEERWAIT":"SEARCH";
  }
  if(keyMismatchSeen())return "KEY";
  // Searching other subnets: the share done, in steps of 5 so the screen is not redrawn too often.
  if(scanning){static char text[10];snprintf(text,sizeof(text),"SCAN %u",unsigned(scanPercent()/5*5));return text;}
  return scanDone&&millis()-networkSince>=FOUND_WAIT_MS?"NONE":"SEARCH";
}
// For the keypad's header: "@PEERS <in reach> <known> <labels>". In reach: this terminal
// and those of its system heard lately; known: those and the other members on its list.
// After a label, '*': its records differ from ours just now (copying, or an update on its
// way); '?': a member not heard just now.
bool peerInReach(const Peer &p){return p.used&&sameSystem(p)&&p.member&&millis()-p.seen<30000;}
void sortTags(char (*tags)[4],uint8_t from,uint8_t to){
  for(uint8_t a=from+1;a<to;++a)for(uint8_t b=a;b>from&&strcmp(tags[b-1],tags[b])>0;--b){char t[4];memcpy(t,tags[b],4);memcpy(tags[b],tags[b-1],4);memcpy(tags[b-1],t,4);}
}
String peersLine(){
  if(!fleetID)return "@PEERS 0 0";
  char tags[MAX_TERMINALS][4];uint8_t n=0,reach=1,away=0;
  snprintf(tags[n++],sizeof(tags[0]),"%s",deviceID.c_str());
  for(const Peer &p:peers)if(peerInReach(p)){
    ++reach;
    if(n<MAX_TERMINALS)snprintf(tags[n++],sizeof(tags[0]),"%.2s%s",p.label,p.member!=2||memcmp(p.digest,stateDigest,32)?"*":"");
  }
  sortTags(tags,0,n);uint8_t firstAway=n;
  for(const Member &m:roster)if(m.used){
    int k=findPeer(m.id);if(k>=0&&peerInReach(peers[k]))continue;
    ++away;
    if(n<MAX_TERMINALS)snprintf(tags[n++],sizeof(tags[0]),"%.2s?",m.label);
  }
  sortTags(tags,firstAway,n);
  String line="@PEERS "+String(reach)+" "+String(reach+away);
  for(uint8_t i=0;i<n&&line.length()<=96;++i){line+=' ';line+=tags[i];} // The Mega reads lines of up to 119 characters.
  return line;
}
void reportSetupState(){
  if(!guidedSetupUI)return;
  // Only on change or now and then: the Mega serial buffer holds just 64 bytes.
  static String sentID,sentInfo,sentState,sentPeers;static uint32_t sentAt=0,infoAt=0,stateAt=0,peersAt=0;
  static int sentHeld=-1;
  if(sentID!=deviceID||millis()-sentAt>10000){Serial2.println("@ID "+deviceID);Serial2.println(String("@VER ")+SHORT_VERSION);sentID=deviceID;sentAt=millis();sentHeld=-1;}
  bool member=memberState==2;
  if(member&&sentHeld!=int(heldChanges)){Serial2.println(heldChanges?"@HELD 1":"@HELD 0");sentHeld=heldChanges;}
  // Own prints, the ID needing an administrator, and whether own prints may
  // clock before the terminal is a member.
  bool usable=catalogReady&&inventoryAdopted;
  String info="@INFO "+String(localCount)+" "+String(usable?idToCheck():0)+" "+String(!member&&usable&&localsMapped()?1:0);
  if(info!=sentInfo||millis()-infoAt>10000){Serial2.println(info);sentInfo=info;infoAt=millis();}
  String terminals=peersLine();
  if(terminals!=sentPeers||millis()-peersAt>10000){Serial2.println(terminals);sentPeers=terminals;peersAt=millis();}
  if(member)return;
  String state=setupState();
  if(state!=sentState||millis()-stateAt>2000){Serial2.println("@SETUP "+state);sentState=state;stateAt=millis();}
}
bool cancelLocalSession();
bool resetPending=false;uint32_t resetStarted=0; // A keypad reset waits for its reply to go out.
void serviceTerminalSync(){
  if(resetPending&&millis()-resetStarted>1500){Serial.println("RESET restarting as a new unit");delay(100);ESP.restart();} // The keypad's reply has gone out.
  serviceWindow=true;localService=false;enrollState=0;
  // An idle poll means the keypad is back on its home screen: no enrollment screen is
  // open, from before a restart or left without sending. Anything enrolled goes out.
  if((sessionFromBoot||localSessionOpen)&&fsReady&&cancelLocalSession())sessionFromBoot=false;
  if(initialSyncUIReady)Serial2.println(memberState!=2?"@JOIN 1":"@JOIN 0");
  if(prepareSensor()){
    if(initialSyncNoticePending){notice(initialSyncUIReady?"JOINED":"UPDATED");initialSyncNoticePending=false;incomingPopup=false;}
    tickPeerNetwork();noteCompany();serviceAutoPublish();
    if(catalogReady&&!LittleFS.exists("/at-pending")&&!guardSwapped){
      serviceSameFinger();
      if(!LittleFS.exists("/at-clear")){if(memberState==2&&!heldChanges&&!guardActive)serviceRetirement();}
    }
    serviceSensorAudit();
    if(incomingPopup&&incomingBatchVerified()){notice("UPDATED");incomingPopup=false;}
    if(sendRequested&&!heldChanges&&memberState==2){
      uint8_t known=0,pending=0,blocked=0;
      for(const Peer &p:peers)if(systemPeer(p)){++known;if(!p.ready||!p.compatible)++blocked;if(!p.ready||!p.compatible||millis()-p.seen>30000||memcmp(p.digest,stateDigest,32)||p.awaitingVerification)++pending;}
      if(known&&!pending&&!LittleFS.exists("/at-pending")){
        notice("SENT");sendRequested=false;settings.putBool("sending",false);
      }else{
        static uint32_t lastNotice=0;
        if(millis()-lastNotice>5000){lastNotice=millis();notice(blocked?"BLOCKED":known?"PENDING":"WAITING");}
      }
    }
  }else{
    reportError();
    static uint32_t faultNotice=0;
    if(guidedSetupUI&&memberState==2&&(!fsReady||!catalogReady)&&(!faultNotice||millis()-faultNotice>600000)){faultNotice=nonzeroTimestamp(millis());notice("FAULT");}
    // A read-only audit must stay available when setup is blocked.
    if(fsReady&&catalogReady&&connected&&auditRequested)serviceSensorAudit();
  }
  // A terminal with older firmware nearby cannot take part: say so, now and then.
  static uint32_t oldNotice=0;
  if(oldUnitAt&&millis()-oldUnitAt<60000&&(!oldNotice||millis()-oldNotice>600000)){oldNotice=nonzeroTimestamp(millis());notice("OLDFW");}
  reportSetupState();
  serviceWindow=false;
}
// Hold state from before the current enrollment screen, so that leaving it
// without a change does not leave publication paused.
bool cancelLocalSession(){
  if(!localSessionOpen)return true;
  if(!persistHold(holdBeforeSession))return false;
  setSession(false);batchCount=0;
  if(tentCount)logEvent("BATCH_RELEASED",String(tentCount)+" new print(s) not sent at the keypad; they go out by themselves");
  if(!heldChanges){for(Peer &p:peers)if(p.used)p.attempt=0;lastHello=millis()-6000;}
  return true;
}
// ---------- Keypad requests ----------
String word2(const String &args,uint8_t at){
  int start=0;
  for(uint8_t i=0;i<at;++i){start=args.indexOf(' ',start);if(start<0)return "";++start;}
  int end=args.indexOf(' ',start);
  return args.substring(start,end<0?args.length():end);
}
bool wholeNumber(const String &s,long &value){
  if(!s.length()||s.length()>5)return false;
  for(size_t i=0;i<s.length();++i)if(!isDigit(s[i]))return false;
  value=s.toInt();return true;
}
bool numberArgument(const String &args,uint8_t at,long low,long high,long &value){
  return wholeNumber(word2(args,at),value)&&value>=low&&value<=high;
}
// The last slot checked at the keypad: only that one may be posted.
int peekedSlot=-1;uint32_t peekedAt=0;
void replyWho(uint16_t slot,uint16_t id,uint8_t state,uint16_t other){
  Serial2.println("@WHO "+String(slot)+" "+String(id)+" "+String(state)+" "+String(other));
}
// States: 0 unknown, 1 shared fine, 2 shared ID used twice, 3 replaced print,
// 4 own print waiting for an answer, 5 own print without ID, 6 own print fine,
// 7 own print whose ID is used twice, 8 one finger with two IDs, 10 own print
// whose finger was deleted under another ID.
bool describeSlot(uint16_t slot){
  uint16_t person,twin=0;ClockResult result=resolveSlot(slot,person,&twin);
  int own=findLocalSlot(slot);
  if(own>=0&&!(findEntry(locals[own].uid)>=0&&entries[findEntry(locals[own].uid)].op==1)){
    bool held=locals[own].flags&LOCAL_HELD;
    bool orphan=locals[own].flags&LOCAL_ORPHAN;
    if(twin&&(!held||orphan)){replyWho(slot,person,8,twin);return true;}
    if(orphan){replyWho(slot,person,10,0);return true;}
    if(!person){replyWho(slot,0,5,0);return true;}
    if(result==CLOCK_OK){replyWho(slot,person,6,0);return true;}
    if(!localNeedsAnswer(locals[own])){replyWho(slot,person,7,0);return true;}
    int other=twin?int(twin):personLive(person)?0:searchOtherIds(slot,person);
    if(other<0)return false;
    replyWho(slot,person,4,other);return true;
  }
  if(twin){replyWho(slot,person,8,twin);return true;}
  if(!person){replyWho(slot,0,0,0);return true;}
  if(result==CLOCK_OK){replyWho(slot,person,1,0);return true;}
  if(!idConflict(person)){replyWho(slot,person,3,0);return true;}
  const uint8_t *uid=uidAt(slot); // 1: the sensor says another print of this ID is the same finger.
  replyWho(slot,person,2,uid&&sameFinger(uid,person).entry>=0);return true;
}
// The same without reading the sensor: 0 unknown, 1 shared, 2 shared ID to check,
// 4 own print held, 5 own without ID, 6 own with ID, 7 own ID to check,
// 8 one finger with two IDs.
uint8_t quickState(uint16_t slot,uint16_t &person,uint16_t &other){
  ClockResult result=resolveSlot(slot,person,&other);
  int own=findLocalSlot(slot);
  if(own>=0){int same=findEntry(locals[own].uid);if(same>=0&&entries[same].op==1)own=-1;}
  if(own>=0&&(locals[own].flags&LOCAL_HELD))return 4;
  if(other)return 8;
  if(own>=0)return !person?5:result==CLOCK_OK?6:7;
  if(!person)return 0;
  return result==CLOCK_OK?1:2;
}
// The ID of one slot, or of the next occupied slot after a given one (state 9: no more).
bool showSlot(const String &verb,const String &args){
  if(!fsReady||!catalogReady)return fail("Sync storage unavailable");
  long slot=-1;
  if(verb=="LOCAL_PEEK"){
    if(!numberArgument(args,0,0,MAX_SLOTS-1,slot))return fail("Invalid slot");
    peekedSlot=-1;
    if(!sensorTrusted())return false;
    if(sensorUntrusted(slot)){replyWho(slot,0,11,0);return true;}
    peekedSlot=slot;peekedAt=millis();
  }else{
    long after=args.toInt();
    for(uint16_t i=0;i<localCount;++i){long s=locals[i].slot;if(s>after&&(slot<0||s<slot))slot=s;}
    for(uint16_t i=0;i<entryCount;++i){long s=entries[i].slot;if(entries[i].op==1&&s<MAX_SLOTS&&s>after&&(slot<0||s<slot))slot=s;}
    if(slot<0){replyWho(0,0,9,0);return true;}
  }
  uint16_t person,other;uint8_t state=quickState(slot,person,other);
  if(verb=="LOCAL_PEEK")logEvent("FINGER","slot="+String(slot)+(person?" ID="+String(person):String(" has no ID"))+(other?" and ID="+String(other):String("")));
  replyWho(slot,person,state,other);return true;
}
// Every slot here that holds this finger, with the ID each one carries (0: none).
bool showFinger(const String &args){
  if(!fsReady||!catalogReady)return fail("Sync storage unavailable");
  long slot=-1;if(!numberArgument(args,0,0,MAX_SLOTS-1,slot))return fail("Invalid slot");
  uint16_t shown[4]={uint16_t(slot)};uint8_t count=1;
  const uint8_t *uid=uidAt(slot);
  for(uint16_t i=0;uid&&i<twinCount&&count<4;++i){
    const uint8_t *partner=partnerOf(i,uid);uint16_t person,place;int entry;
    if(!partner||!numberOf(partner,person,entry,place))continue;
    bool listed=false;for(uint8_t k=0;k<count;++k)listed=listed||shown[k]==place;
    if(!listed)shown[count++]=place;
  }
  for(uint8_t k=0;k<count;++k){
    uint16_t person;resolvePrint(shown[k],person);
    Serial2.println("@COPY "+String(shown[k])+" "+String(person));
    logEvent("FINGER_HAS","slot="+String(shown[k])+(person?" ID="+String(person):String(" no ID")));
  }
  return true;
}
bool runTerminalCommand(const String &line){
  int split=line.indexOf(' ');
  String verb=split<0?line:line.substring(0,split),args=split<0?String(""):line.substring(split+1);
  long first=0,second=0;
  if(verb=="LOCAL_PEEK"||verb=="LOCAL_LIST")return showSlot(verb,args);
  if(verb=="LOCAL_FINGER")return showFinger(args);
  if(verb=="LOCAL_FIRST"){
    if(!fsReady||!catalogReady)return fail("Sync storage unavailable");
    if(!connected&&!probe())return false;
    if(!inventoryAdopted&&!catalogOwnPrints(false))return false;
    // The keypad may skip the search of the other subnets, for the very first terminal.
    if(args=="SKIPSCAN"&&!memberState){stopScan("skipped at the keypad");scanDone=true;}
    return foundSystem();
  }
  if(verb=="LOCAL_RETRY")return retryCopy();
  if(verb=="LOCAL_FINISH")return finishCopy();
  if(verb=="LOCAL_CANCEL")return cancelLocalSession();
  if(verb=="LOCAL_RESETINFO"){
    // How many prints might exist nowhere else if this unit is reset: its own unshared ones, and
    // the shared ones too when no other terminal is in reach or changes are still unsent.
    uint16_t only=localCount,live=0;
    for(uint16_t i=0;i<entryCount;++i)if(entries[i].op==1)++live;
    bool others=false;
    if(memberState==2){tickPeerDiscovery();noteCompany();for(const Peer &p:peers)if(systemPeer(p)&&millis()-p.seen<FRESH_WINDOW_MS)others=true;}
    if(memberState==2&&(!others||heldChanges))only+=live;
    Serial2.println("@RESET "+String(only));return true;
  }
  if(verb=="LOCAL_RESET"){
    // A reset is the clean install of an upload, without uploading: dropping the build stamp makes the
    // next start erase the storage and the settings and clear the sensor, then join like a new unit.
    if(!settings.remove("stamp"))return fail("Cannot start the reset");
    logEvent("RESET_REQUESTED","this unit restarts as a new one: memory erased, sensor cleared");
    resetStarted=millis();resetPending=true;
    return true;
  }
  bool session=verb=="LOCAL_BEGIN"||verb=="LOCAL_ENROLL"||verb=="LOCAL_DELETE_ID"||verb=="LOCAL_CLEAR";
  bool memberOnly=session||verb=="LOCAL_FREE"||verb=="LOCAL_CHECK"||verb=="LOCAL_MERGE"||verb=="LOCAL_RENUMBER"||verb=="LOCAL_SEND";
  if(memberOnly&&memberState!=2){notice("NOTMEMBER");return fail("This unit is not a member of a system yet");}
  if(verb=="LOCAL_SEND"){
    // The end of an enrollment batch: send it now and wait until the others hold it.
    // "@MOVED <was> <now>" for a new person whose number had to change, then "@SENT <1 all, 0 not yet>".
    bool final=false;
    if(!publishAndWait(final))return false;
    for(uint8_t i=0;i<batchCount;++i){
      int at=findEntry(batchUids[i]);
      if(at>=0&&entries[at].op==1&&entries[at].person!=batchFirst[i])Serial2.println("@MOVED "+String(batchFirst[i])+" "+String(entries[at].person));
    }
    logEvent("BATCH_SENT",String(batchCount)+" new person(s); "+(final?"all terminals hold them":"still on their way to some terminals"));
    batchCount=0;setSession(false);
    Serial2.println(final?"@SENT 1":"@SENT 0");
    return true;
  }
  bool heldBefore=heldChanges;
  // Hold publication before recovering sensor-only changes, including after an
  // ESP restart. The Mega only opens its bridge for an explicit local request.
  if(session&&!persistHold(true))return false;
  if(verb=="LOCAL_BEGIN"){
    // The Mega sends LOCAL_CANCEL if the user leaves without enrolling.
    if(!localSessionOpen){holdBeforeSession=heldBefore;setSession(true);}
    sessionFromBoot=false;
  }
  if(!prepareSensor())return false;
  if(guardSwapped){notice("SENSOR");return fail("A replaced sensor is being rebuilt; try again soon");}
  // Finish an incoming update now rather than refusing the keypad request.
  if(LittleFS.exists("/at-pending")&&!(recoverPending(false)&&!LittleFS.exists("/at-pending")))return false;
  if(!inventoryAdopted&&!catalogOwnPrints(false))return false;
  if(LittleFS.exists("/at-clear")&&verb!="LOCAL_CLEAR"){notice("BUSY");return fail("A deletion is still being completed; try again shortly");}
  bool ok=false;
  if(verb=="LOCAL_BEGIN"){
    if(storageFull()){notice("FULL");return fail("The system is full");}
    // A batch has a limit; leaving the screen sends it, then more can be enrolled.
    if(tentCount>=MAX_TENTATIVE){notice("BATCHFULL");return fail("The batch is full; send it first");}
    tickPeerDiscovery();noteCompany();
    if(alone()&&args!="ANYWAY"){notice("ALONE");return fail("No other terminal of the system is in reach");}
    return requireFresh();
  }
  if(verb=="LOCAL_FREE"){
    // The numbers of people deleted one by one (not by wiping everything), lowest first.
    if(!requireFresh())return false;
    uint16_t ids[MAX_FREE_LIST];uint8_t n=freedIDs(ids,MAX_FREE_LIST);
    String line="@FREE "+String(nextFreeID())+" "+String(n);
    for(uint8_t i=0;i<n;++i)line+=" "+String(ids[i]);
    Serial2.println(line);return true;
  }
  if(verb=="LOCAL_CHECK"){
    if(!numberArgument(args,0,1,65535,first))return fail("Invalid ID number");
    if(!requireFresh())return false;
    if(idConflict(first)){notice("CHECKID");return fail("That ID needs checking before it can be used");}
    Serial2.println(idInUse(first,-1)?"@USED 1":"@USED 0");return true;
  }
  if(verb=="LOCAL_ENROLL"){
    // A new person gets the next number; another finger of one is given its number.
    if(!numberArgument(args,0,1,MAX_SLOTS-1,first))return fail("Invalid enrollment request");
    bool add=word2(args,2)=="ADD",reuse=word2(args,2)=="NEW"; // NEW: a number freed by a deletion
    if((add||reuse)&&!numberArgument(args,1,1,65535,second))return fail("Invalid enrollment request");
    ok=requireFresh();
    if(ok&&reuse&&idInUse(second,-1)){notice("USED");;ok=fail("That ID number is in use");;}
    if(ok&&reuse&&!reusableID(second))ok=fail("That ID number was not deleted one by one");
    if(ok&&!add&&!reuse){second=nextFreeID();if(!second)ok=fail("No ID number is left");}
    ok=ok&&registerEnrollment(first,second,add);
    if(ok){
      int at=entryForSlot(first);
      if(at<0)ok=fail("The new print has no record");
      else{
        // Kept here, not sent: the batch goes out with LOCAL_SEND, or by itself once the
        // keypad is back on its home screen. Its number is final once sent.
        if(!add){
          addTentative(entries[at].uid);
          if(batchCount<MAX_TENTATIVE){memcpy(batchUids[batchCount],entries[at].uid,16);batchFirst[batchCount++]=entries[at].person;}
        }
        Serial2.println("@PERSON "+String(entries[at].person)+" 0");
      }
    }
    return ok; // The session stays open for the next person of the batch.
  }else if(verb=="LOCAL_DELETE_ID"){
    if(!numberArgument(args,0,1,65535,first))return fail("Invalid ID number");
    if(personLive(first))ok=beginClearBatch(first)&&resumeClearBatch(false);
    else if(localUses(first,-1)){ok=unmapLocals(first,true);if(ok)notice("UNMAPPED");}
    else{notice("NOID");return fail("No person has that ID number");}
  }else if(verb=="LOCAL_CLEAR"){
    ok=beginClearBatch(0)&&resumeClearBatch(false);
  }else if(verb=="LOCAL_WHO"){
    if(!numberArgument(args,0,0,MAX_SLOTS-1,first))return fail("Invalid slot");
    return describeSlot(first);
  }else if(verb=="LOCAL_ALSO"){
    if(!numberArgument(args,0,1,65535,first))return fail("Invalid ID number");
    Serial2.println("@ALSO "+String(alsoNumbered(first)));return true;
  }else if(verb=="LOCAL_ONEID"){
    if(!numberArgument(args,0,0,MAX_SLOTS-1,first)||!numberArgument(args,1,1,65535,second))return fail("Invalid slot or ID number");
    if(memberState==2&&!requireFresh())return false;
    ok=oneIdAt(first,second);if(ok)lastHello=millis()-6000;return ok;
  }else if(verb=="LOCAL_MERGE"){
    if(!numberArgument(args,0,0,MAX_SLOTS-1,first))return fail("Invalid slot");
    ok=mergeIdAt(first);if(ok)lastHello=millis()-6000;return ok;
  }else if(verb=="LOCAL_RENUMBER"){
    if(!numberArgument(args,0,0,MAX_SLOTS-1,first)||!numberArgument(args,1,1,65535,second))return fail("Invalid slot or ID number");
    ok=requireFresh()&&renumberAt(first,second,word2(args,2)=="ADD");if(ok)lastHello=millis()-6000;return ok;
  }else return fail("Unknown terminal command");
  // Deletions go out by themselves.
  if(ok&&(verb=="LOCAL_DELETE_ID"||verb=="LOCAL_CLEAR")){
    ok=persistHold(false)&&settings.putBool("sending",true)==1;
    if(ok){sendRequested=true;kickPeers();}
  }
  if(ok&&localSessionOpen)setSession(false);
  return ok;
}
bool handleTerminalCommand(const String &line){
  // Sent first in every poll, so a replaced Mega is noticed.
  if(line=="UI_CAPS INITIAL_SYNC"){initialSyncUIReady=true;guidedSetupUI=false;return true;}
  if(line=="UI_CAPS GUIDED_SETUP"){guidedSetupUI=true;return true;}
  if(!line.startsWith("LOCAL_"))return false;
  serviceWindow=true;localService=true;enrollState=0;
  bool ok=runTerminalCommand(line);
  if(!ok)reportError();
  Serial2.println(ok?"LOCAL_OK":"LOCAL_FAIL");
  localService=false;serviceWindow=false;return true;
}
// ---------- USB console ----------
void printStatus(){
  Serial.println(String("Firmware: ")+FIRMWARE_VERSION);
  Serial.println("Unit label: "+deviceID);
  Serial.println("Server: "+(serverOverride.length()?serverOverride:String("built-in")));
  Serial.println("Server address: "+describeServer());
  Serial.println("Sync identity: "+peerDeviceID);
  uint8_t id[8];put64(id,fleetID);
  Serial.println("System: "+(fleetID?hexText(id,8):String("none"))+"  membership: "+(memberState==2?"member":memberState==1?"joining":"none"));
  if(!memberState)Serial.println(String("Setup state: ")+setupState());
  Serial.println("Storage="+String(fsReady)+" catalog="+String(catalogReady)+" sensor="+String(connected)+" unsent="+String(heldChanges)+" delivery_pending="+String(sendRequested));
  Serial.println("Last error: "+lastError);
  Serial.println("Updates set aside="+String(setAsideCount)+(sensorFull?"  SENSOR FULL":""));
  Serial.println("Shared prints="+String(liveCount())+" of "+String(MAX_PEOPLE)+"  records="+String(entryCount));
  Serial.println("Own prints not shared="+String(localCount)+"  mapped="+String(localsMapped())+"  unmapped="+String(localCount-localsMapped())+"  held="+String(localsHeld()));
  for(uint16_t i=0;i<entryCount;++i)if(entries[i].op==1&&entries[i].slot<MAX_SLOTS)Serial.println("  slot "+String(entries[i].slot)+" -> ID "+String(entries[i].person)+" shared");
  for(uint16_t i=0;i<localCount;++i)Serial.println("  slot "+String(locals[i].slot)+(locals[i].id?" -> ID "+String(locals[i].id):String(" unmapped"))+(locals[i].flags&LOCAL_HELD?" HELD":localNeedsAnswer(locals[i])?" NEEDS CHECKING":""));
  for(uint16_t i=0;i<entryCount;++i){
    uint16_t person=entries[i].person;bool listed=false;
    for(uint16_t k=0;k<i;++k)if(entries[k].op==1&&entries[k].person==person)listed=true;
    if(entries[i].op==1&&person&&!listed&&idConflict(person))Serial.println("CONFLICT: ID "+String(person)+" was given out twice; resolve it at a terminal (# menu)");
  }
  for(uint16_t i=0;i<twinCount;++i){
    uint16_t a,b,sa,sb;int entry;
    if(numberOf(twins[i].a,a,entry,sa)&&numberOf(twins[i].b,b,entry,sb)&&a&&b&&a!=b)Serial.println("CONFLICT: one finger has ID "+String(a)+" (slot "+String(sa)+") and ID "+String(b)+" (slot "+String(sb)+"); check it at a terminal (# menu)");
  }
  Serial.println("Network IP="+WiFi.localIP().toString()+" mask="+WiFi.subnetMask().toString()+" wifi="+String(WiFi.status()));
  uint8_t trying=0;for(const Probe &q:probes)if(probeLive(q))++trying;
  ScanRange ranges[MAX_SCAN_RANGES];uint8_t rangeCount=0;currentRanges(ranges,rangeCount);
  String range;for(uint8_t i=0;i<rangeCount;++i){if(i)range+=",";range+=rangeText(ranges[i]);}
  String scan="not run";
  if(scanning)scan="running, "+String(scanPercent())+"% after "+String((millis()-scanStarted)/1000)+" s, "+String(scanSent)+" packets";
  else if(scanEnded)scan="last ended "+String((millis()-scanEnded)/1000)+" s ago";
  Serial.println("Members known="+String(rosterSize())+" missing="+String(missingMembers())+"  addresses being tried="+String(trying)+"  search="+scan+"  range="+range);
  for(const Member &m:roster)if(m.used){
    String heard="not heard since start";
    if(m.heard)heard="heard "+String((millis()-m.heard)/1000)+" s ago";
    Serial.println("  member "+String(m.label)+" ESP-"+hexText(m.id,6)+" last ip="+m.ip.toString()+(offSubnet(m.ip)?" (other subnet)":"")+" "+heard+(memberMissing(m)?" MISSING":""));
  }
  if(oldUnitAt)Serial.println("OLD FIRMWARE heard from "+oldUnitIP.toString()+" "+String((millis()-oldUnitAt)/1000)+" s ago: upload both boards of that terminal");
  uint8_t known=0;for(const Peer &p:peers)if(p.used)++known;
  Serial.println("Network limit="+String(MAX_TERMINALS)+" terminals; known peers="+String(known));
  for(const Peer &p:peers)if(p.used)Serial.println("Peer ESP-"+hexText(p.id,6)+" label="+String(p.label)+" ip="+p.ip.toString()+(offSubnet(p.ip)?" (other subnet)":"")+" member="+String(p.member)+" same_system="+String(sameSystem(p))+" ready="+String(p.ready)+" compatible="+String(p.compatible)+" unsent="+String(peerHeld(p))+" matching="+String(!memcmp(p.digest,stateDigest,32))+" age_ms="+String(millis()-p.seen));
}
void consoleLine(String line){
  line.trim();
  if(line.startsWith("SET_ID ")){
    String v=line.substring(7);v.trim();v.toUpperCase();
    if(labelOK(v)&&settings.putString("devid",v)==v.length()){deviceID=v;lastError="";Serial.println("Unit label saved: "+deviceID);}
    else Serial.println("Use SET_ID followed by a letter, or a letter and one more letter or digit.");
  }else if(line.startsWith("SET_SERVER ")){
    String v=line.substring(11);v.trim();
    if(v=="DEFAULT"){settings.remove("server");serverOverride="";Serial.println("Server reset to the built-in address.");}
    else if(v.startsWith("http://")&&v.length()<140&&v.indexOf(' ')<0&&v.indexOf('?')<0&&settings.putString("server",v)==v.length()){serverOverride=v;Serial.println("Server saved: "+v);}
    else Serial.println("Use SET_SERVER http://host:port/path, or SET_SERVER DEFAULT.");
  }else if(line=="FOUND_SYSTEM"){
    if(foundSystem())Serial.println("New system started on this unit.");else Serial.println("Not started: "+lastError);
  }else if(line=="SYNC_COMPACT"){
    retireAll=true;Serial.println("Retiring old deletion records");
  }else if(line=="LEAVE_SYSTEM"){
    if(!memberState)Serial.println("This unit belongs to no system.");
    else if(leaveSystem())Serial.println("Left the system. This unit is clean again: its sensor is emptied before it joins.");
    else Serial.println("Not left: "+lastError);
  }else if(line=="TAKE_LABEL"){
    settings.putBool("takelabel",true);Serial.println("This unit may now join although its label is in use (use only to replace a unit).");
  }else if(line=="SYNC_INIT"){
    // Explicit reset of ESP sync files, never the sensor, when they are unusable.
    if(fsReady&&!oldData){Serial.println("Sync storage is working; nothing done.");return;}
    if(!LittleFS.format()||!LittleFS.begin(false)){Serial.println("Sync storage initialization failed.");return;}
    const char *old[]={"joining","imported","joinstarted","hold","sending","session"};
    for(const char *key:old)settings.remove(key);
    settings.putUChar("schema",4);
    Serial.println("Sync storage initialized; sensor fingerprints preserved. Restarting.");delay(500);ESP.restart();
  }else if(line=="SYNC_RETRY_ASIDE"){
    retryCopy();Serial.println("Set-aside updates will be requested again.");
  }else if(line=="SYNC_AUDIT"){
    auditRequested=true;auditRunning=false;Serial.println("Sync audit queued; leave sensor idle.");
  }else if(line=="SCAN_NOW"){
    if(!networkReady)Serial.println("No Wi-Fi; try again once connected.");
    else if(scanning)Serial.println("A search is already running.");
    else{startScan(3);Serial.println("Searching the other subnets; SYNC_STATUS shows progress.");}
  }else if(line=="SCAN_STOP"){
    if(scanning){stopScan("stopped from USB");Serial.println("Search stopped.");}else Serial.println("No search is running.");
    if(!memberState)scanDone=true; // A new system may now be started here.
  }else if(line=="SCAN_RANGE"||line.startsWith("SCAN_RANGE ")){
    String v=line.substring(10);v.trim();ScanRange ranges[MAX_SCAN_RANGES];uint8_t count;
    if(v=="DEFAULT"){settings.remove("scanr");Serial.println("Search range: the /16 that holds this terminal's address.");}
    else if(v.length()&&parseRanges(v,ranges,count)&&settings.putString("scanr",v)==v.length())Serial.println("Search range saved: "+v);
    else{
      currentRanges(ranges,count);String now;for(uint8_t i=0;i<count;++i){if(i)now+=",";now+=rangeText(ranges[i]);}
      if(v.length())Serial.println("Use SCAN_RANGE 172.16.0.0/16 (up to 4, separated by commas, /16 to /30), or SCAN_RANGE DEFAULT.");
      Serial.println("Search range now: "+now);
    }
  }else if(line.startsWith("FORGET_MEMBER ")){
    String who=line.substring(14);who.trim();
    if(forgetMember(who))Serial.println("Forgotten: "+who+". It is no longer searched for (it comes back if heard again).");
    else Serial.println("No member with label or MAC "+who+"; SYNC_STATUS lists them.");
  }else if(line=="SYNC_STATUS"){
    printStatus();
  }else if(line.length())Serial.println("Unknown command.");
}
void serviceSyncConsole(){
  static String line;
  while(Serial.available()){
    char c=Serial.read();if(c=='\r')continue;
    if(c!='\n'){if(line.length()<160)line+=c;continue;}
    consoleLine(line);line="";
  }
}
