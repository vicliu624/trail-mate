"""Private-bus initialization retry; no real Bluetooth controller access."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time
import gi
gi.require_version('Gio', '2.0')
from gi.repository import Gio, GLib

parser = argparse.ArgumentParser()
parser.add_argument('--probe', type=Path, required=True)
parser.add_argument('--peer-script', type=Path, required=True)
parser.add_argument('--output', type=Path, required=True)
parser.add_argument('--fail-first-filter', action='store_true')
args = parser.parse_args()
args.output.mkdir(parents=True, exist_ok=True)
if any(args.output.iterdir()):
    parser.error('Use an empty output directory')
children = []
try:
    with tempfile.TemporaryDirectory(prefix='tm-init-bus-') as private:
        with (args.output / 'bus.log').open('w') as bus_log, (args.output / 'peer.log').open('w') as peer_log:
            daemon = subprocess.Popen(['dbus-daemon', '--session', '--nofork', '--nopidfile',
                '--address=unix:path=' + private + '/bus', '--print-address=1'], stdout=subprocess.PIPE, stderr=bus_log, text=True)
            children.append(daemon)
            address = daemon.stdout.readline().strip()
            if not address.startswith('unix:path=' + private + '/bus'):
                raise RuntimeError('Private bus startup failed')
            events = args.output / 'events.json'
            peer = subprocess.Popen(['/usr/bin/python3', str(args.peer_script), '--bus-address', address,
                '--events', str(events)] + (['--fail-first-filter'] if args.fail_first_filter else ['--powered-delay-ms', '3000']), stdout=peer_log, stderr=subprocess.STDOUT)
            children.append(peer)
            deadline = time.monotonic() + 5
            while not events.exists() and time.monotonic() < deadline:
                time.sleep(.02)
            connection = Gio.DBusConnection.new_for_address_sync(address,
                Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION, None, None)
            owner = connection.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus', 'org.freedesktop.DBus',
                'GetNameOwner', GLib.Variant('(s)', ('org.bluez',)), None, Gio.DBusCallFlags.NONE, 5000, None).unpack()[0]
            pid = connection.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus', 'org.freedesktop.DBus',
                'GetConnectionUnixProcessID', GLib.Variant('(s)', (owner,)), None, Gio.DBusCallFlags.NONE, 5000, None).unpack()[0]
            if pid != peer.pid:
                raise RuntimeError('Private BlueZ ownership mismatch')
            env = os.environ.copy()
            env['DBUS_SYSTEM_BUS_ADDRESS'] = address
            result = subprocess.run([str(args.probe.resolve())], env=env, text=True,
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=20)
            (args.output / 'probe.log').write_text(result.stdout)
            (args.output / 'probe-exit.txt').write_text(str(result.returncode) + '\n')
            if result.returncode or 'RECOVERED initial_failures=' not in result.stdout:
                raise RuntimeError('Initialization did not recover; inspect probe.log')
            recorded = json.loads(events.read_text())
            expected = 'filter_failure_injected' if args.fail_first_filter else 'powered_on'
            if not any(event['event'] == expected for event in recorded):
                raise RuntimeError('Expected initialization failure condition was not exercised')
            if not any(event['event'] == 'discovery_filter' and event['transport'] == 'le' for event in recorded):
                raise RuntimeError('Explicit LE discovery filter was not established')
            receipt = {'private_peer_pid_verified': True, 'probe_exit': 0,
                'initial_failure_then_recovery': True, 'le_filter_established': True,
                'filter_failure_injected': args.fail_first_filter, 'real_bluetooth_controller_used': False}
            (args.output / 'receipt.json').write_text(json.dumps(receipt, indent=2))
            print(json.dumps(receipt), flush=True)
finally:
    for child in reversed(children):
        if child.poll() is None:
            child.terminate()
            try:
                child.wait(timeout=5)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait(timeout=5)
