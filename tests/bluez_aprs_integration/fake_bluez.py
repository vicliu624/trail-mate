"""Private-bus BlueZ peer fixture. Never opens a Bluetooth/HCI socket."""
import argparse
import json
from pathlib import Path
import struct
import gi
gi.require_version('Gio', '2.0')
from gi.repository import Gio, GLib

ADAPTER = '/org/bluez/hci0'
DEVICE = ADAPTER + '/dev_C0_00_00_00_11_53'
SERVICE = DEVICE + '/service0010'
WRITE = SERVICE + '/char0012'
NOTIFY = SERVICE + '/char0013'

def crc(data):
    value = 0xffff
    for byte in data:
        value ^= byte
        for _ in range(8):
            value = (value >> 1) ^ (0x8408 if value & 1 else 0)
    return value ^ 0xffff

def packet(kind, payload):
    body = struct.pack('<HH', kind, len(payload)) + payload
    return b'\xab\xcd' + struct.pack('<H', len(body)) + body + struct.pack('<H', crc(body)) + b'\xdc\xba'

def uuid(value):
    return f'0000{value:04x}-0000-1000-8000-00805f9b34fb'

class Peer:
    def __init__(self, address, output, connect_delay_ms=0, powered_delay_ms=0, restart_after_rx=False, position=False, position_delay_ms=70, fail_first_connect=False, disconnect_not_connected=False):
        if not address.startswith('unix:') or 'system_bus_socket' in address:
            raise ValueError('Use an explicitly created private Unix bus')
        self.output = output
        self.events = []
        self.buffer = bytearray()
        self.acked = False
        self.injected = False
        self.connect_delay_ms = connect_delay_ms
        self.fail_first_connect = fail_first_connect
        self.disconnect_error = False
        self.disconnect_not_connected = disconnect_not_connected
        self.restart_after_rx = restart_after_rx
        self.position = position
        self.position_delay_ms = position_delay_ms
        self.discovery_transport = None
        self.fail_first_filter = False
        v = GLib.Variant
        self.objects = {
            ADAPTER: {'org.bluez.Adapter1': {'Powered': v('b', not powered_delay_ms), 'Discovering': v('b', False)}},
            DEVICE: {'org.bluez.Device1': {'Address': v('s', 'C0:00:00:00:11:53'), 'AddressType': v('s', 'public'),
                'Name': v('s', 'UV-K10Pro-PRIVATE-DBUS'), 'Connected': v('b', False), 'ServicesResolved': v('b', False)}},
            SERVICE: {'org.bluez.GattService1': {'UUID': v('s', uuid(0xff12)), 'Device': v('o', DEVICE), 'Primary': v('b', True)}},
            WRITE: {'org.bluez.GattCharacteristic1': {'UUID': v('s', uuid(0xfff2)), 'Service': v('o', SERVICE),
                'Flags': v('as', ['write']), 'MTU': v('q', 247)}},
            NOTIFY: {'org.bluez.GattCharacteristic1': {'UUID': v('s', uuid(0xfff3)), 'Service': v('o', SERVICE),
                'Flags': v('as', ['notify']), 'MTU': v('q', 247), 'Notifying': v('b', False), 'Value': v('ay', [])}}}
        self.connection = Gio.DBusConnection.new_for_address_sync(address,
            Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION, None, None)
        self.register('/', 'org.freedesktop.DBus.ObjectManager', {},
            '<method name="GetManagedObjects"><arg type="a{oa{sa{sv}}}" direction="out"/></method>')
        for path, interfaces in self.objects.items():
            for interface, properties in interfaces.items():
                methods = ''
                if interface == 'org.bluez.Adapter1':
                    methods = '<method name="SetDiscoveryFilter"><arg type="a{sv}" direction="in"/></method><method name="StartDiscovery"/><method name="StopDiscovery"/>'
                elif interface == 'org.bluez.Device1':
                    methods = '<method name="Connect"/><method name="Disconnect"/>'
                elif interface == 'org.bluez.GattCharacteristic1':
                    methods = '<method name="StartNotify"/><method name="StopNotify"/><method name="WriteValue"><arg type="ay" direction="in"/><arg type="a{sv}" direction="in"/></method>'
                self.register(path, interface, properties, methods)
        result = self.connection.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus',
            'org.freedesktop.DBus', 'RequestName', v('(su)', ('org.bluez', 0)), None, Gio.DBusCallFlags.NONE, 5000, None)
        if result.unpack()[0] != 1:
            raise RuntimeError('Private service name unavailable')
        self.record('ready')
        if powered_delay_ms:
            def power_on():
                self.changed(ADAPTER, 'org.bluez.Adapter1', {'Powered': v('b', True)})
                self.record('powered_on')
                return False
            GLib.timeout_add(powered_delay_ms, power_on)

    def record(self, event, **data):
        self.events.append({'event': event, **data})
        self.output.write_text(json.dumps(self.events, indent=2))

    def register(self, path, interface, properties, methods):
        xml = '<node><interface name="' + interface + '">' + methods
        for name, value in properties.items():
            xml += f'<property name="{name}" type="{value.get_type_string()}" access="read"/>'
        info = Gio.DBusNodeInfo.new_for_xml(xml + '</interface></node>')
        self.connection.register_object(path, info.interfaces[0], self.method,
            lambda connection, sender, object_path, iface, prop: self.objects[object_path][iface][prop], None)

    def changed(self, path, interface, values):
        self.objects[path][interface].update(values)
        self.connection.emit_signal(None, path, 'org.freedesktop.DBus.Properties', 'PropertiesChanged',
            GLib.Variant('(sa{sv}as)', (interface, values, [])))

    def notify(self, data):
        if not self.objects[NOTIFY]['org.bluez.GattCharacteristic1']['Notifying'].unpack():
            raise RuntimeError('Notification before subscription')
        self.changed(NOTIFY, 'org.bluez.GattCharacteristic1', {'Value': GLib.Variant('ay', list(data))})
        self.record('notification', hex=data.hex())
        return False

    def inject(self):
        # Exact measured 144-byte stock-firmware notification, split on purpose.
        wire = bytes.fromhex('abcd8800e10284002a00000882a0a4a6404060849270a886b07f03f03e544d2052582062656e636820424938544358203032343334390000ff52070000e000e00001000000400000f9ffffff30000000d6420700d64207002500000000000000e19301080cd7010800000081ff0000000004005000010000939401085e010000010000000000000098010020f657dcba')
        GLib.timeout_add(10, self.notify, wire[:7])
        GLib.timeout_add(20, self.notify, wire[7:20])
        GLib.timeout_add(30, self.notify, wire[20:])
        def address(call, ssid, last):
            return bytes(ord(c) << 1 for c in call.ljust(6)) + bytes([0x60 | ssid << 1 | int(last)])
        frame = address('APRS', 0, False) + address('BI8TCX', 15, True) + b'\x03\xf0:BI8TCX   :PRIVATE DBUS RX TEST{D0001'
        payload = struct.pack('<HH', len(frame), 0) + frame.ljust(128, b'\0')
        GLib.timeout_add(50, self.notify, packet(0x02e1, payload))
        if getattr(self, 'live_chat_ready', None):
            # Wait for the real Chat page to open. A startup snapshot must
            # never be able to satisfy this live-update regression.
            def follow_up():
                if not self.live_chat_ready.exists():
                    return True
                for i, body in enumerate((b'pinq{08\r', b'pinq1{09\r', b'pinq1{10\r')):
                    data = address('APRS', 0, False) + address('BI8TCX', 15, True) + b'\x03\xf0:BI8TCX   :' + body
                    rx = struct.pack('<HH', len(data), 0) + data.ljust(128, b'\0')
                    GLib.timeout_add(100 + 450 * i, self.notify, packet(0x02e1, rx))
                return False
            GLib.timeout_add(100, follow_up)
        if self.position:
            frame = address('APRS', 0, False) + address('BI8TCX', 15, True) + b'\x03\xf0!2502.33N/10243.10E[PRIVATE UI POSITION'
            payload = struct.pack('<HH', len(frame), 0) + frame.ljust(128, b'\0')
            GLib.timeout_add(self.position_delay_ms, self.notify, packet(0x02e1, payload))
        if getattr(self, 'pending_tx', None) is not None:
            GLib.timeout_add(120, self.late_tx_receipts)
        if self.restart_after_rx:
            self.restart_after_rx = False
            GLib.timeout_add(300, self.restart_owner)
        if getattr(self, 'drop_after_rx', False):
            self.drop_after_rx = False
            def drop_link():
                self.changed(DEVICE, 'org.bluez.Device1', {'Connected': GLib.Variant('b', False), 'ServicesResolved': GLib.Variant('b', False)})
                self.record('link_drop_injected')
                return False
            # Let the initial six-second scan finish and publish Receiving,
            # then disconnect before the negative probe's observation ends.
            GLib.timeout_add(6500, drop_link)
        return False

    def late_tx_receipts(self):
        # The old RPC has already been cancelled locally. Deliver its response
        # and a stale radio receipt only after the new session has subscribed.
        invocation = self.pending_tx
        self.pending_tx = None
        invocation.return_value(GLib.Variant('()', ()))
        self.record('late_tx_write_ack')
        self.notify(packet(0x02de, bytes.fromhex('00020000')))
        self.record('late_radio_receipt')
        self.notify(packet(0x7ffd, b'LATE TX RECEIPT'))
        return False

    def restart_owner(self):
        self.connection.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus',
            'org.freedesktop.DBus', 'ReleaseName', GLib.Variant('(s)', ('org.bluez',)),
            None, Gio.DBusCallFlags.NONE, 5000, None)
        self.record('owner_released')
        self.acked = self.injected = False
        self.buffer.clear()
        self.objects[DEVICE]['org.bluez.Device1']['Connected'] = GLib.Variant('b', False)
        self.objects[DEVICE]['org.bluez.Device1']['ServicesResolved'] = GLib.Variant('b', False)
        self.objects[NOTIFY]['org.bluez.GattCharacteristic1']['Notifying'] = GLib.Variant('b', False)
        def restore():
            self.connection.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus',
                'org.freedesktop.DBus', 'RequestName', GLib.Variant('(su)', ('org.bluez', 0)),
                None, Gio.DBusCallFlags.NONE, 5000, None)
            self.record('owner_restored')
            return False
        GLib.timeout_add(1000, restore)
        return False

    def acknowledge(self, invocation):
        self.acked = True
        invocation.return_value(GLib.Variant('()', ()))
        self.record('handshake_write_ack')
        return False

    def method(self, connection, sender, path, interface, method, parameters, invocation):
        if method == 'GetManagedObjects':
            invocation.return_value(GLib.Variant('(a{oa{sa{sv}}})', (self.objects,)))
            return
        self.record(method, path=path)
        if method == 'SetDiscoveryFilter':
            options = parameters.unpack()[0]
            if options != {'Transport': 'le'}:
                self.record('protocol_failure', detail='Expected explicit LE discovery filter')
                invocation.return_dbus_error('org.bluez.Error.InvalidArguments', 'Expected LE filter')
                return
            if self.fail_first_filter:
                self.fail_first_filter = False
                self.record('filter_failure_injected')
                invocation.return_dbus_error('org.bluez.Error.Failed', 'Injected filter setup failure')
                return
            self.discovery_transport = options['Transport']
            self.record('discovery_filter', transport=self.discovery_transport)
        elif method in ('StartDiscovery', 'StopDiscovery'):
            if method == 'StartDiscovery' and self.discovery_transport != 'le':
                self.record('protocol_failure', detail='Discovery started before LE filter setup')
                invocation.return_dbus_error('org.bluez.Error.Failed', 'LE filter required before discovery')
                return
            self.changed(ADAPTER, 'org.bluez.Adapter1', {'Discovering': GLib.Variant('b', method == 'StartDiscovery')})
        elif method in ('Connect', 'Disconnect'):
            if method == 'Connect' and getattr(self, 'abort_once', False):
                self.abort_once = False
                self.record('local_abort_injected')
                invocation.return_dbus_error('org.bluez.Error.Failed', 'le-connection-abort-by-local')
                return
            if method == 'Connect' and self.fail_first_connect:
                self.fail_first_connect = False
                self.disconnect_error = True
                self.record('connect_failure_injected')
                invocation.return_dbus_error('org.bluez.Error.Failed', 'Injected initial connection failure')
                return
            if method == 'Disconnect' and (self.disconnect_error or self.disconnect_not_connected):
                self.disconnect_error = False
                self.changed(DEVICE, 'org.bluez.Device1', {'Connected': GLib.Variant('b', False), 'ServicesResolved': GLib.Variant('b', False)})
                self.record('not_connected_injected')
                invocation.return_dbus_error('org.bluez.Error.NotConnected', 'Already disconnected')
                return
            if method == 'Connect' and self.connect_delay_ms:
                def complete_connect():
                    self.changed(DEVICE, 'org.bluez.Device1', {'Connected': GLib.Variant('b', True),
                        'ServicesResolved': GLib.Variant('b', True)})
                    invocation.return_value(GLib.Variant('()', ()))
                    return False
                GLib.timeout_add(self.connect_delay_ms, complete_connect)
                return
            self.changed(DEVICE, 'org.bluez.Device1', {'Connected': GLib.Variant('b', method == 'Connect'),
                'ServicesResolved': GLib.Variant('b', method == 'Connect')})
        elif method in ('StartNotify', 'StopNotify'):
            self.changed(NOTIFY, 'org.bluez.GattCharacteristic1', {'Notifying': GLib.Variant('b', method == 'StartNotify')})
        elif method == 'WriteValue':
            if path != WRITE:
                raise RuntimeError('Wrong write endpoint')
            data, options = parameters.unpack()
            self.buffer.extend(data)
            while len(self.buffer) >= 4:
                size = struct.unpack_from('<H', self.buffer, 2)[0] + 8
                if len(self.buffer) < size:
                    break
                wire = bytes(self.buffer[:size])
                del self.buffer[:size]
                if wire[:2] != b'\xab\xcd' or wire[-2:] != b'\xdc\xba' or crc(wire[4:-4]) != struct.unpack_from('<H', wire, size - 4)[0]:
                    raise RuntimeError('Invalid K8 write')
                kind = struct.unpack_from('<H', wire, 4)[0]
                self.record('command', type=hex(kind), payload=wire[8:-4].hex())
                if kind == 0x02dd and getattr(self, 'hold_tx', False):
                    self.pending_tx = invocation
                    self.record('tx_write_held')
                    self.notify(packet(0x7ffe, b'TX HELD'))
                    return
                if kind == 0x02bc:
                    self.acked = False
                    self.injected = False
                    self.notify(packet(0x02bd, b'8.01.49'.ljust(52, b'\0')))
                    GLib.timeout_add(150, self.acknowledge, invocation)
                    return
                if kind != 0x0323 or wire[8:-4] != b'\x01' or not self.acked:
                    self.record('protocol_failure', detail='Unexpected TX/command or forwarding before write completion')
                    invocation.return_dbus_error('org.bluez.Error.NotSupported', 'RX-only fixture protocol violation')
                    return
                if not self.injected:
                    self.injected = True
                    GLib.timeout_add(30, self.inject)
        invocation.return_value(GLib.Variant('()', ()))

