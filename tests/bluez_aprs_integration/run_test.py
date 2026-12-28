"""Exercise the production Linux runtime against an owned private D-Bus peer."""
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
parser.add_argument('--output', type=Path, required=True)
parser.add_argument('--connect-delay-ms', type=int, default=0)
parser.add_argument('--restart-after-rx', action='store_true')
parser.add_argument('--fail-first-connect', action='store_true')
parser.add_argument('--disconnect-not-connected', action='store_true')
parser.add_argument('--suspend', action='store_true')
parser.add_argument('--pending-tx', action='store_true')
parser.add_argument('--expect-disconnect', action='store_true')
parser.add_argument('--abort-once', action='store_true')
args = parser.parse_args()
if args.abort_once and any((args.restart_after_rx, args.fail_first_connect, args.disconnect_not_connected, args.suspend, args.pending_tx, args.expect_disconnect)):
    parser.error('Local abort must run with automatic reconnect disabled')
if args.expect_disconnect and any((args.restart_after_rx,args.fail_first_connect,args.disconnect_not_connected,args.suspend,args.pending_tx)):
    parser.error('Run unexpected-disconnect verdict separately')
if args.suspend and (args.restart_after_rx or args.fail_first_connect or args.disconnect_not_connected):
    parser.error('Run suspension separately from injected failure cases')
if args.pending_tx and (args.suspend or args.restart_after_rx or args.fail_first_connect or args.disconnect_not_connected):
    parser.error('Run pending TX separately from other cases')
args.output.mkdir(parents=True, exist_ok=True)
if any(args.output.iterdir()):
    parser.error('Use an empty output directory')
if os.name != 'posix':
    parser.error('Run this integration test on Linux')

def stop(process):
    if process is not None and process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait(timeout=10)

