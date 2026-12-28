"""Production map or inbox capture with synthetic RX on an owned private bus."""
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
parser.add_argument('--capture', type=Path, required=True)
parser.add_argument('--seed', type=Path, required=True)
parser.add_argument('--output', type=Path, required=True)
parser.add_argument('--open-marker', action='store_true')
parser.add_argument('--keyboard-marker', action='store_true')
notice = parser.add_mutually_exclusive_group()
notice.add_argument('--report-notice', action='store_true')
notice.add_argument('--message-notice', action='store_true')
notice.add_argument('--live-chat', choices=('thread', 'list'))
notice.add_argument('--chat-from-marker', action='store_true')
parser.add_argument('--release-ui', action='store_true')
args = parser.parse_args()
args.output = args.output.resolve()
args.output.mkdir(parents=True, exist_ok=True)
if any(args.output.iterdir()):
    parser.error('Use an empty output directory')
children = []
try:
    with tempfile.TemporaryDirectory(prefix='tm-map-bus-') as private:
        with (args.output / 'bus.log').open('w') as bus_log, (args.output / 'peer.log').open('w') as peer_log:
            daemon = subprocess.Popen(['dbus-daemon', '--session', '--nofork', '--nopidfile',
                '--address=unix:path=' + private + '/bus', '--print-address=1'], stdout=subprocess.PIPE, stderr=bus_log, text=True)
            children.append(daemon)
            address = daemon.stdout.readline().strip()
            if not address.startswith('unix:path=' + private + '/bus'):
                raise RuntimeError('Private bus startup failed')
            events = args.output / 'events.json'
            peer_args = ['/usr/bin/python3', str(Path(__file__).with_name('fake_bluez.py')),
                         '--bus-address', address, '--events', str(events)]
            ready = Path(private) / 'chat-ready'
            if args.live_chat:
                peer_args.extend(['--live-chat-ready', str(ready)])
            else:
                peer_args.extend(['--position', '--position-delay-ms', '7000' if args.report_notice else '70'])
            peer = subprocess.Popen(peer_args, stdout=peer_log, stderr=subprocess.STDOUT)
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
            env.update(DBUS_SYSTEM_BUS_ADDRESS=address,
                TRAIL_MATE_SETTINGS_ROOT=str(args.output / 'state'),
                TRAIL_MATE_SD_ROOT=str(args.output / 'sd'),
                TRAIL_MATE_CACHE_ROOT=str(args.output / 'cache'),
                TRAIL_MATE_DESKTOP_NOTIFICATIONS='0', TRAIL_MATE_LORA_DISABLE='1')
            env['TRAIL_MATE_CAPTURE_RELEASE_CHECK'] = '1' if args.release_ui else '0'
            if args.live_chat:
                env['TRAIL_MATE_TEST_CHAT_READY'] = str(ready)
            mode = '--private-message' if args.message_notice or args.live_chat else '--private-report' if args.report_notice else '--private-radio'
            seed = subprocess.run([str(args.seed.resolve()), mode, str(args.output / 'state' / 'aprs')],
                env=env, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=10)
            (args.output / 'seed.log').write_text(seed.stdout)
            if seed.returncode:
                raise RuntimeError('Private state seeding failed')
            page = 'chat' if args.live_chat else 'dashboard' if args.message_notice else 'map'
            with (args.output / 'capture.log').open('w') as log:
                action = 'aprs-map-report' if args.report_notice else 'aprs-map-keyboard' if args.keyboard_marker else 'aprs-map-open' if args.open_marker else 'aprs-map-wait'
                if args.message_notice:
                    action = 'aprs-inbox-receive'
                if args.live_chat:
                    action = 'aprs-live-' + args.live_chat
                if args.chat_from_marker:
                    action = 'aprs-map-keyboard,aprs-node-chat'
                capture = subprocess.run([str(args.capture.resolve()), str(args.output / 'renders'), page, action, 'en'],
                    env=env, stdout=log, stderr=subprocess.STDOUT, timeout=60)
            if capture.returncode:
                raise RuntimeError('Native capture failed; inspect capture.log')
            recorded = json.loads(events.read_text())
            commands = [event['type'] for event in recorded if event['event'] == 'command']
            if commands != ['0x2bc', '0x323']:
                raise RuntimeError('Unexpected command or RF transmit attempt')
            if not (args.output / 'renders' / (page + '.png')).is_file():
                raise RuntimeError('Missing native render')
            if args.message_notice or args.live_chat:
                journal = (args.output / 'state' / 'aprs' / 'messages.bin').read_bytes()
                if journal.count(b'PRIVATE DBUS RX TEST') != 1:
                    raise RuntimeError('Expected exactly one durable private message')
                if args.live_chat and (journal.count(b'pinq') != 3 or journal.count(b'pinq1') != 2):
                    raise RuntimeError('Expected all three independently numbered follow-up messages')
            receipt = {'private_peer_pid_verified': True, 'capture_exit': 0,
                'normalized_position_seen': page == 'map', 'durable_message_and_preview': bool(args.message_notice or args.live_chat),
                'live_chat': args.live_chat,
                'opened_from_marker': args.chat_from_marker,
                'real_bluetooth_controller_used': False, 'rf_tx_commands': 0,
                'visual_inspection_required': True}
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
