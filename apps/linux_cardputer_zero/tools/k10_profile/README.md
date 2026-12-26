# Optional UV-K10 Pro coexistence profile for Cardputer Zero

This device-specific helper is installed separately from Trail Mate. It was
tested on Raspberry Pi Compute Module 0 Rev 1.0 with the internal hci0,
brcmfmac wlan0, BlueZ, and user pi (UID 1000). The normal application runs
without administrative privileges. The optional system service adjusts the
Wi-Fi coexistence setting and one Bluetooth peer's connection parameters.

Use only on boards whose normal per-peer interval range is 24–40 units,
latency is zero and supervision timeout is 42 units. The helper restores
these measured values, not arbitrary custom parameters. The active profile
retains the interval range and sets supervision to 500 units (5 seconds).
It saves the initial btc_mode value (0 or 1) and selects 1 while active.
This setting affects the shared controller, including other Wi-Fi traffic.
No firmware image or board NVRAM file is rewritten.

## Setup

On the device, first start Trail Mate and select the public-address radio in
Extensions → Menu → Radio adapters. The default APRS store must already exist.
Install from a trusted local copy of this directory with Unix line endings.
The device needs Python 3, iw, bluetoothctl, inotifywait and systemd.
Replace the two arguments with the hci0 address and the selected radio address.

```sh
sudo sh manage.sh install AA:BB:CC:DD:EE:FF 11:22:33:44:55:66
systemctl status trailmate-k10-local
sudo python3 -I /usr/local/libexec/trailmate-k10-local/profile.py check
```

The watcher reacts to writer.lock opening and closing and radio.bin changes.
It validates the schema, checksum, public address, adapter ID, enabled and
selected flags, and the process holding the application store lock. It does
not control the application's Auto reconnect or RF transmit options.
An active service only indicates that the watcher is running. Verify the
profile readback and actual radio handshake separately.

## Recovery and removal

Stop the service to restore the original coexistence mode and measured peer
defaults. Expect an active radio connection to be interrupted during this step.

```sh
sudo systemctl disable --now trailmate-k10-local
sudo sh manage.sh remove
```

Removal compares installed scripts and the unit to the supplied files. Keep
the original installation directory for removal before upgrading. The removal
script leaves the application's settings and messages intact.

The desktop application passed a directed message and RF ACK exchange at
about 50 cm with the same parameter values. The optional helper cannot ensure
first-attempt connection success or reliable operation at one metre.
