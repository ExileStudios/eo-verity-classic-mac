"""Tests of the bridge's line handling (bridge/mac_port.py).

    python -I tests/bridge_test.py

Standard library only: no pyserial, no game server, no Mac. Sockets are local and on ports the system picks.
"""

from __future__ import annotations

import argparse
import selectors
import socket
import sys
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "bridge"))
import eo_link  # noqa: E402
import mac_port  # noqa: E402

mac_port.notice = lambda text: None  # quiet


def listen_args() -> argparse.Namespace:
    return argparse.Namespace(serial=None, listen="127.0.0.1:0", baud=19200)


class ListenTest(unittest.TestCase):
    def setUp(self) -> None:
        self.selector = selectors.DefaultSelector()
        self.events: list[str] = []
        self.probes = 0
        self.port = mac_port.MacPort(listen_args(), self.selector, lambda: self.events.append("connected"),
                                     lambda data: self.events.append(f"data {data!r}"),
                                     lambda reason: self.events.append(f"gone {reason}"), self.probe,
                                     lambda: 0.5)
        self.address = self.port.listener.getsockname()
        self.clients: list[socket.socket] = []

    def tearDown(self) -> None:
        for client in self.clients:
            client.close()
        if self.port.connection is not None:
            self.port.connection.close()
        self.port.listener.close()

    def probe(self) -> None:
        self.probes += 1

    def dial(self) -> socket.socket:
        client = socket.create_connection(self.address)
        self.clients.append(client)
        return client

    def pump(self, seconds: float) -> None:
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            for key, _ in self.selector.select(timeout=0.01):
                if key.data == "listen":
                    self.port.accept()
                elif key.data == "mac":
                    self.port.readable()
            self.port.poll()

    def test_a_closed_connection_frees_the_line(self) -> None:
        first = self.dial()
        self.pump(0.2)
        first.sendall(b"hello")
        self.pump(0.2)
        first.close()
        self.pump(0.2)
        self.assertEqual(self.events, ["connected", "data b'hello'", "gone the other end closed it"])
        self.assertIsNone(self.port.connection)
        self.dial()
        self.pump(0.2)
        self.assertEqual(self.events[-1], "connected")

    def test_a_new_call_replaces_a_silent_mac(self) -> None:
        self.dial()  # it says nothing from here on: a stale connection
        self.pump(0.2)
        second = self.dial()
        self.pump(1.0)
        self.assertEqual(self.probes, 1)
        self.assertEqual(self.events, ["connected", "gone replaced by a new call", "connected"])
        second.sendall(b"HELLO")
        self.pump(0.2)
        self.assertEqual(self.events[-1], "data b'HELLO'")

    def test_a_mac_that_answers_keeps_the_line(self) -> None:
        first = self.dial()
        self.pump(0.2)
        second = self.dial()
        self.pump(0.1)
        first.sendall(b"ack")  # the probe's answer
        self.pump(1.0)
        self.assertEqual(self.events, ["connected", "data b'ack'"])
        second.settimeout(1.0)
        self.assertEqual(second.recv(16), b"")  # refused: closed by the bridge

    def test_dead_frees_the_line(self) -> None:
        self.dial()
        self.pump(0.2)
        self.port.dead("the Mac stopped answering")
        self.assertIsNone(self.port.connection)
        self.assertEqual(self.events[-1], "gone the Mac stopped answering")


class CoalesceTest(unittest.TestCase):
    def test_queued_data_goes_in_one_frame(self) -> None:
        sent: list[bytes] = []
        peer = eo_link.LinkPeer(sent.append)
        for chunk in (b"a", b"bb", b"ccc", b"d" * 510):
            peer.send(eo_link.DATA, chunk)
        payloads = []
        while len(payloads) < 3:
            self.assertEqual(len(sent), len(payloads) + 1)
            frame = eo_link.Decoder().feed(sent[-1])[0]
            payloads.append(frame.payload)
            peer.receive(eo_link.encode(eo_link.ACK, 0, frame.seq))
        self.assertEqual(payloads, [b"a", b"bbccc", b"d" * 510])


class GiveUpTest(unittest.TestCase):
    def test_a_busy_mac_has_time_to_come_back(self) -> None:
        now = [0.0]
        sent: list[bytes] = []
        peer = eo_link.LinkPeer(sent.append, clock=lambda: now[0])
        peer.send(eo_link.DATA, b"x")
        while now[0] < eo_link.GIVE_UP_SECONDS - 1:
            now[0] += 0.25
            peer.pump()
        self.assertLess(len(sent), 2 * eo_link.MAX_RETRIES)  # resent less often once the retries are spent
        frame = eo_link.Decoder().feed(sent[0])[0]
        peer.receive(eo_link.encode(eo_link.ACK, 0, frame.seq))
        self.assertIsNone(peer.pending)

    def test_a_silent_mac_is_given_up(self) -> None:
        now = [0.0]
        peer = eo_link.LinkPeer(lambda data: None, clock=lambda: now[0])
        peer.send(eo_link.DATA, b"x")
        with self.assertRaises(ConnectionError):
            while now[0] < 2 * eo_link.GIVE_UP_SECONDS:
                now[0] += 0.25
                peer.pump()
        self.assertGreaterEqual(now[0], eo_link.GIVE_UP_SECONDS)


if __name__ == "__main__":
    unittest.main(verbosity=1)
