#pragma once
// One finger can reach a sensor twice: given two numbers on terminals that were
// apart, or already among a joining unit's own prints. The sensor then answers
// with either slot. Such pairs are looked for whenever a print arrives and are
// remembered here. The list can always be rebuilt from the sensor, so a lost or
// damaged one is simply searched for again.
constexpr uint16_t MAX_TWINS = 640;
struct Twin { uint8_t a[8], b[8]; }; // The first half of each print's uid.
Twin *twins = nullptr;
uint16_t twinCount = 0, twinCursor = 0;
bool twinRescan = false;
uint32_t twinStamp = 0; // Changes whenever the list does.
bool saveTwins() {
  File f = LittleFS.open("/at-twins.tmp", "w");
  uint8_t head[7] = {'A', 'W', '0', '3', uint8_t(!twinRescan)};
  put16(head + 5, twinCount);
  size_t bytes = twinCount * sizeof(Twin);
  bool ok = f && f.write(head, 7) == 7 && (!bytes || f.write(reinterpret_cast<const uint8_t *>(twins), bytes) == bytes);
  if (f) f.close();
  return (ok && LittleFS.rename("/at-twins.tmp", "/at-twins")) || fail("Cannot save the same-finger list");
}
void loadTwins() {
  twinCount = 0; twinCursor = 0; twinRescan = true; ++twinStamp;
  if (!twins || !LittleFS.exists("/at-twins")) return;
  File f = LittleFS.open("/at-twins", "r");
  uint8_t head[7];
  if (f && f.read(head, 7) == 7 && !memcmp(head, "AW03", 4)) {
    uint16_t n = be16(head + 5); size_t bytes = n * sizeof(Twin);
    if (n <= MAX_TWINS && f.size() == 7 + bytes && (!bytes || f.read(reinterpret_cast<uint8_t *>(twins), bytes) == int(bytes))) {
      twinCount = n; twinRescan = !head[4];
    }
  }
  if (f) f.close();
}
void rescanTwins() { twinRescan = true; twinCursor = 0; saveTwins(); }
// The print the catalog or this unit's own list knows in this slot.
const uint8_t *uidAt(uint16_t slot) {
  int i = findLocalSlot(slot); if (i >= 0) return locals[i].uid;
  i = entryForSlot(slot); return i >= 0 ? entries[i].uid : nullptr;
}
// Number and place of a print in this sensor. false: it is gone.
bool numberOf(const uint8_t *half, uint16_t &person, int &entry, uint16_t &slot) {
  for (uint16_t i = 0; i < entryCount; ++i) if (entries[i].op == 1 && !memcmp(entries[i].uid, half, 8)) { person = entries[i].person; entry = i; slot = entries[i].slot; return true; }
  for (uint16_t i = 0; i < localCount; ++i) if (!memcmp(locals[i].uid, half, 8)) { person = isProvisional(locals[i]) ? 0 : locals[i].id; entry = -1; slot = locals[i].slot; return true; }
  return false;
}
const uint8_t *partnerOf(uint16_t pair, const uint8_t *uid) {
  if (!memcmp(twins[pair].a, uid, 8)) return twins[pair].b;
  return !memcmp(twins[pair].b, uid, 8) ? twins[pair].a : nullptr;
}
// How the other copies of a finger are numbered. mine: this print's number (0
// none). id: mine, or else the first found. other: a different one. entry: a
// shared copy numbered id.
struct SameFinger { uint16_t id = 0, other = 0; int entry = -1; };
SameFinger sameFinger(const uint8_t *uid, uint16_t mine) {
  SameFinger s; s.id = mine;
  for (uint16_t i = 0; i < twinCount; ++i) {
    const uint8_t *partner = partnerOf(i, uid);
    uint16_t person, slot; int entry;
    if (!partner || !numberOf(partner, person, entry, slot) || !person) continue;
    if (!s.id) s.id = person;
    if (person != s.id) s.other = person;
    else if (entry >= 0) s.entry = entry;
  }
  return s;
}
// Another number carried by a finger that also has this one, 0 for none.
uint16_t alsoNumbered(uint16_t id) {
  uint16_t best = 0;
  for (uint16_t i = 0; i < twinCount; ++i) {
    uint16_t a, b, slot; int entry;
    if (!numberOf(twins[i].a, a, entry, slot) || !numberOf(twins[i].b, b, entry, slot) || !a || !b || a == b || (a != id && b != id)) continue;
    uint16_t other = a == id ? b : a;
    if (!best || other < best) best = other;
  }
  return best;
}
// A print was deleted on another terminal. An own copy of that finger under a
// different number must not quietly take over: it waits for an administrator.
bool holdOtherCopies(const uint8_t *uid, uint16_t person) {
  bool changed = false;
  for (uint16_t i = 0; i < twinCount; ++i) {
    const uint8_t *partner = partnerOf(i, uid); if (!partner) continue;
    for (uint16_t l = 0; l < localCount; ++l) {
      if (memcmp(locals[l].uid, partner, 8) || !locals[l].id || locals[l].id == person || (locals[l].flags & LOCAL_HELD)) continue;
      if (sameFinger(locals[l].uid, locals[l].id).entry >= 0) continue; // The system still has it under this number.
      locals[l].flags = LOCAL_HELD | LOCAL_ORPHAN; changed = true;
      logEvent("LOCAL_HELD_DELETED", "slot " + String(locals[l].slot) + " ID " + String(locals[l].id) + "; the same finger was deleted as ID " + String(person));
    }
  }
  return !changed || saveLocals();
}
// A shared print is being deleted: an old copy of that finger must not bring
// the person back under its slot number.
bool silenceCopies(const uint8_t *uid) {
  bool changed = false;
  for (uint16_t i = 0; i < twinCount; ++i) {
    const uint8_t *partner = partnerOf(i, uid); if (!partner) continue;
    for (uint16_t l = 0; l < localCount; ++l) if (!memcmp(locals[l].uid, partner, 8) && isProvisional(locals[l])) {
      logEvent("LOCAL_UNMAPPED", "slot=" + String(locals[l].slot) + "; its finger was deleted, print kept");
      locals[l].id = 0; locals[l].flags = 0; changed = true;
    }
  }
  return !changed || saveLocals();
}
// false: the pair was already listed, or cannot be.
bool addTwin(const uint8_t *x, const uint8_t *y) {
  if (!twins || !memcmp(x, y, 8)) return false;
  for (uint16_t i = 0; i < twinCount; ++i) { const uint8_t *p = partnerOf(i, x); if (p && !memcmp(p, y, 8)) return false; }
  if (twinCount == MAX_TWINS) { // Drop pairs whose prints are gone.
    uint16_t kept = 0, person, slot; int entry;
    for (uint16_t i = 0; i < twinCount; ++i) if (numberOf(twins[i].a, person, entry, slot) && numberOf(twins[i].b, person, entry, slot)) twins[kept++] = twins[i];
    twinCount = kept;
  }
  if (twinCount == MAX_TWINS) { logEvent("SAME_FINGER_FULL", "too many fingers are stored twice"); return false; }
  memcpy(twins[twinCount].a, x, 8); memcpy(twins[twinCount].b, y, 8); ++twinCount; ++twinStamp;
  return true;
}
// The same stored print under a new fingerprint.
bool renameTwins(const uint8_t *was, const uint8_t *now) {
  bool changed = false;
  for (uint16_t i = 0; i < twinCount; ++i) {
    if (!memcmp(twins[i].a, was, 8)) { memcpy(twins[i].a, now, 8); changed = true; }
    if (!memcmp(twins[i].b, was, 8)) { memcpy(twins[i].b, now, 8); changed = true; }
  }
  if (!changed) return true;
  ++twinStamp; return saveTwins();
}
// The sensor refuses (0x17) to search with the print it searched last. A search
// with another stored print clears that. 1: done. 0: there is no other print.
// -1: the sensor did not answer.
int searchAnother(int avoid, uint8_t skip) {
  uint8_t bits[128]; if (!readIndex(bits)) return -1;
  for (uint16_t slot = 0; slot < capacity; ++slot) {
    if (int(slot) == avoid || !occupied(bits, slot) || skip--) continue;
    uint8_t load[] = {0x07, 1, uint8_t(slot >> 8), uint8_t(slot)};
    uint8_t search[] = {0x04, 1, 0, 0, uint8_t(capacity >> 8), uint8_t(capacity)};
    if (command(load, 4) != 0) return -1;
    command(search, 6); lastError = ""; return 1;
  }
  return 0;
}
// Searches the whole sensor for the print in this slot or, with slot -1, for the
// given one. The lowest matching slot, -1 for none, -2 when the sensor did not
// answer. A search that matches rewrites the stored print it matched.
int searchLibrary(int slot, const uint8_t *data = nullptr, uint16_t n = 0) {
  for (uint8_t attempt = 0;; ++attempt) {
    if (slot >= 0) {
      uint8_t load[] = {0x07, 1, uint8_t(slot >> 8), uint8_t(slot)};
      if (command(load, 4) != 0) { fail("Cannot read a stored print back"); return -2; }
    } else if (!fillBuffer(data, n)) return -2;
    uint8_t search[] = {0x04, 1, 0, 0, uint8_t(capacity >> 8), uint8_t(capacity)};
    int result = command(search, 6);
    if (result == 0x09) { lastError = ""; return -1; }
    if (result == 0x17 && attempt < 3) {
      lastError = "";
      int other = searchAnother(slot, attempt);
      if (other < 0) return -2;
      if (!other && !attempt) return -1; // Nothing else is stored.
      continue;
    }
    if (result != 0 || replyLength < 5) { if (!result) fail("Unexpected sensor search reply"); return -2; }
    uint16_t found = be16(reply + 1);
    if (found >= capacity) { fail("Unexpected sensor search reply"); return -2; }
    return found;
  }
}
// The print uid (numbered person) is the same finger as the one in slot found,
// and so as every copy already known of that one. false: nothing new.
bool linkCopies(const uint8_t *uid, uint16_t person, uint16_t found, bool tell) {
  const uint8_t *copy = uidAt(found); if (!copy || !memcmp(copy, uid, 8)) return false;
  uint8_t halves[MAX_ID_PRINTS][8]; uint8_t count = 0;
  memcpy(halves[count++], copy, 8);
  for (uint16_t i = 0; i < twinCount && count < MAX_ID_PRINTS; ++i) { const uint8_t *p = partnerOf(i, halves[0]); if (p) memcpy(halves[count++], p, 8); }
  bool added = false;
  for (uint8_t i = 0; i < count; ++i) {
    uint16_t theirs, slot; int entry;
    if (!numberOf(halves[i], theirs, entry, slot) || !addTwin(uid, halves[i])) continue;
    added = true;
    if (person && theirs && person != theirs) {
      logEvent("SAME_FINGER", "ID " + String(person) + " is the same finger as ID " + String(theirs) + " in slot " + String(slot));
      if (tell) notice("SAMEFINGER");
    }
  }
  return added;
}
// Looks for another copy of the finger already in this slot, which has the
// number person. false: the sensor did not answer.
bool noteSameFinger(uint16_t slot, const uint8_t *uid, uint16_t person, bool tell = true) {
  if (!liveCount() && !localCount) return true;
  int found = searchLibrary(slot); if (found == -2) return false;
  return found < 0 || found == slot || !linkCopies(uid, person, found, tell) || saveTwins();
}
// The same for a print about to be stored. Asked before it is in the library,
// the sensor can only answer with another copy.
bool noteArriving(const uint8_t *data, uint16_t n, const uint8_t *uid, uint16_t person) {
  if (!liveCount() && !localCount) return true;
  int found = searchLibrary(-1, data, n); if (found == -2) return false;
  return found < 0 || !linkCopies(uid, person, found, true) || saveTwins();
}
// A check that failed is made again later. It never holds up copying or keys.
void sameFingerUnchecked() {
  logEvent("SAME_FINGER_UNCHECKED", lastError);
  lastError = ""; rescanTwins();
}
// One print per idle window, until each has been looked up once.
void serviceSameFinger() {
  if (!twinRescan) return;
  while (twinCursor < entryCount && (entries[twinCursor].op != 1 || entries[twinCursor].slot >= capacity)) ++twinCursor;
  if (twinCursor >= entryCount + localCount) { twinRescan = false; twinCursor = 0; saveTwins(); logEvent("SAME_FINGER_SCAN", "pairs=" + String(twinCount)); return; }
  uint8_t bits[128]; if (!readIndex(bits)) return;
  bool shared = twinCursor < entryCount;
  uint16_t own = shared ? 0 : twinCursor - entryCount;
  uint16_t slot = shared ? entries[twinCursor].slot : locals[own].slot;
  if (occupied(bits, slot) && !noteSameFinger(slot, shared ? entries[twinCursor].uid : locals[own].uid, shared ? entries[twinCursor].person : locals[own].id)) {
    logEvent("SAME_FINGER_UNCHECKED", "slot " + String(slot) + ": " + lastError); lastError = "";
  }
  ++twinCursor;
}
