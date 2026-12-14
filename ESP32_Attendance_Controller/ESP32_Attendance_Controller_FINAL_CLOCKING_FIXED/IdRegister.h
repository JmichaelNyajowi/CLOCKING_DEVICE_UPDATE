#pragma once
// The organisation's ID numbers: who may clock, and every action that gives or
// changes a number. The terminal never invents one.
bool labelOK(const String &s) {
  if (s.length() < 1 || s.length() > 2 || s[0] < 'A' || s[0] > 'Z') return false;
  return s.length() == 1 || (s[1] >= 'A' && s[1] <= 'Z') || (s[1] >= '0' && s[1] <= '9');
}
// Fingers enrolled on purpose under one ID share a group. Then nothing can be in
// conflict or replaced, and no record has to be read from flash.
bool oneGroup(uint16_t person) {
  uint32_t group = 0; bool seen = false;
  for (uint16_t i = 0; i < entryCount; ++i) if (entries[i].op == 1 && entries[i].person == person) {
    if (seen && entries[i].group != group) return false;
    group = entries[i].group; seen = true;
  }
  return true;
}
bool idConflict(uint16_t person) {
  uint16_t prints = 0;
  for (uint16_t i = 0; i < entryCount; ++i) if (entries[i].op == 1 && entries[i].person == person) ++prints;
  if (!person || prints < 2 || oneGroup(person)) return false;
  IdView view; return !viewId(person, view) || view.groups > 1;
}
bool idInUse(uint16_t id, int exceptSlot) { return personLive(id) || localUses(id, exceptSlot); }
// The number suggested for a new person: one above any ever used from
// AUTO_ID_FIRST up, so a deleted person's number is not handed on. When nobody is
// left (everything was deleted) the numbering starts again from AUTO_ID_FIRST: the
// Wiping everything starts the numbering again: the newest wipe cancels every deletion record up to it,
// so those numbers are neither counted nor offered for reuse. Only people deleted one by one afterwards are.
// 0: none left.
uint64_t lastWipe() {
  uint64_t newest = 0;
  for (uint16_t i = 0; i < entryCount; ++i) if (entries[i].op == 2 && entries[i].wiped && entries[i].version > newest) newest = entries[i].version;
  return newest;
}
bool deletedByHand(const Entry &e, uint64_t wipe) { return e.op == 2 && !e.wiped && e.person && e.version > wipe; }
uint16_t nextFreeID() {
  uint32_t high = AUTO_ID_FIRST - 1; uint64_t wipe = lastWipe();
  for (uint16_t i = 0; i < entryCount; ++i) if (entries[i].person > high && (entries[i].op == 1 || deletedByHand(entries[i], wipe))) high = entries[i].person;
  for (uint16_t i = 0; i < localCount; ++i) if (locals[i].id > high) high = locals[i].id;
  if (high < 65535) return high + 1;
  for (uint32_t id = AUTO_ID_FIRST; id <= 65535; ++id) if (!idInUse(id, -1)) return id;
  return 0;
}
// The numbers a person was deleted from one by one, not in use now, lowest first.
uint8_t freedIDs(uint16_t *out, uint8_t most) {
  uint64_t wipe = lastWipe(); uint8_t n = 0; uint32_t last = 0;
  while (n < most) {
    uint32_t best = 0;
    for (uint16_t i = 0; i < entryCount; ++i) {
      uint32_t id = entries[i].person;
      if (!deletedByHand(entries[i], wipe) || id <= last || (best && id >= best)) continue;
      best = id;
    }
    if (!best) break;
    last = best;
    if (!idInUse(best, -1) && !idConflict(best)) out[n++] = best;
  }
  return n;
}
bool reusableID(uint16_t id) {
  uint64_t wipe = lastWipe();
  for (uint16_t i = 0; i < entryCount; ++i) if (entries[i].person == id && deletedByHand(entries[i], wipe)) return !idInUse(id, -1) && !idConflict(id);
  return false;
}
// The sensor finds this finger in the system under the same ID, and under no other.
bool sensorAgrees(const LocalPrint &l) { SameFinger f = sameFinger(l.uid, l.id); return f.entry >= 0 && !f.other; }
// A local print that waits for an administrator before it may post.
bool localNeedsAnswer(const LocalPrint &l) {
  if (!l.id) return false;
  if (l.flags & LOCAL_HELD) return true;
  return !(l.flags & LOCAL_CONFIRMED) && personLive(l.id) && !sensorAgrees(l);
}
enum ClockResult : uint8_t { CLOCK_OK, CLOCK_UNMAPPED, CLOCK_CHECK };
// What the record or own print in this slot says by itself.
ClockResult resolvePrint(uint16_t slot, uint16_t &person) {
  person = 0;
  int own = findLocalSlot(slot), index = -1;
  if (own >= 0) {
    int same = findEntry(locals[own].uid);
    if (same >= 0 && entries[same].op == 1) index = same; // A second copy of a shared print.
    else {
      person = locals[own].id;
      if (!person) return CLOCK_UNMAPPED;
      return localNeedsAnswer(locals[own]) || idConflict(person) ? CLOCK_CHECK : CLOCK_OK;
    }
  } else index = entryForSlot(slot);
  if (index < 0 || !entries[index].person) return CLOCK_UNMAPPED;
  person = entries[index].person;
  uint16_t prints = 0;
  for (uint16_t i = 0; i < entryCount; ++i) if (entries[i].op == 1 && entries[i].person == person) ++prints;
  if (prints < 2 || oneGroup(person)) return CLOCK_OK;
  IdView view;
  // In a conflict only the holder enrolled in company goes on clocking.
  if (!viewId(person, view) || (view.groups > 1 && !(view.hasTrusted && entries[index].group == view.trusted))) return CLOCK_CHECK;
  for (uint8_t i = 0; i < view.count; ++i) if (view.index[i] == index && view.replaced[i]) return CLOCK_CHECK;
  return CLOCK_OK;
}
// What the print in this sensor slot may post. other: a second number the same
// finger carries here, which must be sorted out first.
ClockResult resolveSlot(uint16_t slot, uint16_t &person, uint16_t *other = nullptr) {
  if (sensorUntrusted(slot)) { person = 0; if (other) *other = 0; return CLOCK_CHECK; }
  ClockResult result = resolvePrint(slot, person);
  if (other) *other = 0;
  const uint8_t *uid = uidAt(slot); if (!uid) return result;
  // An old slot number gives way to the system's number for the same finger.
  int own = findLocalSlot(slot);
  uint16_t mine = own >= 0 && isProvisional(locals[own]) && findEntry(locals[own].uid) < 0 ? 0 : person;
  SameFinger f = sameFinger(uid, mine);
  if (f.other) { person = f.id; if (other) *other = f.other; return CLOCK_CHECK; }
  // An own print without an ID of its own, of someone the system already knows.
  if (!mine && f.entry >= 0) return resolvePrint(entries[f.entry].slot, person);
  return result;
}
// The lowest ID that currently needs an administrator, 0 for none.
uint16_t firstIdToCheck() {
  uint16_t best = 0;
  for (uint16_t i = 0; i < localCount; ++i) if (localNeedsAnswer(locals[i]) && (!best || locals[i].id < best)) best = locals[i].id;
  for (uint16_t i = 0; i < entryCount; ++i) {
    uint16_t person = entries[i].person;
    if (entries[i].op != 1 || !person || (best && person >= best)) continue;
    if (idConflict(person)) best = person;
  }
  for (uint16_t i = 0; i < twinCount; ++i) {
    uint16_t a, b, slot; int entry;
    if (!numberOf(twins[i].a, a, entry, slot) || !numberOf(twins[i].b, b, entry, slot) || !a || !b || a == b) continue;
    uint16_t low = a < b ? a : b;
    if (!best || low < best) best = low;
  }
  return best;
}
// Reading records takes time, so the answer is kept until something changes.
uint16_t checkCache = 0;
uint8_t checkDigest[32];
uint32_t checkLocalSum = 0;
bool checkKnown = false;
uint16_t idToCheck() {
  uint32_t sum = localCount + twinStamp * 131;
  for (uint16_t i = 0; i < localCount; ++i) sum = sum * 31 + locals[i].id * 8 + locals[i].flags;
  if (!checkKnown || sum != checkLocalSum || memcmp(checkDigest, stateDigest, 32)) {
    checkCache = firstIdToCheck(); checkKnown = true; checkLocalSum = sum; memcpy(checkDigest, stateDigest, 32);
  }
  return checkCache;
}
uint32_t groupForAdd(uint16_t person) {
  IdView view;
  if (viewId(person, view)) for (uint8_t i = 0; i < view.count; ++i) if (!view.replaced[i] && entries[view.index[i]].group) return entries[view.index[i]].group;
  return freshGroup();
}
// Every local print with this ID is the same person: an administrator said so.
bool confirmLocalsOf(uint16_t id) {
  bool changed = false;
  for (uint16_t i = 0; i < localCount; ++i) if (locals[i].id == id && locals[i].flags != LOCAL_CONFIRMED) { locals[i].flags = LOCAL_CONFIRMED; changed = true; }
  return !changed || saveLocals();
}
// Publishes a changed ID or group for a shared print, as an ordinary edit of it.
bool reissue(uint16_t index, uint16_t person, uint32_t group, const uint32_t *extra, uint8_t extraCount) {
  uint8_t uid[16]; memcpy(uid, entries[index].uid, 16);
  uint16_t slot = entries[index].slot, before = entries[index].person;
  if (!loadRecord(index)) return false;
  uint16_t n = be16(recordBuffer + 31); Profile old;
  if (!decodePerson(recordBuffer + 35 + n, be16(recordBuffer + 33), old)) return false;
  memcpy(templateData, recordBuffer + 35, n);
  uint32_t list[MAX_SUPERSEDES], kept[MAX_SUPERSEDES]; uint8_t count = 0;
  uint8_t had = before == person ? supersedesOf(old, kept) : 0;
  for (uint8_t i = 0; i < extraCount + had && count < MAX_SUPERSEDES; ++i) {
    uint32_t value = i < extraCount ? extra[i] : kept[i - extraCount];
    bool listed = value == group; for (uint8_t k = 0; k < count; ++k) if (list[k] == value) listed = true;
    if (!listed) list[count++] = value;
  }
  Profile p = enrolledProfile(person, group, list, count); if (old.name.length()) p.name = old.name;
  if (!makeLocalRecord(templateData, n, p, 1, nullptr)) return false;
  Entry e; if (!decodeRecord(recordBuffer, recordLength, e)) return false;
  e.slot = slot;
  logEvent("ID_EDIT", "uid=" + hexText(uid, 16) + " id=" + String(person));
  return writeStored(recordPath(uid), recordBuffer, recordLength, e) && upsertEntry(e);
}
// Records a print the Mega has just stored at this slot.
bool registerEnrollment(uint16_t slot, uint16_t id, bool add) {
  if (slot == 0 || slot >= capacity) return fail("Invalid sensor slot");
  if (!id) return fail("Invalid ID number");
  uint16_t n; if (!loadTemplate(slot, templateData, n)) return false;
  uint8_t digest[32]; hashBytes(templateData, n, digest);
  int old = findEntry(digest);
  if (old >= 0 && entries[old].op == 1 && entries[old].slot == slot && entries[old].person == id) return dropLocalSlot(slot); // Repeated request.
  int listed = entryForSlot(slot);
  if (listed >= 0 && entries[listed].person == id) { // Repeated, after the sensor adjusted the print?
    if (!loadRecord(listed)) return false;
    int held = slotHolds(slot, entries[listed].uid, recordBuffer + 35, be16(recordBuffer + 31));
    if (held < 0) return false;
    if (held) return dropLocalSlot(slot);
  }
  if (storageFull()) { notice("FULL"); return fail("Fingerprint storage is full"); }
  if (idConflict(id)) { notice("CHECKID"); return fail("That ID needs checking before it can be used"); }
  bool used = idInUse(id, slot);
  if (used && !add) { notice("USED"); return fail("That ID is already enrolled"); }
  uint32_t group = add && personLive(id) ? groupForAdd(id) : freshGroup();
  uint32_t gone[MAX_SUPERSEDES]; uint8_t count = deletedGroups(id, group, gone);
  if (add && !confirmLocalsOf(id)) return false;
  Profile profile = enrolledProfile(id, group, gone, count);
  if (alone()) profile.position += ";a";
  if (!storeOwnRecord(templateData, n, slot, profile)) return false;
  logEvent("LOCAL_ENROLL", "uid=" + hexText(digest, 16) + " id=" + String(id) + " slot=" + String(slot));
  if (!noteSameFinger(slot, digest, id)) rescanTwins(); // It may have arrived from elsewhere meanwhile.
  return dropLocalSlot(slot);
}
// ---------- Conflicts between shared prints ----------
// "All of these are one person": the prints of the ID join this print's group.
bool mergeIdAt(uint16_t slot) {
  int own = entryForSlot(slot); if (own < 0 || !entries[own].person) return fail("That print has no shared ID");
  uint16_t person = entries[own].person; uint32_t group = entries[own].group;
  if (!group) return fail("That print cannot be used to resolve the ID");
  IdView view; if (!viewId(person, view)) return false;
  for (uint8_t i = 0; i < view.count; ++i) if (view.index[i] == own && view.replaced[i]) return fail("That print was deleted and is being removed");
  uint8_t uids[MAX_ID_PRINTS][16]; uint8_t count = 0;
  for (uint8_t i = 0; i < view.count; ++i) if (!view.replaced[i] && entries[view.index[i]].group != group) memcpy(uids[count++], entries[view.index[i]].uid, 16);
  for (uint8_t i = 0; i < count; ++i) { int index = findEntry(uids[i]); if (index < 0 || !reissue(index, person, group, nullptr, 0)) return false; }
  return true;
}
// "This finger belongs to someone else": it and the fingers enrolled with it move.
bool renumberAt(uint16_t slot, uint16_t id, bool add) {
  int own = entryForSlot(slot); if (own < 0) return fail("That print has no shared ID");
  if (!id || id == entries[own].person) return fail("Choose a different ID number");
  if (idConflict(id)) { notice("CHECKID"); return fail("That ID needs checking before it can be used"); }
  if (idInUse(id, -1) && !add) { notice("USED"); return fail("That ID is already enrolled"); }
  uint16_t person = entries[own].person; uint32_t group = entries[own].group;
  uint32_t target = add && personLive(id) ? groupForAdd(id) : freshGroup();
  uint32_t gone[MAX_SUPERSEDES]; uint8_t goneCount = deletedGroups(id, target, gone);
  uint8_t uids[MAX_ID_PRINTS][16]; uint8_t count = 0;
  for (uint16_t i = 0; i < entryCount && count < MAX_ID_PRINTS; ++i) if (entries[i].op == 1 && entries[i].person == person && entries[i].group == group) memcpy(uids[count++], entries[i].uid, 16);
  if (add && !confirmLocalsOf(id)) return false;
  for (uint8_t i = 0; i < count; ++i) { int index = findEntry(uids[i]); if (index < 0 || !reissue(index, id, target, gone, goneCount)) return false; }
  return true;
}
// "Every copy of this finger is one person, and this is their ID."
bool oneIdAt(uint16_t slot, uint16_t keep) {
  uint16_t mine; resolvePrint(slot, mine);
  const uint8_t *at = uidAt(slot); if (!at || !keep) return fail("No print to resolve in that slot");
  uint8_t uid[16]; memcpy(uid, at, 16);
  if (!noteSameFinger(slot, uid, mine, false)) return false;
  uint8_t halves[MAX_ID_PRINTS][8]; uint8_t count = 0;
  memcpy(halves[count++], uid, 8);
  for (uint16_t i = 0; i < twinCount && count < MAX_ID_PRINTS; ++i) { const uint8_t *p = partnerOf(i, uid); if (p) memcpy(halves[count++], p, 8); }
  uint16_t person, place; int entry; bool known = false;
  for (uint8_t i = 0; i < count; ++i) if (numberOf(halves[i], person, entry, place) && person == keep) known = true;
  if (!known) return fail("Choose one of the IDs this finger has");
  if (idConflict(keep)) { notice("CHECKID"); return fail("That ID needs checking before it can be used"); }
  // Shared copies first: if one fails, the question stays open.
  for (uint8_t i = 0; i < count; ++i) {
    if (!numberOf(halves[i], person, entry, place) || entry < 0 || person == keep) continue;
    if (memberState != 2) return fail("This unit is not a member of a system yet");
    if (!renumberAt(place, keep, true)) return false;
  }
  bool changed = false;
  for (uint8_t i = 0; i < count; ++i) {
    if (!numberOf(halves[i], person, entry, place) || entry >= 0 || !person) continue;
    int l = findLocalSlot(place);
    if (l < 0 || (locals[l].id == keep && locals[l].flags == LOCAL_CONFIRMED)) continue;
    locals[l].id = keep; locals[l].flags = LOCAL_CONFIRMED; changed = true;
    logMapping(place, keep, true);
  }
  return !changed || saveLocals();
}
// The ID of a shared print of the same finger as this slot's, under a number
// other than id: 0 for none, -1 when the search failed. Copies in higher slots
// were noted when they arrived.
int searchOtherIds(uint16_t slot, uint16_t id) {
  const uint8_t *uid = uidAt(slot); if (!uid) return 0;
  if (!noteSameFinger(slot, uid, id, false)) return -1;
  for (uint16_t i = 0; i < twinCount; ++i) {
    const uint8_t *partner = partnerOf(i, uid);
    uint16_t person, place; int entry;
    if (partner && numberOf(partner, person, entry, place) && entry >= 0 && person && person != id) return person;
  }
  return 0;
}
