# APRS notification and received-data tests

Configure this directory with CMake, build, and run CTest. The first executable
checks the bounded notification queue's category, popup/sound, ignore and
overflow rules. The second uses the production AX.25 decoder, APRS service and
file store, with a synthetic packet port. It creates a fresh private state
directory under the build directory for every invocation.

The received-data case covers decoded position and status reports, typed
callsign/SSID and destination preservation, persisted ignore state, exact SSID
isolation, retained private messages, duplicate suppression, malformed position
rejection, frame release and zero transmit submissions. These binaries also
run on Linux ARM64; invoke the received-data executable with an existing private
parent directory argument.

No Bluetooth connection, RF transmission or installed application state is
used. The seven-category queue matrix is not a claim that all APRS packet
encodings have been exercised through the decoder.