parser = argparse.ArgumentParser()
parser.add_argument('--bus-address', required=True)
parser.add_argument('--events', type=Path, required=True)
parser.add_argument('--connect-delay-ms', type=int, default=0)
parser.add_argument('--powered-delay-ms', type=int, default=0)
parser.add_argument('--restart-after-rx', action='store_true')
parser.add_argument('--position', action='store_true')
parser.add_argument('--live-chat-ready', type=Path)
parser.add_argument('--hold-tx', action='store_true')
parser.add_argument('--position-delay-ms', type=int, default=70)
parser.add_argument('--fail-first-connect', action='store_true')
parser.add_argument('--disconnect-not-connected', action='store_true')
parser.add_argument('--fail-first-filter', action='store_true')
parser.add_argument('--no-devices', action='store_true')
parser.add_argument('--drop-after-rx', action='store_true')
parser.add_argument('--abort-once', action='store_true')
args = parser.parse_args()
peer = Peer(args.bus_address, args.events, args.connect_delay_ms, args.powered_delay_ms, args.restart_after_rx, args.position, args.position_delay_ms, args.fail_first_connect, args.disconnect_not_connected)
peer.hold_tx = args.hold_tx
peer.live_chat_ready = args.live_chat_ready
peer.fail_first_filter = args.fail_first_filter
peer.drop_after_rx = args.drop_after_rx
peer.abort_once = args.abort_once
if args.no_devices:
    peer.objects = {ADAPTER: peer.objects[ADAPTER]}
    peer.record('radio_devices_omitted')
GLib.MainLoop().run()
