#pragma once
// Prints in this sensor that the system does not hold: an old unit's own
// people, or prints found without a record. Syncing never sends, deletes or
// moves them. The list is one file, replaced atomically.
LocalPrint *locals = nullptr;
uint16_t localCount = 0;
constexpr uint8_t LOCAL_BYTES = 21;
void packLocal(const LocalPrint &l, uint8_t *out) {
  memcpy(out, l.uid, 16); put16(out + 16, l.slot); put16(out + 18, l.id); out[20] = l.flags;
}
bool saveLocals();
bool loadLocals() {
  localCount = 0;
  if (!locals) return fail("Insufficient memory for this unit's own prints");
  if (!LittleFS.exists("/at-local")) return true;
  File f = LittleFS.open("/at-local", "r");
  uint8_t item[LOCAL_BYTES], digest[32], stored[32];
  if (!f || f.read(item, 6) != 6 || (memcmp(item, "AL01", 4) && memcmp(item, "AL02", 4))) return fail("Damaged list of this unit's own prints");
  bool earlier = item[3] == '1'; // Written before old prints were numbered.
  uint16_t count = be16(item + 4);
  if (count > MAX_SLOTS || f.size() != 6UL + count * uint32_t(LOCAL_BYTES) + 32) { f.close(); return fail("Damaged list of this unit's own prints"); }
  mbedtls_sha256_context ctx; mbedtls_sha256_init(&ctx); mbedtls_sha256_starts(&ctx, 0);
  mbedtls_sha256_update(&ctx, item, 6);
  bool ok = true;
  for (uint16_t i = 0; i < count && ok; ++i) {
    ok = f.read(item, LOCAL_BYTES) == LOCAL_BYTES;
    mbedtls_sha256_update(&ctx, item, LOCAL_BYTES);
    LocalPrint &l = locals[i];
    memcpy(l.uid, item, 16); l.slot = be16(item + 16); l.id = be16(item + 18); l.flags = item[20];
    ok = ok && l.slot < MAX_SLOTS;
  }
  mbedtls_sha256_finish(&ctx, digest); mbedtls_sha256_free(&ctx);
  ok = ok && f.read(stored, 32) == 32 && !memcmp(stored, digest, 32);
  f.close();
  if (!ok) return fail("Damaged list of this unit's own prints");
  localCount = count;
  if (!earlier) return true;
  for (uint16_t i = 0; i < localCount; ++i) if (!locals[i].id && !locals[i].flags && locals[i].slot) { locals[i].id = locals[i].slot; locals[i].flags = LOCAL_PROVISIONAL; }
  settings.putBool("inventoried", true);
  return saveLocals();
}
bool saveLocals() {
  File f = LittleFS.open("/at-local.tmp", "w");
  bool ok = bool(f);
  if (ok) {
    mbedtls_sha256_context ctx; mbedtls_sha256_init(&ctx); mbedtls_sha256_starts(&ctx, 0);
    uint8_t item[LOCAL_BYTES] = {'A', 'L', '0', '2'}, digest[32];
    put16(item + 4, localCount);
    ok = f.write(item, 6) == 6; mbedtls_sha256_update(&ctx, item, 6);
    for (uint16_t i = 0; i < localCount; ++i) {
      packLocal(locals[i], item);
      ok = ok && f.write(item, LOCAL_BYTES) == LOCAL_BYTES; mbedtls_sha256_update(&ctx, item, LOCAL_BYTES);
    }
    mbedtls_sha256_finish(&ctx, digest); mbedtls_sha256_free(&ctx);
    ok = ok && f.write(digest, 32) == 32;
    f.close();
    ok = ok && LittleFS.rename("/at-local.tmp", "/at-local");
  }
  if (ok) return true;
  loadLocals(); // Memory must say what the file says.
  return fail("Cannot save the list of this unit's own prints");
}
int findLocalSlot(uint16_t slot) { for (uint16_t i = 0; i < localCount; ++i) if (locals[i].slot == slot) return i; return -1; }
int findLocalUid(const uint8_t *uid) { for (uint16_t i = 0; i < localCount; ++i) if (!memcmp(locals[i].uid, uid, 16)) return i; return -1; }
bool addLocal(const uint8_t *uid, uint16_t slot, uint16_t id = 0, uint8_t flags = 0) { // Sorted by slot.
  if (!locals || localCount >= MAX_SLOTS) return fail("Too many prints in this sensor");
  uint16_t at = 0; while (at < localCount && locals[at].slot < slot) ++at;
  for (uint16_t i = localCount; i > at; --i) locals[i] = locals[i - 1];
  memcpy(locals[at].uid, uid, 16); locals[at].slot = slot; locals[at].id = id; locals[at].flags = flags;
  ++localCount; return true;
}
bool isProvisional(const LocalPrint &l) { return l.flags & LOCAL_PROVISIONAL; }
void eraseLocalAt(uint16_t index) { for (uint16_t i = index + 1; i < localCount; ++i) locals[i - 1] = locals[i]; --localCount; }
bool dropLocalSlot(uint16_t slot) {
  int i = findLocalSlot(slot); if (i < 0) return true;
  eraseLocalAt(i); return saveLocals();
}
// The ID was deleted from the system: a print kept here must not go on posting it.
// The print itself stays in the sensor.
bool unmapLocals(uint16_t person, bool typedHere = false) {
  bool changed = false;
  // An old slot number is not the system's ID, unless someone here typed it.
  for (uint16_t i = 0; person && i < localCount; ++i) if (locals[i].id == person && (typedHere || !(locals[i].flags & LOCAL_PROVISIONAL))) {
    locals[i].id = 0; locals[i].flags = 0; changed = true;
    logEvent("LOCAL_UNMAPPED", "slot=" + String(locals[i].slot) + " id=" + String(person) + "; ID deleted, print kept");
  }
  return !changed || saveLocals();
}
bool localUses(uint16_t id, int exceptSlot) {
  for (uint16_t i = 0; id && i < localCount; ++i) if (locals[i].id == id && int(locals[i].slot) != exceptSlot) return true;
  return false;
}
uint16_t localsMapped() { uint16_t n = 0; for (uint16_t i = 0; i < localCount; ++i) if (locals[i].id) ++n; return n; }
uint16_t localsHeld() { uint16_t n = 0; for (uint16_t i = 0; i < localCount; ++i) if (locals[i].flags & LOCAL_HELD) ++n; return n; }
void logMapping(uint16_t slot, uint16_t id, bool add) {
  File f = LittleFS.open("/at-import-map", "a"); if (!f) return;
  String line = String(slot) + "," + String(id) + (add ? ",ADD\n" : "\n");
  f.write(reinterpret_cast<const uint8_t *>(line.c_str()), line.length()); f.close();
}
