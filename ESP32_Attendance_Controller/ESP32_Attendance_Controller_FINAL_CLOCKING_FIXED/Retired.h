#pragma once
// Deletion records would fill the catalog in time. Old ones are retired: only
// their identity is kept, and a terminal that still offers one is told to drop
// it, so a deleted print cannot come back.
constexpr uint16_t RETIRE_ABOVE = 800, RETIRE_DOWN_TO = 700, MAX_RETIRED = 4000;
constexpr uint8_t RETIRED_BYTES = 24; // Identity and version.
bool isRetired(const uint8_t *uid, uint64_t version) {
  File f = LittleFS.open("/at-retired", "r"); if (!f) return false;
  uint8_t item[RETIRED_BYTES * 20]; size_t got;
  while ((got = f.read(item, sizeof(item))) >= RETIRED_BYTES)
    for (size_t at = 0; at + RETIRED_BYTES <= got; at += RETIRED_BYTES)
      if (!memcmp(item + at, uid, 16) && version <= be64(item + at + 16)) { f.close(); return true; }
  f.close(); return false;
}
bool addRetired(const Entry &e) {
  File f = LittleFS.open("/at-retired", "r");
  size_t count = f ? f.size() / RETIRED_BYTES : 0;
  if (count >= MAX_RETIRED) { // Keep the newer half.
    File out = LittleFS.open("/at-retired.tmp", "w"); uint8_t item[RETIRED_BYTES]; bool ok = bool(out);
    for (size_t i = 0; ok && i < count; ++i) { ok = f.read(item, RETIRED_BYTES) == RETIRED_BYTES; if (ok && i >= count / 2) ok = out.write(item, RETIRED_BYTES) == RETIRED_BYTES; }
    out.close(); f.close();
    if (!ok || !LittleFS.rename("/at-retired.tmp", "/at-retired")) return fail("Cannot shorten the retired list");
  } else if (f) f.close();
  uint8_t item[RETIRED_BYTES]; memcpy(item, e.uid, 16); put64(item + 16, e.version);
  File a = LittleFS.open("/at-retired", "a");
  bool ok = a && a.write(item, RETIRED_BYTES) == RETIRED_BYTES;
  a.close();
  return ok || fail("Cannot save the retired list");
}
void removeEntry(uint16_t index) {
  LittleFS.remove(recordPath(entries[index].uid));
  for (uint16_t i = index + 1; i < entryCount; ++i) entries[i - 1] = entries[i];
  --entryCount; updateDigest();
  for (Peer &p : peers) if (p.used && p.retryMs > PEER_RETRY_MS) p.retryMs = PEER_RETRY_MS;
}
// Another terminal has retired the deletion of this print.
bool forgetRecord(const uint8_t *uid) {
  int i = findEntry(uid); if (i < 0) return true;
  const Entry e = entries[i];
  if (e.op == 1) { // The deletion never arrived here: carry it out now.
    if (e.slot < capacity && findLocalSlot(e.slot) < 0 && entryForSlot(e.slot) == i) {
      uint8_t bits[128]; if (!readIndex(bits)) return false;
      if (occupied(bits, e.slot)) {
        uint8_t del[] = {0x0C,uint8_t(e.slot >> 8),uint8_t(e.slot),0,1};
        if (command(del,5) || !readIndex(bits) || occupied(bits,e.slot)) return fail("Sensor deletion did not verify");
      }
    }
    if (!holdOtherCopies(e.uid, e.person) || !silenceCopies(e.uid) || !unmapLocals(e.person)) return false;
    logEvent("DELETE_VERIFIED", "uid=" + hexText(e.uid,16) + " local_slot=" + String(e.slot) + " retired elsewhere");
  }
  if (!addRetired(e)) return false;
  removeEntry(findEntry(uid)); return true;
}
// Retires the oldest deletion. The one with the highest ID stays, so that the
// number is never suggested for a new person. false: nothing left to retire.
bool retireOne() {
  uint16_t top = 0; int keep = -1, wipe = -1, oldest = -1; // The newest wipe also stays: it dates the numbers it released.
  for (uint16_t i = 0; i < entryCount; ++i) if (entries[i].op == 2 && !entries[i].wiped && (keep < 0 || entries[i].person > top)) { top = entries[i].person; keep = i; }
  for (uint16_t i = 0; i < entryCount; ++i) if (entries[i].op == 2 && entries[i].wiped && (wipe < 0 || compareVersion(entries[i], entries[wipe]) > 0)) wipe = i;
  for (uint16_t i = 0; i < entryCount; ++i) if (entries[i].op == 2 && int(i) != keep && int(i) != wipe && (oldest < 0 || compareVersion(entries[i], entries[oldest]) < 0)) oldest = i;
  if (oldest < 0 || !addRetired(entries[oldest])) return false;
  removeEntry(oldest); return true;
}
bool retiring = false, retireAll = false;
void serviceRetirement() {
  if (entryCount > RETIRE_ABOVE) retiring = true;
  if (!retiring && !retireAll) return;
  if ((!retireAll && entryCount <= RETIRE_DOWN_TO) || !retireOne()) { retiring = retireAll = false; logEvent("RETIRED", "records=" + String(entryCount)); }
}
