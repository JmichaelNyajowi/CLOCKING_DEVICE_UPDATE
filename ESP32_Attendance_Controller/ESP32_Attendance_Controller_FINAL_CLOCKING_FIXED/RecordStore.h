#pragma once
// Shared records of the system: one file each, applied to the sensor only
// after they are durably stored.
bool catalogReady = false;
// A check of the sensor against the records (SensorGuard.h). While a replaced
// sensor is rebuilt, slots from guardCursor on are not believed.
bool guardActive = false, guardSwapped = false;
uint16_t guardCursor = 0;
String actionText(const Entry &e) { char counter[24]; snprintf(counter,sizeof(counter),"%llu",(unsigned long long)e.version); return hexText(e.origin,6) + ":" + counter; }
String recordPath(const uint8_t *uid) { return "/at-r-" + hexText(uid, 16); }
int findEntry(const uint8_t *uid) { for (uint16_t i = 0; i < entryCount; ++i) if (!memcmp(uid, entries[i].uid, 16)) return i; return -1; }
int compareVersion(const Entry &a, const Entry &b) {
  if (a.version != b.version) return a.version > b.version ? 1 : -1;
  int order = memcmp(a.origin, b.origin, 6); return order > 0 ? 1 : order < 0 ? -1 : 0;
}
void packMeta(const Entry &e, uint8_t *out) {
  memcpy(out, e.uid, 16); put64(out + 16, e.version); memcpy(out + 24, e.origin, 6); out[30] = e.op; memcpy(out + 31, e.hash, 32);
}
void unpackMeta(const uint8_t *data, Entry &e) {
  memcpy(e.uid, data, 16); e.version = be64(data + 16); memcpy(e.origin, data + 24, 6); e.op = data[30]; memcpy(e.hash, data + 31, 32);
}
void updateDigest() {
  mbedtls_sha256_context ctx; mbedtls_sha256_init(&ctx); mbedtls_sha256_starts(&ctx, 0);
  for (uint16_t i = 0; i < entryCount; ++i) { uint8_t meta[63]; packMeta(entries[i], meta); mbedtls_sha256_update(&ctx, meta, 63); }
  mbedtls_sha256_finish(&ctx, stateDigest); mbedtls_sha256_free(&ctx);
}
bool upsertEntry(const Entry &e) {
  if (!entries) return fail("Could not allocate peer record catalog; sensor library was preserved");
  int i = findEntry(e.uid);
  if (i < 0) { if (entryCount >= MAX_RECORDS) return fail("Record/tombstone catalog full; no existing record was removed"); i = entryCount++; }
  entries[i] = e;
  // Stable ordering gives both devices the same digest despite local slot differences.
  for (uint16_t a = 1; a < entryCount; ++a) { uint16_t b = a; while (b && memcmp(entries[b-1].uid, entries[b].uid, 16) > 0) { Entry temp = entries[b-1]; entries[b-1] = entries[b]; entries[b] = temp; --b; } }
  updateDigest(); for (Peer &p : peers) if (p.used && p.retryMs > PEER_RETRY_MS) p.retryMs = PEER_RETRY_MS; // Spread it promptly.
  return true;
}
bool decodePerson(const uint8_t *data, uint16_t n, Profile &p) {
  String *fields[] = {&p.name, &p.number, &p.position}; const uint16_t limits[] = {120,60,120}; uint16_t pos = 0;
  for (int i = 0; i < 3; ++i) {
    if (pos + 2 > n) return fail("Truncated personnel fields");
    uint16_t bytes = be16(data + pos); pos += 2;
    if (bytes > limits[i] || pos + bytes > n) return fail("Invalid personnel field length");
    *fields[i] = String(reinterpret_cast<const char *>(data + pos), bytes); pos += bytes;
    if (fields[i]->length() != bytes) return fail("Invalid personnel text");
    for (size_t j = 0; j < fields[i]->length(); ++j) if (uint8_t((*fields[i])[j]) < 32 || uint8_t((*fields[i])[j]) == 127) return fail("Invalid personnel text");
  }
  return pos == n || fail("Extra personnel bytes");
}
uint16_t personNumber(const Profile &p) {
  if (!p.number.startsWith("PID-")) return 0;
  long n = p.number.substring(4).toInt(); return n > 0 && n <= 65535 ? n : 0;
}
// The position field carries "g=<group>" and, optionally, ";s=<group>,<group>..."
// naming earlier groups of the same ID that this record replaces.
constexpr uint8_t MAX_SUPERSEDES = 10;
uint32_t hex32(const String &s, uint16_t at) {
  if (at + 8 > s.length()) return 0;
  uint32_t value = 0;
  for (uint8_t i = 0; i < 8; ++i) { int digit = hexNibble(s[at + i]); if (digit < 0) return 0; value = (value << 4) | digit; }
  return value;
}
String text32(uint32_t value) { uint8_t b[4] = {uint8_t(value >> 24), uint8_t(value >> 16), uint8_t(value >> 8), uint8_t(value)}; return hexText(b, 4); }
uint32_t groupOf(const Profile &p) { return p.position.startsWith("g=") ? hex32(p.position, 2) : 0; }
uint8_t supersedesOf(const Profile &p, uint32_t *out) {
  int at = p.position.indexOf(";s="); if (at < 0) return 0;
  uint8_t count = 0;
  for (uint16_t pos = at + 3; count < MAX_SUPERSEDES && pos + 8 <= p.position.length(); pos += 9) out[count++] = hex32(p.position, pos);
  return count;
}
Profile personProfile(uint16_t person, uint32_t group, const uint32_t *supersedes = nullptr, uint8_t count = 0) {
  Profile p; if (!person) return p;
  p.number = "PID-" + String(person); p.position = "g=" + text32(group);
  for (uint8_t i = 0; i < count && i < MAX_SUPERSEDES; ++i) p.position += (i ? "," : ";s=") + text32(supersedes[i]);
  return p;
}
Profile enrolledProfile(uint16_t person, uint32_t group, const uint32_t *supersedes, uint8_t count) {
  Profile p = personProfile(person, group, supersedes, count); p.name = "Person"; return p;
}
bool hasUsefulProfile(const Profile &p) {
  return p.name.length() && p.number.length() && p.name != "Person" && !(p.name.startsWith("Imported fingerprint ") && p.number.startsWith("Imported-"));
}
bool decodeRecord(const uint8_t *body, uint16_t n, Entry &e) {
  if (n < 35) return fail("Truncated peer record");
  memcpy(e.uid, body, 16); e.version = be64(body + 16); memcpy(e.origin, body + 24, 6); e.op = body[30];
  uint16_t size = be16(body + 31), personBytes = be16(body + 33);
  if (!e.version || n != 35UL + size + personBytes) return fail("Invalid peer record size/version");
  e.person = 0; e.group = 0; e.usefulProfile = false; e.alone = false; e.wiped = false;
  if (e.op == 1) {
    if (!size || size > MAX_TEMPLATE_BYTES || personBytes > 306) return fail("Invalid template/profile size");
    uint8_t digest[32]; hashBytes(body + 35, size, digest);
    if (memcmp(digest, e.uid, 16)) return fail("Fingerprint identity checksum mismatch");
    Profile p; if (!decodePerson(body + 35 + size, personBytes, p)) return false;
    e.usefulProfile = hasUsefulProfile(p); e.person = personNumber(p); e.group = groupOf(p); e.alone = p.position.indexOf(";a") >= 0;
  } else if (e.op != 2 || size || personBytes > 306) return fail("Invalid deletion record");
  else if (personBytes) { // A deletion remembers whose print it retired.
    Profile p; if (!decodePerson(body + 35, personBytes, p)) return false; e.person = personNumber(p); e.group = groupOf(p); e.wiped = p.position.indexOf(";w") >= 0;
  }
  hashBytes(body, n, e.hash); return true;
}
bool readStored(const String &path, Entry &e) {
  File f = LittleFS.open(path, "r");
  if (!f || f.size() < 69 || f.size() > sizeof(recordBuffer) + 34) return fail("Invalid stored peer record " + path);
  uint8_t slot[2], checksum[32]; recordLength = f.size() - 34;
  if (f.read(slot, 2) != 2 || f.read(recordBuffer, recordLength) != recordLength || f.read(checksum, 32) != 32) { f.close(); return fail("Truncated stored peer record"); }
  f.close();
  if (!decodeRecord(recordBuffer, recordLength, e) || memcmp(checksum, e.hash, 32)) return fail("Stored peer record integrity failure " + path);
  e.slot = be16(slot);
  return e.slot < MAX_SLOTS || (e.op == 2 && e.slot == 65535) || fail("Invalid stored local slot");
}
bool loadRecord(uint16_t index) {
  if (index >= entryCount) return fail("Unknown record index");
  Entry e; if (!readStored(recordPath(entries[index].uid), e)) return false;
  return !memcmp(e.hash, entries[index].hash, 32) || fail("Stored peer record changed unexpectedly");
}
bool writeStored(const String &path, const uint8_t *body, uint16_t n, const Entry &e) {
  File f = LittleFS.open("/at-write.tmp", "w"); if (!f) return fail("Cannot stage peer record; check filesystem space");
  uint8_t slot[2]; put16(slot, e.slot);
  bool ok = f.write(slot, 2) == 2 && f.write(body, n) == n && f.write(e.hash, 32) == 32;
  f.close();
  return (ok && LittleFS.rename("/at-write.tmp", path)) || fail("Cannot persist peer record");
}
bool loadCatalog() {
  entryCount = 0; catalogReady = false; bool damaged = false;
  if (!entries) return fail("Insufficient heap memory for peer record catalog");
  uint64_t maximum = logicalClock;
  File root = LittleFS.open("/");
  for (File f = root.openNextFile(); f; f = root.openNextFile()) {
    String path = f.name(); if (!path.startsWith("/")) path = "/" + path; f.close();
    if (!path.startsWith("/at-r-")) continue;
    Entry e; if (!readStored(path, e) || path != recordPath(e.uid) || !upsertEntry(e)) { damaged = true; continue; }
    if (e.version > maximum) maximum = e.version;
  }
  if (maximum > logicalClock) { if (settings.putULong64("clock",maximum) != 8) return fail("Cannot restore operation clock"); logicalClock = maximum; }
  catalogReady = !damaged; return !damaged || fail("Damaged fingerprint record; syncing stopped");
}
// Set when the sensor has no empty slot left for an incoming print.
bool sensorFull = false;
int freeSlot() {
  uint8_t bits[128]; if (!readIndex(bits)) return -1;
  for (uint16_t i = 1; i < capacity; ++i) {
    if (occupied(bits, i)) continue;
    bool claimed = false; // A record's print is missing from it and will be put back.
    for (uint16_t k = 0; k < entryCount && !claimed; ++k) claimed = entries[k].op == 1 && entries[k].slot == i;
    if (!claimed) { sensorFull = false; return i; }
  }
  sensorFull = true; fail("Sensor full; existing fingerprints were preserved"); return -1;
}
int entryForSlot(uint16_t slot) {
  // If an old record still claims this slot, the newest enrollment owns it.
  int best = -1;
  for (uint16_t i = 0; i < entryCount; ++i) if (entries[i].op == 1 && entries[i].slot == slot && (best < 0 || compareVersion(entries[i],entries[best]) > 0)) best = i;
  return best;
}
bool sensorUntrusted(uint16_t slot) {
  if (!guardSwapped) return false;
  int i = entryForSlot(slot); return i < 0 || i >= int(guardCursor);
}
uint16_t personForSlot(uint16_t slot) { int i = entryForSlot(slot); return i < 0 ? 0 : entries[i].person; }
bool personLive(uint16_t person) {
  for (uint16_t i = 0; i < entryCount; ++i) if (person && entries[i].op == 1 && entries[i].person == person) return true;
  return false;
}
uint16_t liveCount() { uint16_t n = 0; for (uint16_t i = 0; i < entryCount; ++i) if (entries[i].op == 1) ++n; return n; }
// Deleted records stay in the history, which has its own limit.
bool storageFull() { return liveCount() >= MAX_PEOPLE || entryCount >= MAX_RECORDS; }
// Every print of one ID: which groups replaced which. Reads the record files,
// so recordBuffer is overwritten.
constexpr uint8_t MAX_ID_PRINTS = 24;
struct IdView {
  uint16_t index[MAX_ID_PRINTS]; uint8_t count = 0;
  bool replaced[MAX_ID_PRINTS]; uint8_t groups = 0;  // distinct groups still in force
  // The one group in a conflict that was not enrolled by a cut-off terminal.
  bool hasTrusted = false; uint32_t trusted = 0;
};
bool viewId(uint16_t person, IdView &view) {
  uint32_t gone[MAX_ID_PRINTS * 2]; uint8_t goneCount = 0; view.count = 0; view.groups = 0;
  for (uint16_t i = 0; i < entryCount && view.count < MAX_ID_PRINTS; ++i) {
    if (entries[i].op != 1 || entries[i].person != person) continue;
    view.index[view.count++] = i;
    if (!loadRecord(i)) return false;
    uint16_t bytes = be16(recordBuffer + 31); Profile p;
    if (!decodePerson(recordBuffer + 35 + bytes, be16(recordBuffer + 33), p)) return false;
    uint32_t list[MAX_SUPERSEDES]; uint8_t count = supersedesOf(p, list);
    for (uint8_t k = 0; k < count && goneCount < MAX_ID_PRINTS * 2; ++k) if (list[k] != entries[i].group) gone[goneCount++] = list[k];
  }
  for (uint8_t a = 0; a < view.count; ++a) {
    view.replaced[a] = false;
    for (uint8_t k = 0; k < goneCount; ++k) if (gone[k] == entries[view.index[a]].group) view.replaced[a] = true;
    if (view.replaced[a]) continue;
    bool seen = false;
    for (uint8_t b = 0; b < a; ++b) if (!view.replaced[b] && entries[view.index[b]].group == entries[view.index[a]].group) seen = true;
    if (!seen) ++view.groups;
  }
  view.hasTrusted = false;
  if (view.groups > 1) {
    uint8_t sure = 0;
    for (uint8_t a = 0; a < view.count; ++a) {
      const Entry &e = entries[view.index[a]];
      if (view.replaced[a] || e.alone || (sure && e.group == view.trusted)) continue;
      view.trusted = e.group; ++sure;
    }
    view.hasTrusted = sure == 1;
  }
  return true;
}
// Groups of this ID that are deleted: a new enrollment under it replaces them,
// even on a terminal the deletion has not reached yet.
uint8_t deletedGroups(uint16_t person, uint32_t keep, uint32_t *out) {
  uint8_t count = 0; uint64_t below = UINT64_MAX;
  while (count < MAX_SUPERSEDES) { // Newest deletions first.
    int best = -1;
    for (uint16_t i = 0; i < entryCount; ++i) if (entries[i].op == 2 && entries[i].person == person && entries[i].group && entries[i].group != keep && entries[i].version < below && (best < 0 || entries[i].version > entries[best].version)) best = i;
    if (best < 0) break;
    below = entries[best].version;
    bool listed = false; for (uint8_t k = 0; k < count; ++k) if (out[k] == entries[best].group) listed = true;
    if (!listed) out[count++] = entries[best].group;
  }
  return count;
}
// The record of a deletion; wipe: made by deleting everything at once.
Profile deletionProfile(uint16_t person, uint32_t group, bool wipe) { Profile p = personProfile(person, group); if (wipe && person) p.position += ";w"; return p; }
uint32_t freshGroup() { uint32_t value = 0; while (!value) esp_fill_random(reinterpret_cast<uint8_t *>(&value), 4); return value; }
bool saveClock(uint64_t value) {
  if (value <= logicalClock) return true;
  if (settings.putULong64("clock", value) != 8) return fail("Cannot persist operation clock");
  logicalClock = value; return true;
}
#include "LocalPrints.h"
#include "SameFinger.h"
#include "Retired.h"
// A deletion left unfinished by a restart must re-check what its slot holds now.
bool pendingFromBoot = false;
bool pendingProgressActive = false;
uint8_t pendingProgressHash[32];
uint16_t pendingDeleteCursor = 0;
uint32_t pendingProgressStarted = 0;
// An update that keeps failing on a working sensor is set aside, so it cannot
// block syncing and keypad requests. The list is in RAM: a restart retries.
constexpr uint8_t PENDING_FAILURE_LIMIT = 5, MAX_SET_ASIDE = 16;
uint8_t pendingFailures = 0, setAsideHashes[MAX_SET_ASIDE][32], setAsideCount = 0, setAsideNext = 0;
bool isSetAside(const uint8_t *hash) {
  for (uint8_t i = 0; i < setAsideCount; ++i) if (!memcmp(setAsideHashes[i], hash, 32)) return true;
  return false;
}
void setAside(const uint8_t *hash) {
  if (isSetAside(hash)) return;
  memcpy(setAsideHashes[setAsideNext], hash, 32);
  setAsideNext = (setAsideNext + 1) % MAX_SET_ASIDE;
  if (setAsideCount < MAX_SET_ASIDE) ++setAsideCount;
}
// A new print that cannot be stored is passed over, so deletions behind it in
// the same walk still arrive. A print this sensor already holds needs no room.
bool noRoomFor(const Entry &remote) {
  int i = findEntry(remote.uid);
  if (remote.op != 1 || (i >= 0 && entries[i].op == 1) || findLocalUid(remote.uid) >= 0 || !(storageFull() || sensorFull)) return false;
  static uint32_t lastLog = 0;
  if (!lastLog || millis() - lastLog > 10000) { lastLog = nonzeroTimestamp(millis()); logEvent("NO_ROOM", "uid=" + hexText(remote.uid,16) + "; no space for it here"); notice("FULL"); }
  return true;
}
// A successful search rewrites the stored print it matched, so a stored print is
// not always byte for byte the one recorded. print is the copy on record.
// 1: the slot holds it, as recorded or as the sensor has since adjusted it.
// 0: it holds another. -1: the sensor did not answer.
int slotHolds(uint16_t slot, const uint8_t *uid, const uint8_t *print, uint16_t n) {
  uint16_t m; if (!loadTemplate(slot, verifyData, m)) return -1;
  uint8_t digest[32]; hashBytes(verifyData, m, digest);
  if (!memcmp(digest, uid, 16)) return 1;
  if (!fillBuffer(print, n)) return -1;
  uint8_t load[] = {0x07, 2, uint8_t(slot >> 8), uint8_t(slot)}, match[] = {0x03};
  if (command(load, 4) != 0) return -1;
  int result = command(match, 1);
  if (result == 0x08) { lastError = ""; return 0; }
  return result == 0 ? 1 : -1;
}
bool slotOwnedBy(const uint8_t *uid, uint16_t slot) {
  int i = findEntry(uid); return i >= 0 && entries[i].op == 1 && entries[i].slot == slot;
}
bool applyPending(bool oneStep) {
  if (!LittleFS.exists("/at-pending")) { pendingProgressActive = false; return true; }
  if (!connected || !catalogReady || enrollState) return fail("Pending update waiting for sensor/catalog readiness");
  Entry e; if (!readStored("/at-pending", e)) return false;
  if (!pendingProgressActive || memcmp(pendingProgressHash,e.hash,32)) {
    pendingProgressActive = true; memcpy(pendingProgressHash,e.hash,32);
    pendingDeleteCursor = 0; pendingProgressStarted = millis();
    logEvent("OPERATION_START", "uid="+hexText(e.uid,16)+" op="+String(e.op));
  }
  if (e.op == 1) {
    if (e.slot >= capacity) return fail("Pending slot exceeds this module's capacity");
    uint16_t n = be16(recordBuffer + 31); memcpy(templateData, recordBuffer + 35, n);
    uint8_t bits[128]; if (!readIndex(bits)) return false;
    bool used = occupied(bits, e.slot), identical = false;
    if (used) { uint16_t actual; if (!loadTemplate(e.slot, verifyData, actual)) return false; identical = actual == n && !memcmp(templateData, verifyData, n); }
    // This very print, adjusted by the sensor: left by an attempt that did not
    // finish, or kept while this terminal was out of the system.
    int ours = 0, mine = findLocalSlot(e.slot);
    if (used && !identical && entryForSlot(e.slot) < 0 && (mine < 0 || !memcmp(locals[mine].uid, e.uid, 16))) {
      ours = slotHolds(e.slot, e.uid, templateData, n); if (ours < 0) return false;
    }
    if (used && !identical && !ours && !slotOwnedBy(e.uid, e.slot)) {
      // Someone else's print occupies the reserved slot. Never overwrite it.
      int other = freeSlot(); if (other < 0) return false;
      logEvent("SLOT_RELOCATED", "uid=" + hexText(e.uid,16) + " occupied_slot=" + String(e.slot) + " new_slot=" + String(other));
      e.slot = other; used = false;
      if (!writeStored("/at-pending", recordBuffer, recordLength, e)) return false;
    }
    // Before it can clock: is this finger already here under another number?
    int listed = findEntry(e.uid);
    bool arriving = listed < 0 || entries[listed].op != 1;
    if (arriving && !identical && !noteArriving(templateData, n, e.uid, e.person)) sameFingerUnchecked();
    if (!identical && !storeTemplate(e.slot, templateData, n)) {
      if (!used) { // Remove a partial or unverified copy from the slot that was empty.
        String reason = lastError; uint8_t now[128];
        if (readIndex(now) && occupied(now, e.slot)) { uint8_t del[] = {0x0C,uint8_t(e.slot >> 8),uint8_t(e.slot),0,1}; command(del,5); }
        lastError = reason;
      }
      return false;
    }
    logEvent("STORE_VERIFIED", "uid=" + hexText(e.uid,16) + " local_slot=" + String(e.slot) + " origin=ESP-" + hexText(e.origin,6) + " action=" + actionText(e));
    if (arriving && identical && !noteSameFinger(e.slot, e.uid, e.person)) sameFingerUnchecked();
  } else {
    // Only the slot this terminal recorded for the shared print is removed, and
    // never one that holds a print of this terminal's own.
    if (e.slot < capacity && findLocalSlot(e.slot) < 0) {
      uint8_t bits[128]; if (!readIndex(bits)) return false;
      if (occupied(bits, e.slot)) {
        int owner = findEntry(e.uid);
        bool matches = owner >= 0 && entries[owner].op == 1 && entries[owner].slot == e.slot;
        if (matches) for (uint16_t i = 0; i < entryCount; ++i) if (entries[i].op == 1 && entries[i].slot == e.slot && memcmp(entries[i].uid,e.uid,16))
          return fail("Ambiguous local slot ownership; deletion retained for review");
        if (!matches) {
          uint16_t n; if (!loadTemplate(e.slot, templateData, n)) return false;
          uint8_t digest[32]; hashBytes(templateData, n, digest); matches = !memcmp(digest, e.uid, 16);
        } else if (pendingFromBoot) { // Freed and filled again since? Compare with the copy on record.
          if (!loadRecord(owner)) return false;
          int held = slotHolds(e.slot, entries[owner].uid, recordBuffer + 35, be16(recordBuffer + 31));
          if (!readStored("/at-pending", e) || held < 0) return false;
          matches = held;
        }
        if (matches) {
          uint8_t del[] = {0x0C,uint8_t(e.slot >> 8),uint8_t(e.slot),0,1};
          if (command(del,5) || !readIndex(bits) || occupied(bits,e.slot)) return fail("Sensor deletion did not verify");
          logEvent("DELETE_VERIFIED", "uid="+hexText(e.uid,16)+" local_slot="+String(e.slot)+" origin=ESP-"+hexText(e.origin,6)+" action="+actionText(e));
          sensorFull = false;
        }
      }
    }
    if (memcmp(e.origin, selfID, 6) && !holdOtherCopies(e.uid, e.person)) return false;
    if (!silenceCopies(e.uid)) return false;
    // An ID that was deleted must not be posted by an unshared print.
    if (!unmapLocals(e.person)) return false;
    // The recorded slot is free now and must not be treated as this record's again.
    e.slot = 65535; pendingFromBoot = false;
    if (!writeStored("/at-pending", recordBuffer, recordLength, e)) return false;
  }
  if (!LittleFS.rename("/at-pending", recordPath(e.uid))) return fail("Verified update could not be finalized; it will retry");
  if (!upsertEntry(e)) return false;
  pendingProgressActive = false;
  // A print this terminal held on its own is now a shared one.
  if (e.op == 1 && !dropLocalSlot(e.slot)) return false;
  logEvent("OPERATION_COMPLETE", "uid="+hexText(e.uid,16)+" op="+String(e.op)+" elapsed_ms="+String(millis()-pendingProgressStarted));
  if (!memcmp(e.origin,selfID,6)) logEvent(e.op==1?"LOCAL_ENROLL":"LOCAL_DELETE","uid="+hexText(e.uid,16)+" origin="+peerDeviceID+" action="+actionText(e));
  return true;
}
// A print passed over must not stay in the sensor with no record: it would be
// taken for one of this terminal's own. e is the pending record just read.
void removeUnfinished(const Entry &e) {
  if (e.op != 1 || e.slot >= capacity || findLocalSlot(e.slot) >= 0 || entryForSlot(e.slot) >= 0) return;
  String reason = lastError; uint8_t bits[128];
  if (readIndex(bits) && occupied(bits, e.slot) && slotHolds(e.slot, e.uid, recordBuffer + 35, be16(recordBuffer + 31)) == 1) {
    uint8_t del[] = {0x0C,uint8_t(e.slot >> 8),uint8_t(e.slot),0,1}; command(del, 5);
  }
  lastError = reason;
}
bool recoverPending(bool oneStep = false) {
  if (applyPending(oneStep)) { pendingFailures = 0; return true; }
  if (!connected || !catalogReady || enrollState) return false;
  // Count only failures that happen while the sensor link itself still works.
  String reason = lastError; uint8_t bits[128];
  bool sensorWorks = readIndex(bits); lastError = reason;
  if (!sensorWorks || ++pendingFailures < PENDING_FAILURE_LIMIT) return false;
  pendingFailures = 0;
  Entry e;
  if (readStored("/at-pending", e)) { setAside(e.hash); removeUnfinished(e); }
  LittleFS.remove("/at-aside");
  if (!LittleFS.rename("/at-pending", "/at-aside")) { lastError = reason; return false; }
  pendingProgressActive = false;
  logEvent("UPDATE_SET_ASIDE", "reason=" + reason + "; restart or type SYNC_RETRY_ASIDE to try again");
  notice("SKIPPED"); incomingPopup = false;
  lastError = "Update set aside: " + reason;
  return false; // The caller's request did not succeed.
}
bool makeLocalRecord(const uint8_t *data, uint16_t n, const Profile &p, uint8_t op, const uint8_t *uid);
bool mergeRecord(const uint8_t *body, uint16_t n, const uint8_t *sender) {
  if (!fsReady || !catalogReady || !connected || enrollState || LittleFS.exists("/at-pending")) return fail("Receiver busy/not ready; update will retry");
  Entry e; if (!decodeRecord(body, n, e)) return false;
  if (guardSwapped) return fail("Checking a replaced sensor; the update will retry");
  if (!saveClock(e.version)) return false;
  if (findEntry(e.uid) < 0 && isRetired(e.uid, e.version)) return true;
  int index = findEntry(e.uid);
  if (index >= 0) {
    int order = compareVersion(e, entries[index]);
    if (order < 0) return true;
    if (!order) return !memcmp(e.hash, entries[index].hash, 32) || fail("Conflicting content at identical operation version; stopped");
    if (entries[index].op == 1) e.slot = entries[index].slot;
  } else if (entryCount >= MAX_RECORDS) return fail("Peer record catalog is full, including deletion history");
  if (e.op == 1 && e.slot == 65535) {
    // The same print may already be in this sensor as one of its own.
    int own = findLocalUid(e.uid);
    int slot = own >= 0 ? int(locals[own].slot) : freeSlot();
    if (slot < 0) {
      if (!sensorFull) return false;
      logEvent("NO_ROOM", "uid=" + hexText(e.uid,16) + "; sensor full"); notice("FULL"); return true;
    }
    e.slot = slot;
  }
  if (!writeStored("/at-pending", body, n, e)) return false;
  logEvent("RX_RECORD", "from=ESP-" + hexText(sender,6) + " uid=" + hexText(e.uid,16) + " origin=ESP-" + hexText(e.origin,6) + " op=" + String(e.op) + " action=" + actionText(e));
  // Acknowledge durable acceptance promptly. The main loop applies bounded
  // sensor steps and publishes this version only after read-back verification.
  return true;
}
bool makeLocalRecord(const uint8_t *data, uint16_t n, const Profile &p, uint8_t op, const uint8_t *uid) {
  if (!catalogReady || logicalClock == UINT64_MAX) return fail("Catalog unavailable or operation clock exhausted");
  uint8_t fingerprint[32];
  if (op == 1) { if (!n || n > MAX_TEMPLATE_BYTES) return fail("Invalid local template size"); hashBytes(data, n, fingerprint); uid = fingerprint; }
  if (!uid || !saveClock(logicalClock + 1)) return false;
  uint8_t identity[16]; memcpy(identity, uid, 16);
  memcpy(recordBuffer, identity, 16); put64(recordBuffer + 16, logicalClock); memcpy(recordBuffer + 24, selfID, 6); recordBuffer[30] = op;
  uint16_t personBytes = op == 1 || p.number.length() ? 6 + p.name.length() + p.number.length() + p.position.length() : 0;
  put16(recordBuffer + 31, n); put16(recordBuffer + 33, personBytes); recordLength = 35 + n + personBytes;
  if (recordLength > sizeof(recordBuffer)) return fail("Record too large");
  if (n) memcpy(recordBuffer + 35, data, n);
  uint16_t pos = 35 + n;
  if (personBytes) for (const String &field : {p.name,p.number,p.position}) { put16(recordBuffer + pos, field.length()); pos += 2; memcpy(recordBuffer + pos, field.c_str(), field.length()); pos += field.length(); }
  return true;
}
// Publishes a print that is already in the sensor at this slot.
bool storeOwnRecord(const uint8_t *data, uint16_t n, uint16_t slot, const Profile &p) {
  if (!makeLocalRecord(data, n, p, 1, nullptr)) return false;
  Entry e; if (!decodeRecord(recordBuffer, recordLength, e)) return false;
  e.slot = slot;
  return writeStored(recordPath(e.uid), recordBuffer, recordLength, e) && upsertEntry(e);
}