daemon = peer = None
with tempfile.TemporaryDirectory(prefix='tm-aprs-bus-') as private:
    with (args.output / 'bus.log').open('w') as bus_log, (args.output / 'peer.log').open('w') as peer_log:
        try:
            daemon = subprocess.Popen(['dbus-daemon', '--session', '--nofork', '--nopidfile',
                '--address=unix:path=' + private + '/bus', '--print-address=1'], stdout=subprocess.PIPE, stderr=bus_log, text=True)
            address = daemon.stdout.readline().strip()
            if not address.startswith('unix:path=' + private + '/bus'):
                raise RuntimeError('Private bus did not start')
            events_file = args.output / 'events.json'
            peer = subprocess.Popen(['/usr/bin/python3', str(Path(__file__).with_name('fake_bluez.py')),
                '--bus-address', address, '--events', str(events_file), '--connect-delay-ms', str(args.connect_delay_ms)] +
                (['--restart-after-rx'] if args.restart_after_rx else []) +
                (['--fail-first-connect'] if args.fail_first_connect else []) +
                (['--abort-once'] if args.abort_once else []) +
                (['--disconnect-not-connected'] if args.disconnect_not_connected else []) +
                (['--hold-tx'] if args.pending_tx else []) +
                (['--drop-after-rx'] if args.expect_disconnect else []), stdout=peer_log, stderr=subprocess.STDOUT)
            until = time.monotonic() + 10
            while not events_file.exists() and time.monotonic() < until:
                if peer.poll() is not None:
                    raise RuntimeError('Private peer exited; inspect peer.log')
                time.sleep(.05)
            connection = Gio.DBusConnection.new_for_address_sync(address,
                Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION, None, None)
            owner = connection.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus', 'org.freedesktop.DBus',
                'GetNameOwner', GLib.Variant('(s)', ('org.bluez',)), None, Gio.DBusCallFlags.NONE, 5000, None).unpack()[0]
            pid = connection.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus', 'org.freedesktop.DBus',
                'GetConnectionUnixProcessID', GLib.Variant('(s)', (owner,)), None, Gio.DBusCallFlags.NONE, 5000, None).unpack()[0]
            if pid != peer.pid:
                raise RuntimeError('Private peer ownership mismatch')
            env = os.environ.copy()
            env['DBUS_SYSTEM_BUS_ADDRESS'] = address
            result = subprocess.run([str(args.probe.resolve()), '--peer', 'C0:00:00:00:11:53', '--callsign', 'BI8TCX',
                '--seconds', '12' if args.restart_after_rx or args.fail_first_connect or args.expect_disconnect else '8', '--state', str(args.output / 'state')] +
                (['--reconnect'] if args.restart_after_rx or args.fail_first_connect or args.disconnect_not_connected or args.suspend or args.pending_tx else []) +
                (['--suspend-test'] if args.suspend else []) +
                (['--pending-tx-test'] if args.pending_tx else []), env=env, text=True,
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
            (args.output / 'probe.log').write_text(result.stdout)
            events = json.loads(events_file.read_text())
            if args.expect_disconnect:
                (args.output/'verdict-observation.json').write_text(json.dumps({'probe_exit':result.returncode,
                    'drop_injected':any(event['event']=='link_drop_injected' for event in events)},indent=2))
                if result.returncode != 1 or 'RESULT forwarding_reached=1 rx=2 final_error=0 link_alive=0 unexpected_link_loss=1' not in result.stdout:
                    raise RuntimeError('Unexpected disconnect was not rejected; inspect probe.log')
                if not any(event['event']=='link_drop_injected' for event in events):
                    raise RuntimeError('Disconnect injection did not execute')
                receipt={'private_peer_pid_verified':True,'production_probe_exit':result.returncode,
                    'expected_probe_exit':1,'unexpected_disconnect_rejected':True,
                    'handshake_and_rx_completed_before_drop':True,'real_bluetooth_controller_used':False,'rf_tx_commands':0}
                (args.output/'receipt.json').write_text(json.dumps(receipt,indent=2))
                print(json.dumps(receipt),flush=True)
                raise SystemExit(0)
            le_filter_active = False
            filter_setups = 0
            for event in events:
                if event['event'] == 'owner_released':
                    le_filter_active = False
                elif event['event'] == 'discovery_filter':
                    if event['transport'] != 'le':
                        raise RuntimeError('Radio discovery requested a non-LE transport')
                    le_filter_active = True
                    filter_setups += 1
                elif event['event'] == 'StartDiscovery' and not le_filter_active:
                    raise RuntimeError('Discovery preceded the caller LE filter')
            if filter_setups < 1 + int(args.restart_after_rx):
                raise RuntimeError('LE filter missing after initialization or service-owner recovery')
            commands = [event for event in events if event['event'] == 'command']
            if args.abort_once and (sum(e['event'] == 'local_abort_injected' for e in events) != 1 or
                                    sum(e['event'] == 'Connect' for e in events) != 2):
                raise RuntimeError('Expected exactly one local abort and one recovery attempt')
            if args.disconnect_not_connected and not any(event['event'] == 'not_connected_injected' for event in events):
                raise RuntimeError('Expected explicit NotConnected disconnect response')
            if args.fail_first_connect:
                if not any(event['event'] == 'not_connected_injected' for event in events) or sum(event['event'] == 'Connect' for event in events) != 2 + int(args.restart_after_rx):
                    raise RuntimeError('Expected failed connection, NotConnected cleanup and one successful retry')
            if args.restart_after_rx and [event['event'] for event in events if event['event'].startswith('owner_')] != ['owner_released', 'owner_restored']:
                raise RuntimeError('Expected service ownership loss and restoration')
            expected_rx = 6 if args.suspend else 4 if args.restart_after_rx or args.pending_tx else 2
            if args.pending_tx and ('PENDING_TX reconnect_off_on_same_session=1' not in result.stdout or
                sum(event['event'] == 'Connect' for event in events) != 2 or
                sum(event['event'] == 'Disconnect' for event in events) != 2):
                raise RuntimeError('Changing auto reconnect interrupted the held write or restarted the existing link')
            if args.pending_tx and ('PENDING_TX outcome_unknown=1 retained_after_resume=1 rx=4' not in result.stdout or
                sum(event['event'] == 'tx_write_held' for event in events) != 1):
                raise RuntimeError('Pending write was not held or OutcomeUnknown did not survive resume')
            if args.pending_tx and ('late_local_receipts_ignored=1' not in result.stdout or
                sum(event['event'] == 'late_tx_write_ack' for event in events) != 1 or
                sum(event['event'] == 'late_radio_receipt' for event in events) != 1):
                raise RuntimeError('Late write and radio receipts were not delivered and ignored after resume')
            if args.suspend and ('SUSPENSION resumed_rx=4 independent_owners=1 busy_admission=1' not in result.stdout or
                'SUSPENSION manual_disconnect_preserved=1 explicit_reconnect_rx=6' not in result.stdout):
                raise RuntimeError('Suspend/resume or manual-disconnect intent check failed')
            if result.returncode or f'RESULT forwarding_reached=1 rx={expected_rx} final_error=0' not in result.stdout:
                raise RuntimeError('Production probe did not receive both frames; inspect probe.log')
            if (args.restart_after_rx or args.fail_first_connect or args.disconnect_not_connected) and 'MANUAL_DISCONNECT stable=1' not in result.stdout:
                raise RuntimeError('Manual disconnect did not suppress automatic reconnect')
            if args.disconnect_not_connected and 'DISCONNECT phase=1 error=0' not in result.stdout:
                raise RuntimeError('Already-disconnected peer did not finish as Disabled without error')
            expected_conversation = 'CONVERSATION BI8TCX-15 text=PRIVATE PAUSE TX TEST state=11' if args.pending_tx else 'CONVERSATION BI8TCX-15 text=PRIVATE DBUS RX TEST state=1'
            if expected_conversation not in result.stdout:
                raise RuntimeError('APRS message projection missing')
            if 'NOTIFICATIONS count=1 drops=0' not in result.stdout:
                raise RuntimeError('Expected exactly one new-message notification, including after duplicate replay')
            expected_commands = ['0x2bc', '0x323', '0x2dd', '0x2bc', '0x323'] if args.pending_tx else ['0x2bc', '0x323'] * (3 if args.suspend else 2 if args.restart_after_rx else 1)
            if [event['type'] for event in commands] != expected_commands:
                raise RuntimeError('Unexpected command order or RF TX attempt')
            if any(event['event'] == 'protocol_failure' for event in events):
                raise RuntimeError('Forwarding race or RX-only invariant violated')
            if not any(event['event'] == 'Disconnect' for event in events):
                raise RuntimeError('Disconnect not completed')
            notifications = [event['hex'] for event in events if event['event'] == 'notification']
            logs = list((args.output / 'state').glob('notifications-*.jsonl'))
            if len(logs) != 1:
                raise RuntimeError('Raw diagnostic file missing')
            recorded = [json.loads(line)['hex'] for line in logs[0].read_text().splitlines()]
            if recorded != notifications:
                raise RuntimeError('Raw notifications differ from emitted chunks')
            receipt = {'private_peer_pid_verified': True, 'production_probe_exit': result.returncode,
                'rx_frames': expected_rx, 'raw_chunks': len(recorded), 'notification_before_write_ack': True,
                'le_filter_before_discovery': True, 'le_filter_setups': filter_setups,
                'service_owner_recovery': args.restart_after_rx,
                'failed_connect_recovery': args.fail_first_connect,
                'already_disconnected_cleanup': args.disconnect_not_connected,
                'simulated_tx_commands': int(args.pending_tx),
                'reconnect_off_on_same_session': args.pending_tx,
                'late_local_receipts_ignored': args.pending_tx,
                'rf_tx_commands': 0, 'real_bluetooth_controller_used': False}
            (args.output / 'receipt.json').write_text(json.dumps(receipt, indent=2))
            print(json.dumps(receipt), flush=True)
        finally:
            stop(peer)
            stop(daemon)
