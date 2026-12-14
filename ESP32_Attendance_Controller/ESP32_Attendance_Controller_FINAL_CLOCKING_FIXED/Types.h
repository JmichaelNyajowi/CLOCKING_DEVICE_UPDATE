#pragma once
#include <Arduino.h>
#include "Timing.h"
struct Profile { String name, number, position; };
// One shared record: a fingerprint of the system, or the deletion of one.
struct Entry {
  uint8_t uid[16] = {}, origin[6] = {}, hash[32] = {};
  uint64_t version = 0;
  uint16_t slot = 65535;
  uint8_t op = 0;
  bool usefulProfile = false;
  // The organisation's ID number. It travels with the print and does not
  // depend on which sensor slot a terminal stores it in.
  uint16_t person = 0;
  // Prints enrolled on purpose under one ID share a group. Two groups under
  // one ID mean two people may have been given the same number.
  uint32_t group = 0;
  // Enrolled while no other terminal of the system was in reach.
  bool alone = false;
  // A deletion made by wiping everything, not by deleting one person: its number is not reusable.
  bool wiped = false;
};
// A print of this terminal's own sensor that the system does not hold. It is
// never sent, deleted or moved by syncing.
struct LocalPrint {
  uint8_t uid[16] = {};
  uint16_t slot = 0;
  uint16_t id = 0;    // 0 until someone gives it an ID number
  uint8_t flags = 0;  // LOCAL_CONFIRMED, LOCAL_HELD
};
// CONFIRMED: an administrator said this print belongs to whoever has the ID.
// HELD: sharing stopped here and waits for an administrator.
// ORPHAN: held because the same finger was deleted elsewhere under another ID.
// PROVISIONAL: the number is only the old sensor slot, given automatically.
constexpr uint8_t LOCAL_CONFIRMED = 1, LOCAL_HELD = 2, LOCAL_ORPHAN = 4, LOCAL_PROVISIONAL = 8;
struct Peer {
  uint8_t id[6] = {}, digest[32] = {};
  IPAddress ip;
  uint32_t seen = 0, attempt = 0;
  bool used = false;
  bool ready = true, compatible = true;
  uint8_t readiness = 0;
  // Which system the terminal belongs to, and how far (0 none, 1 joining, 2 member).
  uint64_t fleet = 0;
  uint8_t member = 0;
  char label[3] = {};
  // The last catalog of this peer that ours is known to contain completely.
  uint8_t covered[32] = {}, walkDigest[32] = {};
  // Records the current walk could not take: 1 no room, 2 unsent there, 4 set aside.
  uint8_t walkMissing = 0;
  bool awaitingVerification = false;
  Entry awaitingRecord;
  // An interrupted catalog walk continues after this identity.
  bool resume = false;
  uint8_t resumeCursor[16] = {};
  uint16_t retryMs = 5000;
};
