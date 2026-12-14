# Mega compilation

Select **Arduino Mega or Mega 2560** in Arduino IDE.

The error `invalid character '\x00' looking for beginning of value` during
`Detecting libraries used...` indicates invalid JSON in Arduino's generated
build cache. The sketch and its header were checked and contain no null bytes.

Adding this note changes the sketch's file list so Arduino rebuilds its cache.
If the error returns, close Arduino IDE and rename the affected sketch's build
cache directory under `%LOCALAPPDATA%\arduino\sketches`, then reopen and Verify.
Keep the sketch, installed libraries, and board packages intact.
