# Installing the attendance terminals

Each terminal is an **ESP32** and an **Arduino Mega 2560**. Both need the new
code. Everything here is done with the Arduino IDE and the keypad.

Firmware **1.2** (`production-1.2-20261212`). Terminals in different buildings find
each other even when the Wi-Fi gives each building, or each access point, a
different subnet, and find each other again when their addresses change (section
4a). The home screen header shows which terminals are in reach. Try two real
terminals in **different buildings** fully before doing the rest.
The home screen shows the terminal's label and **v1.2**; every terminal must show
the same version. **Update every terminal, both boards:** a terminal left on 1.0 or
1.1 cannot take part, and the others show **OLD TERMINAL NEARBY** when they hear it.
**Boards differ: upload both** means the ESP32 and the Mega of that terminal run
different versions.

**Every upload is a clean install.** Whenever a new build is uploaded to the ESP32,
the ESP32 erases its own records and settings and, at its first start, clears the
fingerprint sensor (section 5). All people are enrolled again, on any terminal,
with ID numbers from 1. Terminals running older test versions (1.x, 2.x) cannot
take part in the same system: they ignore each other, so reinstall all of them.

## 1. What to install in the Arduino IDE

**Boards Manager**

| Package | Version |
|---|---|
| esp32 by Espressif Systems | **2.0.17** (not 3.x or newer: the sketch will not build) |
| Arduino AVR Boards | 1.8.x |

If a newer esp32 package is installed, pick 2.0.17 in the version list and
press Install; it replaces the newer one.

**Library Manager** (these versions were used; accept "Install all" for
dependencies)

| Library | Version |
|---|---|
| Adafruit Fingerprint Sensor Library | 2.1.4 |
| MCUFRIEND_kbv | 3.0.0 |
| Adafruit GFX Library | 1.13.0 |
| Adafruit BusIO | 1.17.4 |
| Keypad | 3.1.1 |
| ArduinoJson | 7.4.3 |

## 2. Before the first upload

- **A terminal whose sensor holds fingerprints that matter must be backed up
  first** (`release\FLASHING.md`, section 0). Version 1.0 clears the sensor on its
  first start. Nothing else warns you.
- **`Secrets.h`** (this folder) holds the Wi-Fi name, Wi-Fi password and the
  key the terminals share. Upload every terminal with the same file. Do not
  change the key: a terminal with a different key cannot join the others. Keep
  the file private.
