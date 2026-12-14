# Mega 2560 half of the attendance terminal

Full instructions are in `INSTALL.md` in the ESP32 project folder
(`ESP32_Attendance_Controller_FINAL_CLOCKING_FIXED`). Update both boards of a
terminal together: older ESP32 code does not work with this sketch, or the
reverse.

- Board: **Arduino Mega or Mega 2560**
- Libraries (Library Manager): Adafruit Fingerprint Sensor Library 2.1.4,
  MCUFRIEND_kbv 3.0.0, Adafruit GFX Library 1.13.0, Adafruit BusIO 1.17.4,
  Keypad 3.1.1, ArduinoJson 7.4.3
- Connect one board by USB at a time.

If Verify fails with a library detection error, see `BUILD-NOTES.md`.
