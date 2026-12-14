#pragma once
uint8_t txPlain[4600];
uint32_t lastHello = 0;
WiFiClient dashboardConnection;
uint32_t dashboardLastUse = 0;
WiFiClient outboundPeerConnection;
uint8_t outboundPeerID[6] = {};
IPAddress outboundPeerIP;
uint32_t peerRpcRequests = 0, peerSocketConnects = 0;
struct IncomingPeerStream {
  WiFiClient client;
  uint8_t id[6] = {};
  uint32_t lastUse = 0;
};
IncomingPeerStream incomingPeerStreams[MAX_INCOMING_PEER_STREAMS];
uint8_t nextPeerStream = 0;
bool preferRetainedPeerStream = true;
int syncPeer = -1;
uint8_t nextSyncPeer = 0;
uint32_t lastPeerLimitNotice = 0, lastForeignLog = 0, lastLabelLog = 0, lastKeyNotice = 0;
uint32_t networkSince = 0;
// Frame: "AT05" (1.2; "AT04" was 1.0 and 1.1), system ID (8), nonce (12), size (2), encrypted data, tag (16).
// The first 26 bytes are authenticated, so the system ID cannot be altered.
constexpr uint8_t FRAME_HEADER = 26;
uint64_t frameFleet = 0; // System ID of the last frame opened.
uint8_t localPeerReadiness() {
  return (fsReady?1:0) | (catalogReady?2:0) | (connected?4:0) |
    (heldChanges?8:0) | (inventoryAdopted?16:0) | (memberState!=2?32:0);
}
// Ready to take part. A terminal with unsent changes still receives.
bool localPeerReady() { return (localPeerReadiness()&23)==23; }
bool sameSystem(const Peer &p) { return fleetID && p.fleet == fleetID; }
bool systemPeer(const Peer &p) { return p.used && sameSystem(p) && p.member == 2; }
bool peerHeld(const Peer &p) { return p.readiness & 8; }
int findPeer(const uint8_t *id) { for (int i=0;i<MAX_PEERS;++i) if(peers[i].used&&!memcmp(peers[i].id,id,6))return i; return -1; }
// ---------- Terminals in other subnets ----------
// A broadcast stays inside its own subnet, which on a campus is often one building.
// Terminals elsewhere are sent the same beacon directly once their address is known:
// from their own beacons, from the peer lists terminals pass on, from the list of
// members kept across restarts, or from a scan of the campus addresses (further below).
// On a campus Wi-Fi a device changes subnet, and so address, whenever it moves to an
// access point of another subnet: addresses are never taken to be lasting.
constexpr uint32_t REMOTE_TTL_MS=600000UL; // Go on sending to an address this long after it was last heard.
constexpr uint32_t PEER_LIST_MS=30000UL;
// A member of the system not heard for MISSING_MS is searched for: at most after
// RESCAN_MIN_MS, then twice as long each time, up to RESCAN_MAX_MS, while one stays
// missing. One not heard for FORGET_MS of running time is dropped from the list.
constexpr uint32_t MISSING_MS=600000UL, FORGET_MS=7UL*24UL*3600000UL;
constexpr uint32_t RESCAN_MIN_MS=3600000UL, RESCAN_MAX_MS=86400000UL;
constexpr uint32_t SCAN_PACKET_MS=10; // 100 scan packets a second.
constexpr uint8_t MAX_PROBES=MAX_PEERS, MAX_SCAN_RANGES=4;
struct Probe { IPAddress ip; uint32_t added = 0; }; // An address to try, not yet heard from.
Probe probes[MAX_PROBES];
uint32_t lastPeerList = 0;
// A terminal heard with an older frame tag, i.e. older firmware (cannot take part).
uint32_t oldUnitAt = 0;
IPAddress oldUnitIP;
struct ScanRange { uint32_t base = 0; uint8_t prefix = 32; }; // Host byte order.
ScanRange scanRanges[MAX_SCAN_RANGES];
uint8_t scanRangeCount = 0;
// scanDone: a unit outside any system has finished its search of the other subnets.
bool scanning = false, scanDone = false;
// scanMissing: members missing when a search for them started; it ends when one is back.
uint8_t scanReason = 0, scanRange = 0, scanPhase = 0, scanPass = 0, rescans = 0, scanMissing = 0;
uint16_t scanHost = 0;
uint32_t scanStep = 0, scanMe = 0, scanMask = 0, scanClock = 0, scanStarted = 0, scanEnded = 0, scanSent = 0;
uint32_t scanBlocks = 0, scanBlocksDone = 0;
bool offSubnet(const IPAddress &ip) {
  uint32_t mask = WiFi.subnetMask();
  return uint32_t(ip) && (uint32_t(ip) & mask) != (uint32_t(WiFi.localIP()) & mask);
}
void addProbe(const IPAddress &ip) {
  if (!offSubnet(ip)) return; // Broadcasts reach this subnet.
  int free = -1;
  for (int i = 0; i < MAX_PROBES; ++i) {
    if (probes[i].added && probes[i].ip == ip) { probes[i].added = nonzeroTimestamp(millis()); return; }
    if (free < 0 && (!probes[i].added || millis() - probes[i].added >= REMOTE_TTL_MS)) free = i;
  }
  if (free >= 0) { probes[free].ip = ip; probes[free].added = nonzeroTimestamp(millis()); }
}
void dropProbe(const IPAddress &ip) { for (Probe &q : probes) if (q.added && q.ip == ip) q.added = 0; }
bool probeLive(const Probe &q) { return q.added && millis() - q.added < REMOTE_TTL_MS; }
// Gets the beacon directly: a terminal in another subnet of this system, or of any
// system while this unit has none, or one there still looking for a system.
bool directTarget(const Peer &p) {
  return p.used && millis() - p.seen < REMOTE_TTL_MS && offSubnet(p.ip) && (!fleetID || !p.fleet || sameSystem(p));
}
// The next peer list goes out in about a second.
void peerListSoon() { lastPeerList = millis() - PEER_LIST_MS + 1000; }
// ---------- The members of this system ----------
// Every other terminal of the system ever heard, with its label and last address, kept
// across restarts ("roster") and passed on in the peer lists. Two groups of terminals
// that lose each other's addresses therefore still know someone is missing, and search.
constexpr uint8_t ROSTER_BYTES = 12; // Saved: MAC (6), IPv4 address (4), label (2).
struct Member {
  bool used = false, dated = false;
  uint8_t id[6] = {};
  IPAddress ip;
  char label[3] = {};
  // heard: when last heard directly (0: not since this start). known: when its address
  // was last known to be right, here or by another terminal (dated: known is set).
  uint32_t heard = 0, known = 0;
};
Member roster[MAX_PEERS];
bool rosterDirty = false;
uint32_t rosterSaved = 0;
int findMember(const uint8_t *id) { for (int i = 0; i < MAX_PEERS; ++i) if (roster[i].used && !memcmp(roster[i].id,id,6)) return i; return -1; }
bool memberMissing(const Member &m) {
  return m.used && (m.heard ? millis() - m.heard >= MISSING_MS : millis() - networkSince >= MISSING_MS);
}
uint8_t missingMembers() { uint8_t n = 0; for (const Member &m : roster) if (memberMissing(m)) ++n; return n; }
uint8_t rosterSize() { uint8_t n = 0; for (const Member &m : roster) if (m.used) ++n; return n; }
// The entry of this terminal, made if new. nullptr when the list is full of members heard lately.
Member *rosterEntry(const uint8_t *id) {
  int i = findMember(id); if (i >= 0) return &roster[i];
  int spot = -1;
  for (int k = 0; k < MAX_PEERS && spot < 0; ++k) if (!roster[k].used) spot = k;
  for (int k = 0; k < MAX_PEERS && spot < 0; ++k) if (memberMissing(roster[k])) spot = k;
  if (spot < 0) return nullptr;
  roster[spot] = Member(); roster[spot].used = true; memcpy(roster[spot].id,id,6); rosterDirty = true;
  return &roster[spot];
}
// A member of this system was heard directly.
void heardMember(const Peer &p) {
  Member *m = rosterEntry(p.id); if (!m) return;
  bool back = memberMissing(*m);
  if (!(m->ip == p.ip) || strncmp(m->label,p.label,2)) { m->ip = p.ip; memcpy(m->label,p.label,2); m->label[2] = 0; rosterDirty = true; }
  m->heard = m->known = nonzeroTimestamp(millis()); m->dated = true;
  if (back) { rescans = 0; logEvent("MEMBER_BACK","label=" + String(m->label) + " ip=" + p.ip.toString()); }
  // A unit that took this label over (TAKE_LABEL) replaces the old one, once that one is missing.
  for (Member &o : roster) if (&o != m && o.used && o.label[0] && !strncmp(o.label,m->label,2) && memberMissing(o)) {
    logEvent("MEMBER_REPLACED","label=" + String(o.label) + " old=ESP-" + hexText(o.id,6)); o = Member(); rosterDirty = true;
  }
}
void saveRoster() {
  uint8_t data[MAX_PEERS * ROSTER_BYTES]; size_t n = 0;
  for (const Member &m : roster) if (m.used) {
    memcpy(data + n,m.id,6); for (uint8_t i = 0; i < 4; ++i) data[n + 6 + i] = m.ip[i];
    data[n + 10] = m.label[0]; data[n + 11] = m.label[1]; n += ROSTER_BYTES;
  }
  if (n) settings.putBytes("roster",data,n); else settings.remove("roster");
  rosterDirty = false; rosterSaved = millis();
}
void loadRoster() {
  for (Member &m : roster) m = Member();
  if (!settings.isKey("roster")) return;
  uint8_t data[MAX_PEERS * ROSTER_BYTES]; size_t n = settings.getBytes("roster",data,sizeof(data));
  for (size_t at = 0, k = 0; at + ROSTER_BYTES <= n && k < MAX_PEERS; at += ROSTER_BYTES, ++k) {
    Member &m = roster[k]; m.used = true; memcpy(m.id,data + at,6);
    m.ip = IPAddress(data[at + 6],data[at + 7],data[at + 8],data[at + 9]);
    m.label[0] = data[at + 10]; m.label[1] = data[at + 11];
  }
}
void clearRoster() { for (Member &m : roster) m = Member(); settings.remove("roster"); rosterDirty = false; }
// Drops members gone for a week of running time; saves changes, at most once a minute.
void tickRoster() {
  for (Member &m : roster) if (m.used && (m.heard ? millis() - m.heard : millis()) >= FORGET_MS) {
    logEvent("MEMBER_FORGOTTEN","label=" + String(m.label) + " ESP-" + hexText(m.id,6) + "; not heard for 7 days");
    m = Member(); rosterDirty = true;
  }
  if (rosterDirty && millis() - rosterSaved >= 60000UL) saveRoster();
}
// USB: forget a member by label or MAC, e.g. a unit taken out of service.
bool forgetMember(const String &who) {
  bool done = false;
  for (Member &m : roster) if (m.used && (who.equalsIgnoreCase(m.label) || who.equalsIgnoreCase(hexText(m.id,6)))) { m = Member(); done = true; }
  if (done) saveRoster();
  return done;
}
void foreignLog(const uint8_t *id, const String &why) {
  if (lastForeignLog && millis()-lastForeignLog < 60000) return;
  lastForeignLog = nonzeroTimestamp(millis());
  logEvent("FOREIGN_PEER","from=ESP-"+hexText(id,6)+" "+why+"; nothing accepted");
}
uint16_t makeFrame(uint8_t type, const uint8_t *requestID, const uint8_t *data, uint16_t n) {
  uint16_t size = 15 + n;
  if (size > sizeof(txPlain)) return 0;
  txPlain[0] = type; memcpy(txPlain + 1, requestID, 8); memcpy(txPlain + 9, selfID, 6);
  if (n) memcpy(txPlain + 15, data, n);
  memcpy(cipherBuffer, "AT05", 4); put64(cipherBuffer + 4, fleetID); esp_fill_random(cipherBuffer + 12, 12); put16(cipherBuffer + 24, size);
  mbedtls_gcm_context ctx; mbedtls_gcm_init(&ctx);
  int result = mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, GROUP_KEY, 256);
  if (!result) result = mbedtls_gcm_crypt_and_tag(&ctx, MBEDTLS_GCM_ENCRYPT, size, cipherBuffer + 12, 12, cipherBuffer, FRAME_HEADER, txPlain, cipherBuffer + FRAME_HEADER, 16, cipherBuffer + FRAME_HEADER + size);
  mbedtls_gcm_free(&ctx); return result ? 0 : size + FRAME_HEADER + 16;
}
bool openFrame(uint16_t bytes) {
  if (bytes < FRAME_HEADER + 31 || memcmp(cipherBuffer, "AT05", 4)) return fail("Invalid peer frame");
  uint16_t n = be16(cipherBuffer + 24);
  if (n < 15 || n > sizeof(ioBuffer) || bytes != n + FRAME_HEADER + 16) return fail("Invalid peer frame length");
  mbedtls_gcm_context ctx; mbedtls_gcm_init(&ctx);
  int result = mbedtls_gcm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, GROUP_KEY, 256);
  if (!result) result = mbedtls_gcm_auth_decrypt(&ctx, n, cipherBuffer + 12, 12, cipherBuffer, FRAME_HEADER, cipherBuffer + FRAME_HEADER + n, 16, cipherBuffer + FRAME_HEADER, ioBuffer);
  mbedtls_gcm_free(&ctx);
  ioLength = result ? 0 : n;
  if (!result) frameFleet = be64(cipherBuffer + 4);
  return !result || fail("Peer authentication failed; group keys must match");
}
bool readClient(WiFiClient &client, uint8_t *out, uint16_t n) { // One deadline for the whole read.
  uint32_t started = millis();
  while (n) {
    int available = client.available();
    if (available) { int count = client.read(out, min(uint16_t(available), n)); if (count > 0) { out += count; n -= count; } if (n && millis() - started > PEER_IO_TIMEOUT_MS) return fail("Peer TCP too slow; update will retry"); }
    else { if ((!client.connected() && !client.available()) || millis() - started > PEER_IO_TIMEOUT_MS) return fail("Peer TCP timeout/disconnect; update will retry"); delay(1); }
  }
  return true;
}
bool receiveFrame(WiFiClient &client) {
  if (!readClient(client, cipherBuffer, FRAME_HEADER)) return false;
  uint16_t n = be16(cipherBuffer + 24);
  if (memcmp(cipherBuffer, "AT05", 4) || n < 15 || n > sizeof(ioBuffer)) return fail("Rejected invalid TCP peer header");
  bridgeHeartbeat(); // The header and the body may each take a while.
  return readClient(client, cipherBuffer + FRAME_HEADER, n + 16) && openFrame(n + FRAME_HEADER + 16);
}
bool sendFrame(WiFiClient &client, uint8_t type, const uint8_t *requestID, const uint8_t *data, uint16_t n) {
  uint16_t bytes = makeFrame(type, requestID, data, n);
  return (bytes && client.write(cipherBuffer, bytes) == bytes) || fail("Peer TCP send failed");
}
bool rpc(Peer &p, uint8_t type, const uint8_t *data, uint16_t n) {
  ++peerRpcRequests;
  if (memcmp(outboundPeerID,p.id,6) || outboundPeerIP != p.ip || !outboundPeerConnection.connected()) {
    outboundPeerConnection.stop(); ++peerSocketConnects;
    bridgeHeartbeat();
    if (!outboundPeerConnection.connect(p.ip,4141,PEER_CONNECT_TIMEOUT_MS)) return fail("Cannot connect to ESP-" + hexText(p.id,6));
    memcpy(outboundPeerID,p.id,6); outboundPeerIP = p.ip;
    outboundPeerConnection.setTimeout(8000); outboundPeerConnection.setNoDelay(true);
  }
  WiFiClient &client = outboundPeerConnection;
  uint8_t requestID[8]; esp_fill_random(requestID, 8);
  bridgeHeartbeat();
  bool ok = sendFrame(client,type,requestID,data,n) && receiveFrame(client);
  if (ok && (ioLength < 16 || ioBuffer[0] != (type | 0x80) || memcmp(ioBuffer + 1,requestID,8) || memcmp(ioBuffer + 9,p.id,6))) ok = fail("Mismatched peer identity/request reply");
  if (ok && frameFleet != fleetID) ok = fail("Reply from a different system");
  if (!ok) client.stop();
  if (ok) p.seen = millis();
  return ok;
}
bool replyStatus(WiFiClient &client, uint8_t type, const uint8_t *id, uint8_t status, const String &detail = "") {
  uint8_t payload[401]; payload[0] = status;
  uint16_t bytes = min(size_t(400), detail.length()); memcpy(payload + 1, detail.c_str(), bytes);
  return sendFrame(client,type | 0x80,id,payload,bytes + 1);
}
// A terminal of another system, or one that has not joined this one, gets
// nothing and gives nothing. True when the request may go on.
bool admitRequest(WiFiClient &client, uint8_t type, const uint8_t *requestID, const uint8_t *sender, uint64_t fleet) {
  if (!memberState || fleet != fleetID) { foreignLog(sender,"different or no system"); return false; }
  int index = findPeer(sender);
  if (index < 0 || !sameSystem(peers[index]) || !peers[index].member) { replyStatus(client,type,requestID,2,"Waiting for your status beacon"); return false; }
  if (type >= 4 && peers[index].member != 2) {
    foreignLog(sender,"has not finished joining; its records are refused");
    replyStatus(client,type,requestID,2,"Not a member yet"); return false;
  }
  return true;
}
bool handlePeerClient() { // True when a request was taken from a socket.
  if (dashboardConnection && (!dashboardConnection.connected() || millis()-dashboardLastUse > 45000)) dashboardConnection.stop();
  // Keep dashboard telemetry on one socket, without waiting on its idle stream.
  // Alternate new and retained clients; neither a busy stream nor reconnecting
  // terminals should monopolize a receiver in a larger network.
  WiFiClient client;
  if (!preferRetainedPeerStream) client = peerListener.available();
  for (uint8_t offset=0;offset<MAX_INCOMING_PEER_STREAMS;++offset) {
    uint8_t index = (nextPeerStream+offset)%MAX_INCOMING_PEER_STREAMS;
    IncomingPeerStream &stream = incomingPeerStreams[index];
    if (stream.client && millis()-stream.lastUse > 45000) stream.client.stop();
    if (!client && stream.client && stream.client.available()) { client=stream.client; nextPeerStream=(index+1)%MAX_INCOMING_PEER_STREAMS; break; }
  }
  if (!client) client = peerListener.available();
  preferRetainedPeerStream = !preferRetainedPeerStream;
  if (!client && dashboardConnection && dashboardConnection.available()) client = dashboardConnection;
  if (!client) return false;
  bool fromDashboard = dashboardConnection && client.fd() == dashboardConnection.fd();
  bridgeHeartbeat();
  if (!receiveFrame(client)) { reportError(); if (fromDashboard) dashboardConnection.stop(); client.stop(); return true; }
  uint8_t type = ioBuffer[0], requestID[8], sender[6];
  uint64_t fleet = frameFleet;
  memcpy(requestID,ioBuffer + 1,8); memcpy(sender,ioBuffer + 9,6);
  uint8_t *data = ioBuffer + 15; uint16_t n = ioLength - 15;
  if (!memcmp(sender,selfID,6)) { client.stop(); return true; }
  if (type >= 1 && type <= 7 && !admitRequest(client,type,requestID,sender,fleet)) { client.stop(); return true; }
  if (type >= 0x20 && type <= 0x23) {
    if (dashboardConnection && !fromDashboard) dashboardConnection.stop();
    dashboardConnection = client; dashboardLastUse = millis();
    client.setNoDelay(true);
    handleDashboardNetwork(client,type,requestID,data,n);
    dashboardLastUse = millis(); return true;
  } else if (type == 1) {
    uint8_t payload[33]; payload[0] = 0; memcpy(payload + 1,stateDigest,32);
    sendFrame(client,0x81,requestID,payload,33);
    logEvent("PING_RX", "from=ESP-" + hexText(sender,6));
  } else if (!serviceWindow || !localPeerReady() || LittleFS.exists("/at-pending")) {
    replyStatus(client,type,requestID,2,"Receiver waiting for storage/sensor recovery");
  } else if (type == 2 && n == 17) {
    uint8_t payload[507]; payload[0] = 0; payload[1] = 0; payload[2] = 0;
    uint16_t start = 0;
    if (data[0]) while (start < entryCount && memcmp(entries[start].uid,data + 1,16) <= 0) ++start;
    uint16_t index = start;
    // A terminal that is still joining offers nothing of its own.
    for (; memberState == 2 && index < entryCount && payload[1] < 8; ++index) { packMeta(entries[index],payload + 3 + payload[1] * 63); ++payload[1]; }
    payload[2] = memberState == 2 && index < entryCount;
    sendFrame(client,type | 0x80,requestID,payload,3 + payload[1] * 63);
  } else if (type == 3 && n == 16) {
    if (memberState != 2) replyStatus(client,type,requestID,2,"Still joining");
    else if (heldChanges) replyStatus(client,type,requestID,2,"Unsent changes there; retry");
    else {
      int index = findEntry(data);
      if (index < 0 || !loadRecord(index)) replyStatus(client,type,requestID,3,"Record unavailable; retry manifest");
      else { uint8_t payload[4501]; payload[0] = 0; memcpy(payload + 1,recordBuffer,recordLength); sendFrame(client,type | 0x80,requestID,payload,recordLength + 1); logEvent("TX_RECORD","to=ESP-" + hexText(sender,6) + " uid=" + hexText(entries[index].uid,16) + " action=" + actionText(entries[index])); }
    }
  } else if (type == 4 && n == 63) {
    Entry remote; unpackMeta(data,remote); int index = findEntry(remote.uid);
    if (index < 0 && isRetired(remote.uid,remote.version)) replyStatus(client,type,requestID,6); // Drop it.
    else if (index < 0 || compareVersion(remote,entries[index]) > 0) replyStatus(client,type,requestID,isSetAside(remote.hash)||noRoomFor(remote)?0:1);
    else if (compareVersion(remote,entries[index]) < 0) {
      if (memberState != 2 || heldChanges) replyStatus(client,type,requestID,0);
      else if (!loadRecord(index)) replyStatus(client,type,requestID,3,lastError);
      else { uint8_t payload[4501]; payload[0] = 4; memcpy(payload + 1,recordBuffer,recordLength); sendFrame(client,type | 0x80,requestID,payload,recordLength + 1); }
    } else if (memcmp(remote.hash,entries[index].hash,32)) replyStatus(client,type,requestID,3,"Conflict at identical operation version");
    else replyStatus(client,type,requestID,0);
  } else if (type == 5 && !enrollState) {
    bool ok = mergeRecord(data,n,sender);
    if (!ok) reportError();
    bool pending = ok && LittleFS.exists("/at-pending");
    replyStatus(client,type,requestID,ok ? (pending?5:0) : 3,ok ? (pending?"Durably queued; sensor verification pending":"Verified") : lastError);
    if (ok && !pending) logEvent("ACK_SENT", "to=ESP-" + hexText(sender,6) + " uid=" + hexText(data,16) + "; stored/deleted and verified");
  } else if (type == 7 && n == 63) { // The sender has retired this deletion.
    Entry remote; unpackMeta(data,remote); int index = findEntry(remote.uid);
    bool ok = index < 0 || guardSwapped || forgetRecord(remote.uid);
    replyStatus(client,type,requestID,ok && !(guardSwapped && index >= 0) ? 0 : 2,ok ? "" : lastError);
  } else if (type == 6 && n == 31) {
    Entry applied; memcpy(applied.uid,data,16); applied.version = be64(data + 16); memcpy(applied.origin,data + 24,6);
    logEvent("ACK_RECEIVED", "from=ESP-" + hexText(sender,6) + " uid=" + hexText(applied.uid,16) + " action=" + actionText(applied) + "; peer reports verified apply");
    replyStatus(client,type,requestID,0);
  } else replyStatus(client,type,requestID,enrollState ? 2 : 3,enrollState ? "Enrollment in progress; retry" : "Invalid peer request");
  if (type >= 1 && type <= 7) {
    // A reconciliation exchanges many requests. Keep its authenticated stream
    // open so one enrollment/delete does not create dozens of TCP connections.
    int slot=-1;
    for (int i=0;i<MAX_INCOMING_PEER_STREAMS;++i) if (incomingPeerStreams[i].client && !memcmp(incomingPeerStreams[i].id,sender,6)) { slot=i; break; }
    if (slot<0) for (int i=0;i<MAX_INCOMING_PEER_STREAMS;++i) if (!incomingPeerStreams[i].client.connected()) { slot=i; break; }
    if (slot<0) {
      slot=0;
      for (int i=1;i<MAX_INCOMING_PEER_STREAMS;++i) if (incomingPeerStreams[i].lastUse<incomingPeerStreams[slot].lastUse) slot=i;
    }
    IncomingPeerStream &stream = incomingPeerStreams[slot];
    if (stream.client.fd()!=client.fd()) stream.client.stop();
    stream.client=client; memcpy(stream.id,sender,6); stream.lastUse=millis();
    client.setNoDelay(true);
  } else client.stop();
  return true;
}
// Sends the frame now in cipherBuffer.
void sendDatagram(const IPAddress &target, uint16_t port, uint16_t size) {
  if (discovery.beginPacket(target,port)) { discovery.write(cipherBuffer,size); discovery.endPacket(); }
}
// The beacon, built in cipherBuffer. Its size, 0 on failure.
uint16_t helloFrame() {
  // Status discovery never reads the sensor or shares records.
  uint8_t data[42] = {}, id[8] = {};
  if(catalogReady)memcpy(data,stateDigest,32);
  put16(data + 32,capacity); put16(data + 34,systemID); put16(data + 36,securityLevel);
  data[38]=localPeerReadiness(); data[39]=memberState;
  for(uint8_t i=0;i<2&&i<deviceID.length();++i)data[40+i]=deviceID[i];
  return makeFrame(0x13,id,data,sizeof(data));
}
// To the whole subnet, and directly to the terminals known in other subnets.
void sendToAll(uint16_t size) {
  IPAddress ip = WiFi.localIP(), mask = WiFi.subnetMask();
  sendDatagram(IPAddress(ip[0] | uint8_t(~mask[0]),ip[1] | uint8_t(~mask[1]),ip[2] | uint8_t(~mask[2]),ip[3] | uint8_t(~mask[3])),4140,size);
  for (const Peer &p : peers) if (directTarget(p)) sendDatagram(p.ip,4140,size);
  for (const Probe &q : probes) if (probeLive(q)) sendDatagram(q.ip,4140,size);
  // Members not heard lately, at their last address: they may still be there.
  for (const Member &m : roster) if (m.used && (!m.heard || millis() - m.heard >= REMOTE_TTL_MS) && offSubnet(m.ip)) sendDatagram(m.ip,4140,size);
}
void sendHello(IPAddress target = IPAddress(), uint16_t targetPort = 4140) {
  uint16_t size = helloFrame(); if (!size) return;
  if (uint32_t(target)) sendDatagram(target,targetPort,size); else sendToAll(size);
}
// Every member of this system this terminal knows of, so that finding one is enough to
// find them all, and a missing one is known to everyone. Entries: MAC (6), IPv4
// address (4), label (2), minutes since that address was known to be right (2, 0xFFFF unknown).
constexpr uint8_t PEER_ENTRY_BYTES = 14;
void sendPeerList() {
  if (!fleetID) return;
  uint8_t data[1 + MAX_PEERS * PEER_ENTRY_BYTES], n = 0, id[8] = {};
  for (const Member &m : roster) if (m.used) {
    uint8_t *at = data + 1 + n * PEER_ENTRY_BYTES; memcpy(at,m.id,6);
    for (uint8_t i = 0; i < 4; ++i) at[6 + i] = m.ip[i];
    at[10] = m.label[0]; at[11] = m.label[1];
    uint32_t minutes = m.dated ? (millis() - m.known) / 60000UL : 0xFFFF;
    put16(at + 12,minutes > 0xFFFF ? 0xFFFF : minutes);
    ++n;
  }
  if (!n) return;
  data[0] = n;
  uint16_t size = makeFrame(0x14,id,data,1 + n * PEER_ENTRY_BYTES);
  if (size) sendToAll(size);
}
// ioBuffer holds an opened peer list. Addresses of members not heard lately are tried,
// and a member's newer address is kept.
void receivePeerList() {
  if (ioLength < 16 || ioLength != 16 + ioBuffer[15] * PEER_ENTRY_BYTES || !memcmp(ioBuffer + 9,selfID,6)) return;
  if (fleetID && frameFleet != fleetID) return;
  for (uint8_t i = 0; i < ioBuffer[15]; ++i) {
    const uint8_t *at = ioBuffer + 16 + i * PEER_ENTRY_BYTES;
    if (!memcmp(at,selfID,6)) continue;
    IPAddress ip(at[6],at[7],at[8],at[9]);
    int member = findMember(at);
    if (member >= 0 && roster[member].heard && millis() - roster[member].heard < 60000UL) continue; // Heard here lately.
    int peer = findPeer(at);
    if (peer >= 0 && peers[peer].ip == ip && millis() - peers[peer].seen < 30000) continue;
    addProbe(ip);
    if (!memberState || !fleetID) continue; // Only a terminal of the system keeps the list.
    Member *m = rosterEntry(at); if (!m) continue;
    if (!m->label[0] && at[10]) { m->label[0] = at[10]; m->label[1] = at[11]; rosterDirty = true; }
    uint16_t minutes = be16(at + 12);
    uint32_t age = minutes == 0xFFFF ? UINT32_MAX : minutes * 60000UL;
    if (age != UINT32_MAX && (!m->dated || age < millis() - m->known)) {
      if (!(m->ip == ip)) rosterDirty = true;
      m->ip = ip; m->known = millis() > age ? millis() - age : 1; m->dated = true;
    } else if (!uint32_t(m->ip)) { m->ip = ip; rosterDirty = true; }
  }
}
int selectPeerSlot(const uint8_t *id, uint64_t fleet) {
  int found=findPeer(id); if(found>=0)return found;
  for (int i=0;i<MAX_PEERS;++i) if(i!=syncPeer&&(!peers[i].used||millis()-peers[i].seen>120000))return i;
  // Terminals of this system come before strangers.
  if(fleetID&&fleet==fleetID)for(int i=0;i<MAX_PEERS;++i)if(i!=syncPeer&&!sameSystem(peers[i]))return i;
  return -1;
}
void acknowledgeVerifiedPeer(Peer &p);
// Our catalog and this member's are the same.
void catalogsMatch(Peer &p) {
  memcpy(p.covered,stateDigest,32); p.resume=false;
  acknowledgeVerifiedPeer(p);
  if(memberState==1)completeJoin("catalogs match");
}
bool receiveHello() { // True when a packet was taken.
  int bytes = discovery.parsePacket(); if (!bytes) return false;
  IPAddress address = discovery.remoteIP();
  uint16_t sourcePort = discovery.remotePort();
  if (bytes > int(sizeof(cipherBuffer)) || bytes < 4) { while (discovery.available()) discovery.read(); return true; }
  if (discovery.read(cipherBuffer,bytes) != bytes) return true;
  String earlierError=lastError;
  if (!openFrame(bytes)) {
    lastError=earlierError; // Stray packets must not replace a sync error.
    bool current=!memcmp(cipherBuffer,"AT05",4);
    bool old=!memcmp(cipherBuffer,"AT01",4)||!memcmp(cipherBuffer,"AT02",4)||!memcmp(cipherBuffer,"AT03",4)||!memcmp(cipherBuffer,"AT04",4);
    if(old){oldUnitAt=nonzeroTimestamp(millis());oldUnitIP=address;}
    if(current)keyMismatchAt=nonzeroTimestamp(millis());
    if((current||old)&&(!lastKeyNotice||millis()-lastKeyNotice>30000)){
      lastKeyNotice=nonzeroTimestamp(millis());logEvent(current?"KEY_MISMATCH":"OLD_FIRMWARE","Ignored beacon from "+address.toString()+(current?"; check that GROUP_KEY matches":"; update that terminal"));
    }
    return true;
  }
  // Dashboard probes get an authenticated unicast response. They never enter
  // the ESP fingerprint peer catalog or compete for reconciliation roles.
  if (ioLength == 15 && ioBuffer[0] == 0x11) { sendHello(address,sourcePort); return true; }
  if (ioBuffer[0] == 0x14) { receivePeerList(); return true; }
  if (ioLength != 57 || ioBuffer[0] != 0x13 || !memcmp(ioBuffer + 9,selfID,6)) return true;
  dropProbe(address); // Heard: the peer table keeps its address from now on.
  uint64_t fleet=frameFleet;
  const uint8_t *data=ioBuffer+15;
  int index=selectPeerSlot(ioBuffer+9,fleet);
  if(index<0){
    if(!lastPeerLimitNotice||millis()-lastPeerLimitNotice>30000){lastPeerLimitNotice=nonzeroTimestamp(millis());logEvent("PEER_LIMIT","All "+String(MAX_PEERS)+" peer slots are occupied");}
    return true;
  }
  Peer &p = peers[index];
  bool fresh=!p.used||memcmp(p.id,ioBuffer+9,6);
  if(fresh){p=Peer();p.retryMs=PEER_RETRY_MS;}
  uint8_t flags=data[38],member=data[39];
  bool ready=(flags&23)==23;
  bool compatible=!connected || !(flags&4) || (be16(data+34)==systemID && be16(data+36)==securityLevel);
  bool changed=fresh || p.ready!=ready || p.compatible!=compatible || p.readiness!=flags || p.member!=member || p.fleet!=fleet;
  bool moved=memcmp(p.digest,data,32);
  if(changed||moved){p.attempt=0;p.retryMs=PEER_RETRY_MS;}
  p.ready=ready;p.compatible=compatible;p.readiness=flags;p.member=member;p.fleet=fleet;
  p.label[0]=data[40];p.label[1]=data[41];p.label[2]=0;
  p.used = true; memcpy(p.id,ioBuffer + 9,6); p.ip = address; p.seen = millis();
  memcpy(p.digest,data,32);
  if (fresh) logEvent("PEER_FOUND", "peer=ESP-" + hexText(p.id,6) + " ip=" + address.toString() + " label=" + String(p.label));
  if(changed)logEvent("PEER_STATE","peer=ESP-"+hexText(p.id,6)+" member="+String(member)+" same_system="+String(sameSystem(p))+" ready="+String(p.ready)+" compatible="+String(p.compatible)+" unsent="+String(bool(flags&8)));
  if(fleetID&&member&&fleet!=fleetID)foreignLog(p.id,"belongs to another system");
  if(memberState==2&&systemPeer(p)&&deviceID==p.label&&(!lastLabelLog||millis()-lastLabelLog>60000)){
    lastLabelLog=nonzeroTimestamp(millis());logEvent("LABEL_CLASH","ESP-"+hexText(p.id,6)+" also uses label "+deviceID);notice("LABELTWICE");
  }
  if(systemPeer(p)&&(flags&3)==3&&!memcmp(p.digest,stateDigest,32))catalogsMatch(p);
  if(systemPeer(p))heardMember(p);
  // A terminal in another subnet that was not known: answer at once, so that it
  // knows this one, and tell it where the others are.
  if(fresh&&offSubnet(address)){sendHello(address);peerListSoon();}
  return true;
}

