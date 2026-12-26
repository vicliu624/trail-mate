"""Private logind fixture: transfers real inhibitor FDs; never suspends a host."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time
import gi

gi.require_version('Gio', '2.0')
from gi.repository import Gio, GLib

INTERFACE = 'org.freedesktop.login1.Manager'
PATH = '/org/freedesktop/login1'
NAME = 'org.freedesktop.login1'
INFO = Gio.DBusNodeInfo.new_for_xml('''<node><interface name="org.freedesktop.login1.Manager">
<method name="Inhibit"><arg type="s" direction="in"/><arg type="s" direction="in"/>
<arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="h" direction="out"/></method>
<signal name="PrepareForSleep"><arg type="b"/></signal>
<property name="PreparingForSleep" type="b" access="read"/>
<property name="InhibitDelayMaxUSec" type="t" access="read"/>
</interface></node>''').interfaces[0]


def connect(address):
    return Gio.DBusConnection.new_for_address_sync(address,
        Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION,
        None, None)


def name_call(bus, method):
    value = GLib.Variant('(su)', (NAME, 0)) if method == 'RequestName' else GLib.Variant('(s)', (NAME,))
    return bus.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus', 'org.freedesktop.DBus',
                         method, value, None, Gio.DBusCallFlags.NONE, 1000, None).unpack()[0]


def pump():
    context = GLib.MainContext.default()
    for _ in range(32):
        if not context.pending():
            break
        context.iteration(False)


def wait(predicate, child):
    until = time.monotonic() + 15
    while not predicate():
        pump()
        if child.poll() is not None:
            raise RuntimeError('Test process exited before the next fixture transition')
        if time.monotonic() >= until:
            raise RuntimeError('Fixture transition timed out')
        time.sleep(.01)


class Logind:
    def __init__(self, address):
        self.bus = connect(address)
        self.sleeping = False
        self.fds = []
        self.calls = []
        self.registration = self.bus.register_object(PATH, INFO, self.method, self.property, None)
        assert name_call(self.bus, 'RequestName') == 1

    def property(self, connection, sender, path, interface, name):
        if name == 'PreparingForSleep':
            return GLib.Variant('b', self.sleeping)
        if name == 'InhibitDelayMaxUSec':
            return GLib.Variant('t', 5000000)

    def method(self, connection, sender, path, interface, method, args, invocation):
        values = args.unpack()
        assert method == 'Inhibit' and values[0] == 'sleep' and values[3] == 'delay', values
        read_fd, write_fd = os.pipe2(os.O_NONBLOCK | os.O_CLOEXEC)
        descriptors = Gio.UnixFDList.new()
        handle = descriptors.append(write_fd)
        self.fds.append(read_fd)
        self.calls.append({'method': method, 'what': values[0], 'mode': values[3]})
        invocation.return_value_with_unix_fd_list(GLib.Variant('(h)', (handle,)), descriptors)
        os.close(write_fd)

    def closed(self, index):
        try:
            return os.read(self.fds[index], 1) == b''
        except BlockingIOError:
            return False

    def signal(self, active, connection=None):
        if connection is None:
            self.sleeping = active
        (connection or self.bus).emit_signal(None, PATH, INTERFACE, 'PrepareForSleep',
                                            GLib.Variant('(b)', (active,)))
        (connection or self.bus).flush_sync(None)

    def close(self):
        self.bus.unregister_object(self.registration)
        self.bus.close_sync(None)
        for fd in self.fds:
            os.close(fd)


def run_case(binary, output, mode):
    work = output / mode
    work.mkdir()
    child = daemon = fixture = spoof = None
    with tempfile.TemporaryDirectory(prefix='tm-aprs-sleep-') as private:
        address = 'unix:path=' + private + '/bus'
        with (work / 'bus.log').open('w') as bus_log, (work / 'test.log').open('w') as log:
            try:
                daemon = subprocess.Popen(['dbus-daemon', '--session', '--nofork', '--nopidfile',
                    '--address=' + address, '--print-address=1'], stdout=subprocess.PIPE,
                    stderr=bus_log, text=True)
                assert daemon.stdout.readline().strip().startswith(address)
                fixture = Logind(address)
                env = dict(os.environ, DBUS_SYSTEM_BUS_ADDRESS=address)
                child = subprocess.Popen([str(binary), mode, str(work)], env=env,
                                         stdout=log, stderr=subprocess.STDOUT)
                wait(lambda: (work / 'ready').exists() and len(fixture.fds) == 1, child)
                assert not fixture.closed(0)
                # A signal from a non-owner must not preempt the application.
                spoof = connect(address)
                fixture.signal(True, spoof)
                until = time.monotonic() + .2
                while time.monotonic() < until:
                    pump()
                    time.sleep(.01)
                assert not (work / 'preparing').exists() and not (work / 'quiet').exists()
                fixture.signal(True)
                if mode == 'monitor':
                    wait(lambda: (work / 'preparing').exists(), child)
                    assert not fixture.closed(0)
                    assert name_call(fixture.bus, 'ReleaseName') == 1
                    wait(lambda: (work / 'owner-lost').exists(), child)
                    assert fixture.closed(0)
                    assert name_call(fixture.bus, 'RequestName') == 1
                    wait(lambda: (work / 'owner-restored').exists() and len(fixture.fds) == 2, child)
                    assert not fixture.closed(1)
                    (work / 'complete').write_text('quiescent')
                    wait(lambda: (work / 'quiet').exists() and fixture.closed(1), child)
                else:
                    wait(lambda: (work / 'quiet').exists() and fixture.closed(0), child)
                fixture.signal(False)
                (work / 'resume-sent').write_text('resume')
                wait(lambda: (work / 'awake').exists(), child)
                while child.poll() is None:
                    pump()
                    time.sleep(.01)
                assert child.returncode == 0, (work / 'test.log').read_text()
                assert all(fixture.closed(i) for i in range(len(fixture.fds)))
                return {'mode': mode, 'exit_code': 0, 'inhibit_calls': fixture.calls,
                        'all_inhibitor_fds_closed': True, 'non_owner_signal_ignored': True,
                        'log_sha256': hashlib.sha256((work / 'test.log').read_bytes()).hexdigest()}
            finally:
                if child is not None and child.poll() is None:
                    child.terminate()
                    child.wait(timeout=5)
                if spoof is not None:
                    spoof.close_sync(None)
                if fixture is not None:
                    fixture.close()
                if daemon is not None:
                    daemon.terminate()
                    daemon.wait(timeout=5)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--binary', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir()
    results = [run_case(args.binary.resolve(), args.output, mode) for mode in ('monitor', 'runtime')]
    receipt = {'cases': results, 'binary_sha256': hashlib.sha256(args.binary.read_bytes()).hexdigest(),
               'private_bus_only': True, 'actual_system_suspend': False, 'physical_ble_qualified': False}
    (args.output / 'receipt.json').write_text(json.dumps(receipt, indent=2))
    print(json.dumps(receipt))


if __name__ == '__main__':
    main()
