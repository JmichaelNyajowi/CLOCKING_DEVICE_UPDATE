#pragma once
// The sensor carries a tag in its notepad. Another sensor, or this one after use
// on another terminal, has a different tag: its slots are then not what the
// records say, so it is rebuilt from them before anything on it is trusted.
// A sensor that was only emptied keeps its tag; its missing prints are put back.
constexpr uint8_t SENSOR_PAGE = 15;
bool readTag(uint8_t *tag) {
  uint8_t cmd[] = {0x19, SENSOR_PAGE};
  if (command(cmd, 2) != 0) return false;
  if (replyLength != 33) return fail("Unexpected sensor notepad length");
  memcpy(tag, reply + 1, 32); return true;
}
bool writeTag(const uint8_t *tag) {
  uint8_t cmd[34] = {0x18, SENSOR_PAGE}; memcpy(cmd + 2, tag, 32);
  return command(cmd, sizeof(cmd)) == 0;
}
bool startSensorCheck(bool swapped) {
  if (swapped) {
    // What was known about its own prints belongs to the other sensor.
    localCount = 0; if (!saveLocals()) return false;
    settings.putBool("inventoried", true); // Prints found on it get no ID by themselves.
    if (LittleFS.exists("/at-pending")) { LittleFS.remove("/at-aside"); LittleFS.rename("/at-pending", "/at-aside"); pendingProgressActive = false; }
    rescanTwins(); guardSwapped = true; notice("SENSOR");
    logEvent("SENSOR_CHANGED", "another sensor; it is rebuilt from the records, other prints on it get no ID");
  }
  inventoryAdopted = false; guardActive = true; guardCursor = 0;
  return true;
}
bool checkSensorTag() {
  uint8_t kept[32], found[32];
  if (settings.getBytes("tag", kept, 32) != 32) { // First use: this sensor is the terminal's own.
    esp_fill_random(kept, 32);
    if (!writeTag(kept)) { lastError = ""; logEvent("SENSOR_TAG", "this sensor keeps no tag; a swapped sensor will not be noticed"); return true; }
    return settings.putBytes("tag", kept, 32) == 32 || fail("Cannot save the sensor tag");
  }
  if (!readTag(found)) return false;
  if (!memcmp(kept, found, 32) || guardSwapped) return true;
  return startSensorCheck(true);
}
// To be called before a sensor slot is believed.
bool sensorTrusted() {
  if (!connected && !probe()) return false;
  if (!fsReady || !catalogReady) return fail("Sync storage unavailable");
  if (!checkSensorTag()) return false;
  if (sensorDue) { if (!guardActive && !startSensorCheck(false)) return false; sensorDue = false; }
  return true;
}
// Puts back at most one print per call.
bool sensorStep() {
  if (!guardActive) return true;
  if (!guardSwapped && (LittleFS.exists("/at-pending") || LittleFS.exists("/at-clear"))) return true;
  uint8_t bits[128]; if (!readIndex(bits)) return false;
  for (; guardCursor < entryCount; ++guardCursor) {
    const Entry e = entries[guardCursor];
    if (e.op != 1) continue;
    bool mine = e.slot < capacity && entryForSlot(e.slot) == int(guardCursor);
    bool here = mine && occupied(bits, e.slot);
    if (here && !guardSwapped) continue;
    if (!loadRecord(guardCursor)) return false;
    uint16_t n = be16(recordBuffer + 31);
    if (here) {
      int held = slotHolds(e.slot, e.uid, recordBuffer + 35, n);
      if (held < 0) return false;
      if (held) { ++guardCursor; return true; }
    }
    // Its slot is empty, taken by a newer record, or holds someone else's print.
    int target = mine && !occupied(bits, e.slot) ? int(e.slot) : freeSlot();
    if (target < 0) return false;
    memcpy(templateData, recordBuffer + 35, n);
    if (!storeTemplate(target, templateData, n)) return false;
    Entry moved = e; moved.slot = target;
    if (target != int(e.slot) && (!writeStored(recordPath(e.uid), recordBuffer, recordLength, moved) || !upsertEntry(moved))) return false;
    logEvent("SENSOR_RESTORED", "uid=" + hexText(e.uid,16) + " slot=" + String(target));
    inventoryAdopted = false; ++guardCursor; return true;
  }
  if (guardSwapped) {
    uint8_t kept[32];
    if (settings.getBytes("tag", kept, 32) != 32 || !writeTag(kept)) return false;
    rescanTwins();
  }
  guardActive = guardSwapped = false;
  logEvent("SENSOR_CHECKED", "records and sensor agree");
  return true;
}