- **Wi-Fi:** 2.4 GHz. All terminals on the same Wi-Fi name. Buildings may be on
  different subnets (for example 172.16.96.x and 172.16.120.x); nothing needs
  to be set for that. The network must let devices talk to each other (no "client
  isolation") and pass UDP 4140 and TCP 4141 between buildings.
- **Tell the network administrators** that a terminal which knows no other terminal
  searches the campus addresses once: about 100 small UDP packets a second to
  port 4140, for at most about 20 minutes, ending at the first terminal that
  answers (section 4a). Otherwise it may be taken for an attack.
- **Server address:** set near the top of the `.ino`. `USE_LOCAL_SERVER 1` sends
  to the test PC `grand-regent.local`. `USE_LOCAL_SERVER 0` sends to the other
  address written below it. One terminal can also be changed over USB
  (section 8).

## 3. Uploading one terminal

Connect **one board by USB at a time**.

### Mega 2560
1. Open `Promini_Mega2560_With_SERVER_ERROR.ino`.
2. Tools → Board → **Arduino Mega or Mega 2560**. Choose the port. Upload.

### ESP32
1. Open `ESP32_Attendance_Controller_FINAL_CLOCKING_FIXED.ino`.
2. Set this terminal's label, **different on every terminal**, in `UnitLabel.cpp`:
   `const char unitLabelText[] = "A";` (a letter, or a letter and one more
   letter or digit). `flash_esp32.ps1` does this by itself.
3. Tools → Board → **ESP32 Dev Module**. Flash Size 4MB. Leave Partition Scheme
   on Default: the `partitions.csv` in this folder is used automatically. Keep
   that file with the sketch.
4. **Tools → Erase All Flash Before Sketch Upload → Enabled.** Upload. If it cannot
   connect, hold BOOT while it starts. (Even with it Disabled, a new build wipes
   the records and settings by itself at its first start; Enabled is the surest.)

Write the label on the terminal.

## 4. Building the system

All terminals together form one **system** that shares fingerprints. No terminal
is the master.

1. Power **one** terminal. (On its very first start it first shows **FIRST START,
   Clearing this sensor**; keep the power on.) It then searches the other
   buildings: **NOT IN A SYSTEM, Searching the other buildings, n% searched**.
2. This is the first terminal of all, so there is nothing to find: press **A**
   (*Skip, 1st unit only*), enter the keypad password (`default_password` in the
   Mega sketch) and press D, then **A**, then **D**. It shows **TERMINAL READY**.
   (Waiting instead also works: after the search, up to about 20 minutes, it shows
   **NO SYSTEM FOUND**; then press A, password, D, A, D.)
3. Do this on **one terminal only, once**. Two systems are never merged. On every
   other terminal, never press A on the search screen: let it search.
4. Power the other terminals, in any building. Each clears its own sensor (first
   start only), finds the system (nearby at once, in another building usually
   within a few minutes), joins and copies the fingerprints **by itself, with no
   key press**.

## 4a. Terminals in other buildings

A terminal hears the terminals of its own subnet at once. Those in other subnets
it learns of as follows; nothing needs to be typed, and no address is ever set by
hand (addresses change, for example whenever a device moves to another access point):

- Every terminal keeps a list of **all members of its system** (label, last
  address), kept across restarts, and passes it on to the others. A terminal that
  knows one member therefore knows them all, in every building.
- After a restart it tries the members' last addresses first.
- A terminal that knows no other terminal at all **searches** the campus addresses:
  every address of the /16 around its own (for 172.16.111.251 that is 172.16.0.0
  to 172.16.255.255), its own subnet left out, nearest first. It stops at the
  first terminal that answers.
- A member that has not heard **any one member** of its list for 10 minutes (that
  member's address changed, or a group of terminals lost touch with another group)
  searches too, and stops as soon as a missing member answers. At most once an
  hour, then less often (2, 4 ... up to 24 hours) while one stays missing. A member
  not heard for 7 days is dropped from the list. When a terminal is taken out of
  service for good, `FORGET_MEMBER <label>` (section 8) on every terminal stops
  the searching for it at once (on only some, the others pass it on again).
- If the buildings use addresses outside that /16, set the range with
  `SCAN_RANGE` (section 8).

The header of the home screen shows, at the far right of the Wi-Fi line, how many
terminals of the system are in reach (this one included) out of how many it knows,
and their labels, for example `5/6: A C D E G B?`:

- `B?`: a member not heard just now (switched off, or out of reach).
- `B*`: a terminal whose fingerprint list differs from this one's just now (it is
  copying, or an update is on its way); it goes away by itself.
- `+` at the end: more labels than fit. `SYNC_STATUS` lists every member with its
  last address.

Every terminal should show the same total. One showing fewer than the others, or
`?` marks that stay, means a terminal is not reached: see `SYNC_STATUS`.

A terminal that has not joined a system **publishes nothing**: it cannot
enroll, clock or delete until it has copied the whole system. When it is ready
the screen shows **TERMINAL READY**.

## 5. First start of a terminal (automatic, once)

The first time a freshly uploaded ESP32 starts, it deletes every print that is in
its sensor, one slot at a time, and checks each deletion. This needs no key press
and nothing to type. It happens once:

- **After every upload of a new build** (the ESP32 notices the build changed).
- **After `LEAVE_SYSTEM`** (section 8): the terminal becomes a clean unit again
  and clears its sensor before it joins anything.

It never happens on later restarts or power cuts of the same build.
A power cut during the clearing is safe: it carries on at the next start.

A print that shows up in a sensor **later** and is in no record (for example one
left by a power cut at the very moment of enrolling) is kept as an *unnumbered*
print. It records nothing: the screen says **NO ID NUMBER YET**. Give it a
number with `#`, password, **B**, place the finger.

## 6. Daily use

| Task | Keys |
|---|---|
| Clock in / out | Place finger (the screen shows the ID), then **A** = in, **B** = out. `*` records nothing, so it also serves as a test |
| List every print and its ID | `#`, password, **C** |
| Enroll new people | **1**, password; scan twice. The ID is given by the system (next free number, starting at 1) and shown when saved. No questions are asked. **A: Enroll another** goes straight to the next person (the password is typed once); when everyone is enrolled, **D: Send updates** sends them all to the other terminals at once |
| Send the people just enrolled | **D** on the ENROLLMENT SAVED screen |
| Reuse a deleted ID | **2**, password. Lists the numbers of people deleted one by one (not by wiping everything); type one and **D**, then scan twice |
| Add a second finger just after enrolling | **B** |
| Enroll another person right after | **A** |
| Delete one person everywhere | `#`, password, **A**, **A**, type ID, D, **A** to confirm |
| Delete all shared prints | `#`, password, **A**, **B**, **A** to confirm |
| See, fix or change the ID of a finger | `#`, password, **B**, place the finger, then **A** |
| Reset this unit | `#`, password, **D**, **A**, then **D** to confirm. Erases this unit's prints and its memory (not the firmware) and restarts it as a new unit, which then joins the system and copies its prints again. If some prints exist only on this unit, the screen says how many before the last confirmation. Other terminals are not touched |

- The `#` admin menu stays open: a page that fails or is cancelled (for example a finger
  that is not found) returns to it, and `*` leaves it. Nothing in 1.0 needs a C key.
- ID numbers are **1 to 65535**. The system gives the next number: one more than
  the highest ever used. A number freed by deleting one person is never handed to a new person by key 1; it is listed in the reuse menu (key **2**), and only there. Deleting everything (Delete all) starts the numbering again at 1 and frees nothing: those numbers are not listed for reuse, and neither are numbers deleted by hand before the wipe. The keypad
  does not ask you to type a number. A number freed by a deletion is only used when chosen in the reuse menu.
- **Enrollments are sent at the end.** After each person the screen says
  **ENROLLMENT SAVED** with the **ID number** and *Not sent yet: n new*. The people
  are on this terminal only until they are sent. Choose:
  - **A: Enroll another**, **B: 2nd finger, same ID**: go on with the batch
    (up to 20 new people; then send).
  - **D: Send updates**: sends the whole batch and waits for the other terminals:
    **UPDATES SENT** (every terminal in reach holds them) or **STILL SENDING**
    (they follow by themselves; wait a minute before relying on them elsewhere).
  - `*`, or no key for 30 seconds: back to the home screen, and the batch goes out
    by itself a moment later (without the confirmation screen). A scan cancelled or
    failed in the middle of a batch first asks **SEND UPDATES NOW?** (D sends, `*`
    leaves it to go out by itself). Nothing enrolled is ever lost or kept back.
  - Until sent, the header says *Changes not sent yet*.
- **Deletions are sent at once**, as before.
- **Two terminals enrolling at the same moment** are told apart: if both gave the
  same number, the print made later takes the next free one when it is sent. The
  send screen then says so, for example *ID 12 is now ID 14* (a second finger
  enrolled in the batch moves with it). Use the number shown after sending.
- If the two scans do not match (or one cannot be read), the screen says **SCAN DID NOT WORK**:
  **A** tries once more with the same finger, `*` cancels. A second failure shows the error and
  goes back.
- A second finger for a person: press **B** right after saving. It keeps the same
  ID, and is sent with the batch.
- A terminal that was off catches up when it is powered again.

## ID conflicts

Terminals that could not hear each other can bring IDs that disagree (two people
who were each enrolled on a terminal that was cut off, with the same number).
Nothing is posted for a finger in doubt, and no print is changed or deleted
until an administrator answers. One exception: when two people were enrolled
under one ID, and just one of the two enrollments was made while the other
terminals were in reach, that person **keeps clocking** and only the one enrolled
while cut off waits. To answer, press `#`, enter the password, **B** (check a
finger), place the finger and press **A** on THIS FINGER.

| Screen | Meaning | Answer |
|---|---|---|
| ID NEEDS CHECKING, then **ID GIVEN TWICE** | One ID, two enrollments. "Sensor: same finger" means it is likely one person | **A** all are this person, **B** give this finger a new ID |
| TWO IDS, ONE FINGER, then **SAME FINGER, TWO IDS** | One finger is stored under two IDs | Choose the ID to keep, confirm with `#`. Every copy of the finger gets it |

- **Deleting a person** whose finger is also stored under another ID shows
  **FINGER HAS 2 IDS**: **A** deletes both (use this when the person leaves),
  **B** deletes only the ID you typed and the finger keeps clocking as the other,
  `*` cancels.
- `SYNC_STATUS` lists every conflict on a line starting `CONFLICT:`.
- The sensor decides what is "the same finger". If it is really two people, delete
  one of them and enroll that person again with a different finger.
- A terminal that hears no other asks **NO OTHER TERMINALS, A: Enroll anyway**
  before enrolling. Only do that if you accept that its number may change when it
  reconnects.

The server receives, for each clocking,
`fingerId=<ID><terminal label>&direction=1` (in) or `0` (out), for example
`fingerId=42B&direction=1`. Before using a two-character label, check that the
server accepts it, and whether it accepts the numbers 1, 2, ... as new people.

Limits: 550 shared fingerprints (or the sensor's size if smaller), 64 terminals.

If the correct password is refused, check that the keypad connector is not
plugged in reversed: some keys then read as others.

## 7. Setup screens

| Screen | What to do |
|---|---|
| NOT IN A SYSTEM / Looking for other terminals | Wait |
| NOT IN A SYSTEM / Searching the other buildings | Wait (up to about 20 minutes). **A** skips the search: only on the very first terminal of all |
| FIRST START / Clearing this sensor | Wait, keep power on (first start only) |
| NOT IN A SYSTEM YET (when pressing # or 1) | This terminal has not joined; wait for TERMINAL READY |
| NO OTHER TERMINALS (when enrolling) | This terminal no longer hears the others: check Wi-Fi and their power. **A** enrolls anyway |
| SENSOR CHANGED | Another sensor was fitted. Wait while the system's prints are written to it; clocking works print by print as each is restored |
| NO SYSTEM FOUND | Check the others are on. Press A only if no system exists anywhere |
| SYSTEM FOUND / COPYING FINGERPRINTS | Wait, keep power on |
| COPY PAUSED | Power the other terminals |
| COPY INCOMPLETE | A tries again. B continues without the missing prints |
| TWO SYSTEMS FOUND | Power one system off. To move a terminal, use `LEAVE_SYSTEM` |
| LABEL IN USE | Change the label in `UnitLabel.cpp` and upload |
| OTHER TERMINAL FOUND / Security key differs | Upload with the same `Secrets.h` |
| OTHER TERMINAL FOUND / Sensor settings differ | The sensor does not match the others |
| NO UNIT LABEL | Set the label in `UnitLabel.cpp` and upload |
| OLD DATA ON ESP32 | Upload the ESP32 again with Erase All Flash enabled |
| OLD TERMINAL NEARBY | A terminal in reach runs older firmware and cannot take part: upload both of its boards (`SYNC_STATUS` shows its address) |
| SENSOR NOT READY | Check the sensor wiring |
| STORAGE FAULT | Do not erase. Read `SYNC_STATUS` first |

## 8. USB commands (ESP32)

Serial Monitor on the ESP32 port, **115200 baud**, line ending **New Line**.

| Command | Effect |
|---|---|
| `SYNC_STATUS` | Version, label, server, system, prints, other terminals (with their addresses), the search of other buildings, last error |
| `SCAN_NOW` | Search the other buildings now |
| `SCAN_STOP` | Stop a search. On a terminal not in a system, a new system may then be started |
| `FORGET_MEMBER B` | Drop a terminal (by label or by MAC) from this terminal's list of members, so it is no longer searched for. Use for a unit taken out of service, on each terminal still listing it, or wait 7 days |
| `SCAN_RANGE 172.16.0.0/16` | Addresses to search (up to 4, separated by commas, /16 to /30). `SCAN_RANGE DEFAULT`: the /16 around this terminal's address. `SCAN_RANGE` alone shows the range |
| `SET_SERVER http://host:port/path` | Use another server on this terminal. `SET_SERVER DEFAULT` returns to the built-in one |
| `SET_ID B` | Change the label without uploading (a changed label in `UnitLabel.cpp` replaces it) |
| `FOUND_SYSTEM` | Same as starting a new system on the keypad |
| `LEAVE_SYSTEM` | Leave the system and become a clean unit: its records are dropped, and the **sensor is cleared at the next start** before it joins anything. Power the old system off, or it rejoins |
| `TAKE_LABEL` | Let a replacement unit take the label of a dead one |
| `SYNC_AUDIT` | Check the sensor against the records |
| `SYNC_COMPACT` | Retire old deletion records now (also happens by itself above 800 records) |
| `SYNC_RETRY_ASIDE` | Ask again for updates that could not be applied |
| `SYNC_INIT` | Only when the sync storage is unusable: resets ESP32 files, not the sensor |

The old `IMPORT_MAP` commands are gone: there are no old prints to give numbers
to.

The sensor rewrites a stored print a little each time it recognises it. A print
on a terminal can therefore differ from the copy it received, and `SYNC_AUDIT`
shows it as `shared_adjusted_by_sensor`. This is normal.

## 9. Updating later

A new upload is a clean install (section 5): its records are erased and its sensor
is cleared again. Keep the same `Secrets.h` and `partitions.csv`, and check
the label in `UnitLabel.cpp` matches the terminal being uploaded.

Update **every terminal the same day**, both boards, then enrol everyone again.

## 10. Things to know

- **One system only.** Two systems are never merged. If a second one was started
  by mistake, send `LEAVE_SYSTEM` to each of its terminals while the other system
  is on; each clears its sensor and joins the first system as a new terminal.
  People enrolled only on that second system must be enrolled again.
- **Labels must differ**, across all buildings. A duplicate is noticed only while
  both are online; two terminals with one letter post as one.
- **Terminals in another building missing from the header:** check `SYNC_STATUS`
  ("Other subnets", and the peers marked "other subnet"); `SCAN_NOW` searches again.
- **A deleted person can still clock** on a terminal that reaches the server but
  not the other terminals, until it hears them again. Delete with the others on.
- **A swapped or emptied sensor** is noticed and refilled from the ESP32's
  records.
- **Replacing an ESP32:** erase and upload as new, with the old label, then send
  `TAKE_LABEL`.
- **Deletion records** are retired in time, so the list of records does not fill
  up. The number of live prints stays limited to 550.
- Sensor notepad page 15 holds a tag by which a terminal knows its own sensor.
- **Prints are only in the sensors and the ESP32 records.** Back up a unit before
  any erase or clean install if its prints matter.