uint8_t manifestCount = 0, manifestIndex = 0;
bool manifestMore = true, cursorSet = false, sessionResumed = false;
uint8_t cursor[16]; Entry remotePage[8];
void abortSync(Peer &p) {
  bool busy = lastError.startsWith("Busy: ");
  if (busy) { logEvent("SYNC_WAIT",lastError); lastError=""; }
  else reportError();
  if (cursorSet) { memcpy(p.resumeCursor,cursor,16); p.resume=true; }
  p.retryMs = busy ? PEER_BUSY_RETRY_MS : PEER_RETRY_MS;
  p.attempt = millis(); syncPeer = -1;
}
bool checkReply() {
  if (ioLength < 16) return fail("Truncated peer reply");
  if (ioBuffer[15] == 2 || ioBuffer[15] == 3) return fail(String(ioBuffer[15]==2?"Busy: ":"")+String(reinterpret_cast<char *>(ioBuffer + 16),ioLength - 16));
  return true;
}
void waitForVerification(Peer &p, const Entry &e) {
  p.awaitingVerification=true; p.awaitingRecord=e;
  // Continue the walk after this record instead of starting it again.
  memcpy(p.resumeCursor,e.uid,16); p.resume=true; p.retryMs=PEER_VERIFY_RETRY_MS;
  p.attempt=millis(); syncPeer=-1;
  logEvent("SYNC_WAIT","peer=ESP-"+hexText(p.id,6)+" uid="+hexText(e.uid,16)+"; queued change awaiting sensor verification");
}
void acknowledgeVerifiedPeer(Peer &p) {
  if (!p.awaitingVerification) return;
  const Entry &expected=p.awaitingRecord; int index=findEntry(expected.uid);
  if (index>=0 && !compareVersion(expected,entries[index]) && !memcmp(expected.hash,entries[index].hash,32))
    logEvent("ACK_RECEIVED","from=ESP-"+hexText(p.id,6)+" uid="+hexText(expected.uid,16)+" action="+actionText(expected)+"; verified by matching catalog round trip");
  else logEvent("UPDATE_SUPERSEDED","uid="+hexText(expected.uid,16)+"; a newer operation replaced the queued change");
  p.awaitingVerification=false;
}
// A joining terminal pulls from any member. Among members the lower identity
// starts the exchange, except that a terminal with unsent changes pulls for itself.
bool wantsSync(const Peer &p) {
  if(!systemPeer(p)||!p.ready||!p.compatible||millis()-p.seen>=30000||millis()-p.attempt<=p.retryMs)return false;
  if(memberState==1)return true;
  if(p.awaitingVerification)return true;
  if(!memcmp(p.digest,stateDigest,32))return false;
  // With unsent changes, or while catching up, look at whatever is not covered.
  if(heldChanges)return memcmp(p.covered,p.digest,32);
  if(catchingUp&&memcmp(p.covered,p.digest,32))return true;
  return memcmp(selfID,p.id,6)<0;
}
int selectSyncPeer() {
  for(uint8_t offset=0;offset<MAX_PEERS;++offset){
    uint8_t i=(nextSyncPeer+offset)%MAX_PEERS;
    if(wantsSync(peers[i])){nextSyncPeer=(i+1)%MAX_PEERS;return i;}
  }
  return -1;
}
// Returns true when the ping was answered. A match completes the exchange.
bool pingPeer(Peer &p, bool &match) {
  match=false;
  if (!rpc(p,1,nullptr,0) || ioLength!=48 || ioBuffer[15]!=0) { reportError(); return false; }
  memcpy(p.digest,ioBuffer+16,32); match=!memcmp(p.digest,stateDigest,32);
  if (match) catalogsMatch(p);
  return true;
}
// Offers one record. Returns false when this session has ended.
bool pushRecord(Peer &p, const Entry &e) {
  uint8_t meta[63]; packMeta(e,meta);
  if (!rpc(p,4,meta,63) || !checkReply()) { abortSync(p); return false; }
  uint8_t status = ioBuffer[15];
  if (status == 1) {
    int current = findEntry(e.uid);
    if (current < 0 || !loadRecord(current)) { abortSync(p); return false; }
    logEvent("TX_RECORD", "to=ESP-" + hexText(p.id,6) + " uid=" + hexText(e.uid,16) + " origin=ESP-" + hexText(e.origin,6) + " op=" + String(e.op) + " action=" + actionText(e));
    if (!rpc(p,5,recordBuffer,recordLength) || !checkReply()) { abortSync(p); return false; }
    if (ioBuffer[15]==5) { waitForVerification(p,e); return false; }
    if (ioBuffer[15]!=0) { fail("Invalid peer apply status"); abortSync(p); return false; }
    logEvent("ACK_RECEIVED", "from=ESP-" + hexText(p.id,6) + " uid=" + hexText(e.uid,16) + "; peer verified");
  } else if (status == 4) {
    if (!mergeRecord(ioBuffer + 16,ioLength - 16,p.id)) { abortSync(p); return false; }
  } else if (status == 6) { // The peer retired its deletion.
    if (guardSwapped || LittleFS.exists("/at-pending") || !forgetRecord(e.uid)) { abortSync(p); return false; }
  } else if (status != 0) { fail("Unknown peer metadata status"); abortSync(p); return false; }
  return true;
}
int nextLocalEntry() { // Catalog is sorted by identity.
  for (uint16_t i = 0; i < entryCount; ++i) if (!cursorSet || memcmp(entries[i].uid,cursor,16) > 0) return i;
  return -1;
}
void advanceCursor(const uint8_t *uid) { memcpy(cursor,uid,16); cursorSet = true; }
// Performs at most one network exchange. The peer's sorted manifest is merged
// with the local catalog; identical records cost no request of their own.
bool stepSync() {
  if (!serviceWindow || !memberState || !localPeerReady() || enrollState || LittleFS.exists("/at-pending")) return false;
  if(syncPeer>=0 && (!systemPeer(peers[syncPeer]) || !peers[syncPeer].ready || !peers[syncPeer].compatible || millis()-peers[syncPeer].seen>=30000))syncPeer=-1;
  if (syncPeer < 0) {
    int i=selectSyncPeer();
    if(i<0)return false;
    Peer &p = peers[i]; p.attempt = millis(); p.retryMs = PEER_RETRY_MS;
    if (p.awaitingVerification) {
      bool match;
      if (!pingPeer(p,match)) { p.retryMs=PEER_BUSY_RETRY_MS; return true; }
      if (match) { logEvent("SYNC_COMPLETE","peer=ESP-"+hexText(p.id,6)+" catalogs_match=yes"); return true; }
    }
    syncPeer = i; manifestCount = manifestIndex = 0; manifestMore = true;
    sessionResumed = cursorSet = p.resume;
    if (p.resume) memcpy(cursor,p.resumeCursor,16);
    else { memcpy(p.walkDigest,p.digest,32); p.walkMissing=0; }
    p.resume = false;
    logEvent("SYNC_START", "peer=ESP-" + hexText(p.id,6) + " resumed=" + String(sessionResumed));
    return true;
  }
  Peer &p = peers[syncPeer];
  while (true) {
    if (manifestIndex >= manifestCount && manifestMore) {
      uint8_t request[17] = {}; request[0] = cursorSet; if (cursorSet) memcpy(request + 1,cursor,16);
      if (!rpc(p,2,request,17) || !checkReply()) { abortSync(p); return true; }
      if (ioLength < 18 || ioBuffer[16] > 8 || ioLength != 18 + ioBuffer[16] * 63) { fail("Invalid peer manifest"); abortSync(p); return true; }
      manifestCount = ioBuffer[16]; manifestMore = ioBuffer[17]; manifestIndex = 0;
      if (!manifestCount && manifestMore) { fail("Peer manifest made no progress"); abortSync(p); return true; }
      for (uint8_t i = 0; i < manifestCount; ++i) unpackMeta(ioBuffer + 18 + i * 63,remotePage[i]);
      return true;
    }
    bool haveRemote = manifestIndex < manifestCount;
    // Only a member with nothing unsent gives records away.
    bool canSend = memberState == 2 && !heldChanges;
    int next = canSend ? nextLocalEntry() : -1;
    if (next >= 0 && (!haveRemote || memcmp(entries[next].uid,remotePage[manifestIndex].uid,16) < 0)) {
      Entry e = entries[next]; // The peer's manifest does not list this record.
      if (pushRecord(p,e)) advanceCursor(e.uid);
      return true;
    }
    if (!haveRemote) break;
    Entry remote = remotePage[manifestIndex]; int local = findEntry(remote.uid);
    if (local < 0 && isRetired(remote.uid,remote.version)) {
      if (memberState == 2) { uint8_t meta[63]; packMeta(remote,meta); if (!rpc(p,7,meta,63) || !checkReply()) { abortSync(p); return true; } }
      advanceCursor(remote.uid); ++manifestIndex; return true;
    }
    if (local < 0 || compareVersion(remote,entries[local]) > 0) {
      uint8_t missing = peerHeld(p) ? 2 : isSetAside(remote.hash) ? 4 : noRoomFor(remote) ? 1 : 0;
      if (missing) { p.walkMissing |= missing; advanceCursor(remote.uid); ++manifestIndex; continue; }
      if (!rpc(p,3,remote.uid,16) || !checkReply() || !mergeRecord(ioBuffer + 16,ioLength - 16,p.id)) { abortSync(p); return true; }
      if (LittleFS.exists("/at-pending")) { waitForVerification(p,remote); return true; }
      int now = findEntry(remote.uid);
      if (now < 0 || compareVersion(remote,entries[now]) > 0) p.walkMissing |= 1; // It found no free slot.
      else {
        logEvent("APPLIED", "peer=ESP-" + hexText(p.id,6) + " uid=" + hexText(remote.uid,16) + " origin=ESP-" + hexText(remote.origin,6));
        uint8_t applied[31]; memcpy(applied,recordBuffer,31);
        if (!rpc(p,6,applied,31) || !checkReply()) { abortSync(p); return true; }
      }
      advanceCursor(remote.uid); ++manifestIndex; return true;
    }
    int order = compareVersion(remote,entries[local]);
    if (!order && memcmp(remote.hash,entries[local].hash,32)) { fail("Conflicting record at identical operation version"); abortSync(p); return true; }
    if (order < 0 && canSend) {
      Entry e = entries[local];
      if (pushRecord(p,e)) { advanceCursor(remote.uid); ++manifestIndex; }
      return true;
    }
    advanceCursor(remote.uid); ++manifestIndex;
  }
  // The whole manifest has been seen.
  if (!p.walkMissing) memcpy(p.covered,p.walkDigest,32);
  // A copy is complete when every record offered is here, or has no room here.
  if (memberState == 1 && !(p.walkMissing & 6)) completeJoin("every record received");
  bool match;
  if (pingPeer(p,match)) {
    // A resumed walk skips earlier identities, so check them again soon.
    if (!match) p.retryMs = p.walkMissing || heldChanges || peerHeld(p) ? PEER_IDLE_RETRY_MS : sessionResumed ? PEER_VERIFY_RETRY_MS : PEER_RETRY_MS;
    logEvent(match ? "SYNC_COMPLETE" : "SYNC_RETRY", "peer=ESP-" + hexText(p.id,6) + " catalogs_match=" + String(match ? "yes" : "no"));
  }
  p.attempt = millis(); syncPeer = -1; return true;
}
// ---------- Scanning the other subnets ----------
// Used by a unit outside any system that hears none nearby (once), and by a member
// while a member of its system is missing: its address may have changed, or two groups
// of terminals may have lost each other's addresses (rarely, see RESCAN_MIN_MS). Every
// address gets the ordinary beacon twice, a few seconds apart, because a router may
// drop the first packet to an address while it looks that address up. The scan ends
// at the first terminal that answers: the peer lists do the rest.
bool anyMemberSeen();
uint32_t hostOrder(const IPAddress &a) { return (uint32_t(a[0]) << 24) | (uint32_t(a[1]) << 16) | (uint32_t(a[2]) << 8) | a[3]; }
IPAddress fromHostOrder(uint32_t v) { return IPAddress(uint8_t(v >> 24),uint8_t(v >> 16),uint8_t(v >> 8),uint8_t(v)); }
uint32_t rangeSize(const ScanRange &r) { return 1UL << (32 - r.prefix); }
String rangeText(const ScanRange &r) { return fromHostOrder(r.base).toString() + "/" + String(r.prefix); }
// "a.b.c.d/n", up to MAX_SCAN_RANGES separated by commas, n from 16 to 30.
bool parseRanges(const String &text, ScanRange *out, uint8_t &count) {
  count = 0; int start = 0;
  while (start < (int)text.length()) {
    int end = text.indexOf(',',start); if (end < 0) end = text.length();
    String part = text.substring(start,end); part.trim(); start = end + 1;
    if (!part.length()) continue;
    int slash = part.indexOf('/'); IPAddress ip;
    if (slash < 0 || count >= MAX_SCAN_RANGES || !ip.fromString(part.substring(0,slash))) return false;
    long prefix = part.substring(slash + 1).toInt();
    if (prefix < 16 || prefix > 30) return false;
    out[count].base = hostOrder(ip) & (0xFFFFFFFFUL << (32 - prefix)); out[count].prefix = prefix; ++count;
  }
  return count > 0;
}
// The ranges set with SCAN_RANGE, or else the /16 that holds this terminal's address.
void currentRanges(ScanRange *out, uint8_t &count) {
  if (parseRanges(settings.getString("scanr",""),out,count)) return;
  out[0].base = hostOrder(WiFi.localIP()) & 0xFFFF0000UL; out[0].prefix = 16; count = 1;
}
bool inOwnSubnet(uint32_t address) { return (address & scanMask) == (scanMe & scanMask); }
// Blocks of 256 addresses, the one holding this terminal first, then outwards.
int32_t scanBlockAt(uint32_t step, uint32_t blocks, uint32_t own) {
  int64_t block = int64_t(own) + ((step & 1) ? int64_t((step + 1) / 2) : -int64_t(step / 2));
  return block < 0 || block >= int64_t(blocks) ? -1 : int32_t(block);
}
// The next address to try; false when every range is done.
bool nextScanAddress(uint32_t &address) {
  while (scanRange < scanRangeCount) {
    const ScanRange &r = scanRanges[scanRange];
    uint32_t size = rangeSize(r), blocks = (size + 255) / 256;
    uint32_t own = scanMe - r.base < size ? (scanMe - r.base) / 256 : 0;
    if (scanStep >= 2 * blocks) { // This phase of this range is done.
      if (!scanPhase) scanPhase = 1; else { ++scanRange; scanPhase = 0; }
      scanStep = 0; scanPass = 0; scanHost = 0; continue;
    }
    int32_t block = scanBlockAt(scanStep,blocks,own);
    if (block < 0) { ++scanStep; continue; }
    uint32_t first = r.base + uint32_t(block) * 256, count = min(size - uint32_t(block) * 256,uint32_t(256));
    if (!scanPhase) { // One quick try at the last address of every block, in case routers pass broadcasts on.
      ++scanStep; address = first + count - 1;
      if (count < 256 || inOwnSubnet(address)) continue;
      return true;
    }
    if (scanHost >= count) { scanHost = 0; if (++scanPass == 2) { scanPass = 0; ++scanStep; ++scanBlocksDone; } continue; }
    address = first + scanHost++;
    if (inOwnSubnet(address)) continue; // Broadcasts reach those.
    return true;
  }
  return false;
}
uint8_t scanPercent() { return scanBlocks ? min(uint32_t(99),scanBlocksDone * 100 / scanBlocks) : 0; }
void startScan(uint8_t reason) { // 1 no system nearby, 2 a member missing, 3 asked for.
  if (!networkReady || scanning) return;
  scanMe = hostOrder(WiFi.localIP()); scanMask = hostOrder(WiFi.subnetMask());
  currentRanges(scanRanges,scanRangeCount);
  scanBlocks = 0; for (uint8_t i = 0; i < scanRangeCount; ++i) scanBlocks += (rangeSize(scanRanges[i]) + 255) / 256;
  scanRange = scanPhase = scanPass = 0; scanStep = scanBlocksDone = scanSent = 0; scanHost = 0;
  scanning = true; scanReason = reason; scanStarted = scanClock = millis();
  String list; for (uint8_t i = 0; i < scanRangeCount; ++i) { if (i) list += ","; list += rangeText(scanRanges[i]); }
  String why = reason == 1 ? "no system nearby" : reason == 2 ? "members missing" : "requested";
  if (reason == 2) why += ": " + String(scanMissing);
  logEvent("SCAN_START",why + "; range=" + list);
}
void stopScan(const char *why) {
  if (!scanning) return;
  scanning = false; scanEnded = nonzeroTimestamp(millis());
  if (!memberState) scanDone = true;
  logEvent("SCAN_END",String(why) + "; packets=" + String(scanSent) + " seconds=" + String((millis() - scanStarted) / 1000));
}
bool scanFoundSomeone() {
  if (memberState != 2) return anyMemberSeen();
  // One missing member back is enough: the peer lists bring the others.
  return scanMissing && missingMembers() < scanMissing;
}
void tickScan() {
  if (scanFoundSomeone()) { stopScan("a terminal answered"); return; }
  uint32_t due = (millis() - scanClock) / SCAN_PACKET_MS;
  if (!due) return;
  scanClock += due * SCAN_PACKET_MS;
  if (due > 8) { due = 8; scanClock = millis(); } // No burst after a pause.
  uint16_t size = helloFrame(); if (!size) return;
  uint32_t address;
  while (due--) {
    if (!nextScanAddress(address)) { stopScan("every address tried; none answered"); return; }
    sendDatagram(fromHostOrder(address),4140,size); ++scanSent;
  }
}
uint32_t rescanDelay() {
  uint8_t doublings = rescans > 1 ? rescans - 1 : 0; if (doublings > 5) doublings = 5;
  uint32_t delayMs = RESCAN_MIN_MS << doublings;
  return delayMs > RESCAN_MAX_MS ? RESCAN_MAX_MS : delayMs;
}
void tickReach() {
  if (millis() - lastPeerList >= PEER_LIST_MS) { lastPeerList = millis(); sendPeerList(); }
  tickRoster();
  if (scanning) { tickScan(); return; }
  // Outside any system and nobody nearby: search the other subnets, once.
  if (!memberState && !scanDone && millis() - networkSince >= JOIN_LISTEN_MS && !anyMemberSeen()) startScan(1);
  // A member of the system missing for a while: its address may have changed.
  else if (memberState == 2 && (!scanEnded || millis() - scanEnded >= rescanDelay())) {
    uint8_t missing = missingMembers();
    if (missing) { ++rescans; scanMissing = missing; startScan(2); }
  }
}
void tickPeerDiscovery() {
  if (WiFi.status() != WL_CONNECTED) {
    if (networkReady) {
      logEvent("WIFI_DOWN", "Peer sync will resume on reconnect"); dashboardConnection.stop(); outboundPeerConnection.stop();
      for (IncomingPeerStream &stream : incomingPeerStreams) stream.client.stop();
      discovery.stop(); peerListener.end();
      if (scanning) { scanning = false; logEvent("SCAN_END","Wi-Fi lost; the search starts again later"); }
    }
    networkReady = false; syncPeer = -1; return;
  }
  if (!networkReady) {
    discovery.begin(4140); peerListener.begin(); peerListener.setNoDelay(true); networkReady = true; lastHello = millis() - 6000; networkSince = millis();
    for (const Member &m : roster) if (m.used) addProbe(m.ip); // Their last addresses first.
    logEvent("WIFI_UP", "ip=" + WiFi.localIP().toString() + " mask=" + WiFi.subnetMask().toString() + " direct TCP=4141 discovery UDP=4140");
  }
  // Many terminals beacon; take all that are waiting.
  for (uint8_t i = 0; i < 16 && receiveHello(); ++i) {}
  if (millis() - lastHello > HELLO_INTERVAL_MS) { lastHello = millis(); sendHello(); }
  tickReach();
}
void tickPeerNetwork() {
  tickPeerDiscovery();
  // Leave application requests on their TCP streams until the Mega grants a
  // service window. Consuming them in loop() answered Busy on every retry,
  // even while the receiver was idle and its next NoFinger was imminent.
  if(!serviceWindow||!networkReady)return;
  uint32_t started=millis(),lastWork=started;
  bool active=false;
  // prepareSensor already ran one slice of any update that was pending.
  bool waitForNextWindow=LittleFS.exists("/at-pending");
  do{
    uint32_t stepStarted=millis();
    bool worked=handlePeerClient();
    if(stepSync())worked=true;
    if(!waitForNextWindow&&LittleFS.exists("/at-pending")){
      // Apply a newly received record now instead of one window later.
      if(!recoverPending(true)){reportError();break;}
      waitForNextWindow=LittleFS.exists("/at-pending");worked=true;
    }
    // A slow or failed step ends the window so finger scanning can resume.
    if(millis()-stepStarted>=SLOW_STEP_MS)break;
    if(worked){active=true;lastWork=millis();}
    else if(!active||millis()-lastWork>=SERVICE_LINGER_MS)break;
    else delay(1);
  }while(millis()-started<SERVICE_BUDGET_MS);
}
