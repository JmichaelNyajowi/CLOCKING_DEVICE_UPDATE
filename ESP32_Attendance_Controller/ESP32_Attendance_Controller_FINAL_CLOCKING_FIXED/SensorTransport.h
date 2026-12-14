bool probe() {
  connected = false;
  if (!sensorSelected) return fail("Choose the connected sensor and click Connect / check sensor first.");
  uint8_t password[] = {0x13, uint8_t(SENSOR_PASSWORD >> 24), uint8_t(SENSOR_PASSWORD >> 16),
    uint8_t(SENSOR_PASSWORD >> 8), uint8_t(SENSOR_PASSWORD)};
  if (command(password, sizeof(password)) != 0) return false;
  const uint8_t params[] = {0x0F};
  if (command(params, 1) != 0) return false;
  if (replyLength != 17) return fail("Unexpected system parameter length.");
  systemID = be16(reply + 3); capacity = be16(reply + 5); securityLevel = be16(reply + 7);
  uint16_t packetCode = be16(reply + 13);
  if (!capacity || capacity > MAX_SLOTS || packetCode > 3) return fail("Unsupported sensor capacity or packet size.");
  packetBytes = 32U << packetCode;
  connected = true; sensorDue = true; // It may not be the same sensor.
  return true;
}
bool readIndex(uint8_t *bits) {
  memset(bits, 0, 128);
  for (uint16_t page = 0; page < (capacity + 255) / 256; ++page) {
    uint8_t cmd[] = {0x1F, uint8_t(page)};
    if (command(cmd, 2) != 0) return false;
    if (replyLength != 33) return fail("Unexpected index table length.");
    memcpy(bits + page * 32, reply + 1, 32);
  }
  return true;
}
bool occupied(const uint8_t *bits, uint16_t id) { return bits[id / 8] & (1U << (id % 8)); }
bool loadTemplate(uint16_t id, uint8_t *data, uint16_t &total) {
  uint8_t load[] = {0x07, 1, uint8_t(id >> 8), uint8_t(id)};
  if (command(load, 4) != 0) return false;
  const uint8_t up[] = {0x08, 1};
  if (command(up, 2) != 0) return false;
  total = 0;
  while (true) {
    uint8_t type, chunk[256]; uint16_t n;
    if (!receivePacket(type, chunk, n)) return false;
    if ((type != 0x02 && type != 0x08) || !n || total + n > MAX_TEMPLATE_BYTES) {
      char detail[120];
      snprintf(detail, sizeof(detail), "Template transfer: packet type 0x%02X, payload %u, received %u bytes (limit %u).", type, n, total, MAX_TEMPLATE_BYTES);
      return fail(detail);
    }
    memcpy(data + total, chunk, n); total += n;
    if (type == 0x08) break;
  }
  Serial.printf("Template ID %u: %u bytes\n", id, total);
  return total > 0 || fail("Sensor sent an empty template.");
}
// Puts a template into the sensor's working buffer 1. Nothing is stored.
bool fillBuffer(const uint8_t *data, uint16_t length) {
  const uint8_t down[] = {0x09, 1};
  if (command(down, 2) != 0) return false;
  for (uint16_t pos = 0; pos < length; pos += packetBytes) {
    uint16_t n = min(packetBytes, uint16_t(length - pos));
    sendPacket(pos + n == length ? 0x08 : 0x02, data + pos, n);
  }
  // DownChar has a readiness ACK; no final success ACK is specified. Allow
  // reception to finish.
  delay(200);
  return true;
}
// Stores a template, then reads the entire stored template back.
bool storeTemplate(uint16_t id, const uint8_t *data, uint16_t length) {
  if (!fillBuffer(data, length)) return false;
  uint8_t save[] = {0x06, 1, uint8_t(id >> 8), uint8_t(id)};
  if (command(save, 4) != 0) return false;
  uint16_t checkLength;
  if (!loadTemplate(id, verifyData, checkLength)) return false;
  return (checkLength == length && memcmp(verifyData, data, length) == 0) || fail("Stored template differs from backup; verification failed.");
}
