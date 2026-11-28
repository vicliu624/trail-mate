"""Actual directory run-loop announcement load with virtual clock and I/O."""
import queue
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from directory_service import DirectoryService
from directory_store import unpacked


class Clock:
    def __init__(self, ticks, end):
        self.now = 0.0
        self.ticks = iter(ticks)
        self.end = end

    def get(self, timeout):
        self.now = next(self.ticks, self.end)
        raise queue.Empty


class Stop:
    def __init__(self):
        self.stopped = False

    def is_set(self):
        return self.stopped

    def set(self):
        self.stopped = True


class DirectoryAnnouncementScheduleTests(unittest.TestCase):
    def run_service(self, ticks, end, *, sequence=lambda now: 0,
                    startup=0, periodic=1.0, explicit_startup=0, fail=False):
        clock = Clock(ticks, end)
        service = DirectoryService.__new__(DirectoryService)
        delivery, discovery, metadata = [], [], []
        closed = []
        service.delivery = SimpleNamespace(hash=bytes(16))
        service.store = SimpleNamespace(
            epoch=bytes(16), name="Test directory",
            sequence=lambda: sequence(clock.now), maintenance=lambda: None,
            close=lambda: closed.append(True))
        service.router = SimpleNamespace(announce=lambda target: delivery.append(clock.now))
        service.discovery = SimpleNamespace(
            hash=bytes([1]) * 16,
            set_default_app_data=lambda raw: metadata.append(unpacked(raw)),
            announce=lambda: discovery.append(clock.now))
        service.stopped = Stop()
        service.outbound = []
        service.inbound = clock
        service.dropped = 0
        service.send = lambda *args: self.fail("No request traffic is injected")
        service.recheck_identities = lambda now: None

        def step(send):
            if fail:
                raise OSError("injected I/O failure")

        service.replication = SimpleNamespace(step=step)

        def uniform(low, high):
            self.assertIn((low, high), ((0, 60), (0.8, 1.2)))
            return startup if (low, high) == (0, 60) else periodic

        with patch("directory_service.time.monotonic", side_effect=lambda: clock.now), \
                patch("directory_service.random.uniform", side_effect=uniform), \
                patch("directory_service.report"), \
                patch("directory_service.RNS.Reticulum.exit_handler") as exit_handler:
            if fail:
                with self.assertRaises(OSError):
                    service.run(explicit_startup, end)
            else:
                service.run(explicit_startup, end)
            exit_handler.assert_called_once_with()
        self.assertTrue(service.stopped.is_set())
        self.assertEqual(closed, [True])
        self.assertEqual(delivery, discovery, "one delivery/service pair per announcement decision")
        return delivery, metadata

    def test_dirty_sequence_changes_coalesce_at_thirty_minute_floor(self):
        times, metadata = self.run_service(
            [0.01, 0.02, 1, 10, 1799.99, 1800, 1800.01, 3599.99, 3600], 3601,
            sequence=lambda now: int(now * 1000))
        self.assertEqual(times, [0, 1800, 3600])
        self.assertEqual([data[3] for data in metadata], [0, 1800000, 3600000])

    def test_periodic_jitter_retains_six_hour_scale(self):
        for phase, due in ((0.8, 17280), (1.0, 21600), (1.2, 25920)):
            with self.subTest(phase=phase):
                times, _ = self.run_service([due - 0.01, due, due + 0.01], due + 1,
                                            periodic=phase)
                self.assertEqual(len(times), 2)
                self.assertEqual(times[0], 0)
                self.assertGreaterEqual(times[1], due)
                self.assertLessEqual(times[1], due + 0.02)

    def test_periodic_and_dirty_due_together_produce_one_pair(self):
        times, metadata = self.run_service([1, 21599.99, 21600, 21600.01], 21601,
                                           sequence=lambda now: 10000 if now >= 21600 else 0)
        self.assertEqual(times, [0, 21600])
        self.assertEqual(metadata[-1][3], 10000)

    def test_default_startup_jitter_spreads_independent_services(self):
        starts = [60 * index / 15 for index in range(16)]
        observed = []
        for startup in starts:
            times, _ = self.run_service([startup, startup + 0.01], 61,
                                        startup=startup, explicit_startup=None)
            self.assertEqual(len(times), 1)
            observed.extend(times)
        self.assertEqual(observed, starts)

    def test_explicit_startup_override_does_not_repeat_before_due(self):
        times, _ = self.run_service([4.99, 5, 5.01, 6, 10], 11, explicit_startup=5)
        self.assertEqual(times, [5])

    def test_failure_retires_the_service_without_a_tight_announce_loop(self):
        times, _ = self.run_service([], 1, fail=True)
        self.assertEqual(times, [0])


if __name__ == "__main__":
    unittest.main()
