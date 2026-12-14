#!/usr/bin/env python3
"""The serial bridge: a classic Macintosh on one side, an EO game server on the other.

A Macintosh SE has no TCP/IP of its own. This bridge runs on a modern machine wired to the Mac's modem port. It
speaks the link protocol (docs/LINK.md) to the Mac and holds the TCP connection to the game server. The game's bytes
go untouched in both directions (relay): Verity's own packet code on the Mac runs the 0.0.28 protocol itself,
encryption included, as it does over Winsock. Once a second a [stats] line gives the bytes to and from the Mac and
the link's backlog.

The Mac side (mac_port.py) is a serial cable or a TCP socket in place of the cable (the Mac's own MacTCP, a
serial-to-TCP adapter, or an emulator); serial ports need pyserial, installed separately:

    python -I eo_bridge.py --serial COM3 --baud 19200 --server 127.0.0.1:47328
    python -I eo_bridge.py --listen 0.0.0.0:47400 --server 127.0.0.1:47328

On a TCP line, a dead connection frees the line, and a new connection replaces one whose Mac no longer answers.
A Mac that dials in through a modem tells the bridge its CONNECT rate in HELLO, and the bridge times its resends for
that call; --baud is the rate for a Mac that does not. With a modem of its own on --serial, the bridge's port can run
at 57600 or 115200 with --rtscts while the modems agree the line's rate. docs/HARDWARE.md has the setups.

The bridge connects only to the one --server it is given: it is not an open proxy.

This is a development prototype in Python. A bridge shipped to players would follow the project's rule for operator
tools and be C++.
"""

from __future__ import annotations

import argparse
import selectors
import socket
import struct
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import eo_link  # noqa: E402
import mac_port  # noqa: E402

BRIDGE_NAME = b"EO Verity Classic Mac bridge 0.3"
FRAME_OVERHEAD = 7  # END, type, seq, ack, CRC (2), END: the link's cost per frame before escaping
# How long a probe of a Mac on a link over TCP end to end may take before a new connection takes the line.
RELIABLE_PROBE_SECONDS = 20.0


def clock() -> float:
    """The timestamp of every log line: QueryPerformanceCounter on Windows, one clock for all processes."""
    return time.perf_counter()


class Bridge:
    def __init__(self, args: argparse.Namespace) -> None:
        self.args = args
        self.selector = selectors.DefaultSelector()
        self.link = eo_link.LinkPeer(self.count_and_write)
        self.link.resend_seconds = eo_link.resend_seconds_for(args.baud)
        self.linked = False  # the Mac's HELLO has come on this connection or call
        self.mac = mac_port.MacPort(args, self.selector, self.mac_connected, self.mac_data, self.mac_gone,
                                    self.probe, self.probe_window)
        self.game: socket.socket | None = None
        self.verbose = args.verbose
        # Accounting: totals, and the counts since the last [stats] line.
        self.bytes_to_mac = 0
        self.second_to_mac = 0
        self.session_started: float | None = None
        self.next_stats = 0.0
        self.read_mark = 0

    def count_and_write(self, data: bytes) -> None:
        self.bytes_to_mac += len(data)
        self.second_to_mac += len(data)
        self.mac.write(data)

    def log(self, text: str) -> None:
        if self.verbose:
            print(f"[bridge] t={clock():.6f} {text}", flush=True)

    def link_backlog(self) -> int:
        """Bytes handed to the link and not yet acknowledged: the queued frames and the one in flight."""
        queued = sum(len(payload) + FRAME_OVERHEAD for _, payload in self.link.queue)
        return queued + (len(self.link.pending[1]) if self.link.pending is not None else 0)

    def stats(self) -> None:
        """Once a second while a Mac is on the line: one parseable line of the link's load."""
        now = clock()
        if self.session_started is None or now < self.next_stats:
            return
        self.next_stats = now + 1.0
        from_mac = self.mac.bytes_read - self.read_mark
        self.read_mark = self.mac.bytes_read
        print(f"[stats] t={now - self.session_started:.1f} clock={now:.6f} to_mac={self.second_to_mac} "
              f"from_mac={from_mac} backlog={self.link_backlog()}", flush=True)
        self.second_to_mac = 0

    # ---- the game connection ----

    def open_game(self) -> bool:
        self.close_game("reopened", tell_mac=False)
        host, port = self.args.server.rsplit(":", 1)
        try:
            self.game = socket.create_connection((host, int(port)), timeout=10)
        except OSError as error:
            self.link.send(eo_link.CLOSED, f"server unreachable: {error.strerror}".encode()[:60])
            return False
        self.game.setblocking(False)
        self.game.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.selector.register(self.game, selectors.EVENT_READ, "game")
        self.log(f"game connection open to {self.args.server}")
        return True

    def send_game(self, data: bytes) -> None:
        if self.game is not None and data:
            try:
                self.game.setblocking(True)
                self.game.sendall(data)
                self.game.setblocking(False)
            except OSError as error:
                self.log(f"game send failed: {error}")

    def close_game(self, reason: str, tell_mac: bool = True) -> None:
        if self.game is not None:
            self.selector.unregister(self.game)
            self.game.close()
            self.game = None
            self.log(f"game connection closed: {reason}")
            if tell_mac:
                self.link.send(eo_link.CLOSED, reason.encode("ascii", "replace")[:60])

    # ---- the link ----

    def handle(self, frame: eo_link.Frame) -> None:
        self.log(f"mac -> {eo_link.TYPE_NAMES.get(frame.type, frame.type)} seq {frame.seq} "
                 f"({len(frame.payload)} bytes)")
        if frame.type == eo_link.HELLO:
            self.linked = True
            self.close_game("the Mac started over", tell_mac=False)
            if len(frame.payload) >= 3:
                self.link.max_payload = max(16, min(eo_link.MAX_PAYLOAD, frame.payload[1] << 8 | frame.payload[2]))
            # The call's own rate (a modem's CONNECT rate), after the mode: resends are timed by it, so one bridge
            # answers a 2400 bps call and a 33600 one alike. A Mac that sends none: --baud.
            rate = self.args.baud
            if len(frame.payload) >= 8:
                rate = struct.unpack(">I", frame.payload[4:8])[0] or self.args.baud
            self.link.resend_seconds = eo_link.resend_seconds_for(rate)
            # The flags after the rate: a Mac on its own TCP connection (MacTCP or Open Transport, its "tcp:" line)
            # loses nothing, so frames are resent only after a long silence. Timed for the rate, a 2400 bps PPP line
            # got a copy of nearly every frame, and the copies held up the frames behind them.
            reliable = len(frame.payload) >= 9 and bool(frame.payload[8] & eo_link.HELLO_RELIABLE)
            if reliable:
                self.link.resend_seconds = eo_link.RELIABLE_RESEND_SECONDS
            self.log(f"link up: frames up to {self.link.max_payload} bytes, line {rate} bps"
                     + (", over TCP end to end" if reliable else ""))
            self.link.send(eo_link.HELLO_OK, bytes((eo_link.LINK_VERSION,)) +
                           struct.pack(">H", eo_link.MAX_PAYLOAD) + BRIDGE_NAME)
        elif frame.type == eo_link.OPEN:
            if self.open_game():
                self.link.send(eo_link.OPENED)
        elif frame.type == eo_link.DATA:
            self.send_game(frame.payload)
        elif frame.type == eo_link.CLOSED:
            self.close_game("closed by the Mac", tell_mac=False)

    # ---- the Mac's line (mac_port.py) ----

    def mac_connected(self) -> None:
        self.log("Mac connected")
        self.link.reset()
        self.linked = False
        self.session_started = clock()
        self.next_stats = self.session_started + 1.0
        self.read_mark = self.mac.bytes_read

    def mac_data(self, data: bytes) -> None:
        for frame in self.link.receive(data):
            self.handle(frame)

    def mac_gone(self, reason: str) -> None:
        self.log(f"Mac disconnected: {reason}")
        self.close_game("the Mac went away", tell_mac=False)
        self.link.reset()
        self.linked = False
        self.session_started = None
        if self.mac.kind == "serial":
            self.mac_connected()  # a cable stays up: the next HELLO starts the Mac's next session

    def probe_window(self) -> float:
        """How long a probe of the Mac may take: its frame's resend schedule twice over, and a margin (on a link over
        TCP end to end, where resends are rare, the time a slow line's round trip can take)."""
        if self.link.resend_seconds >= eo_link.RELIABLE_RESEND_SECONDS:
            return RELIABLE_PROBE_SECONDS
        return max(3.0, 2 * self.link.resend_seconds + 0.5)

    def probe(self) -> None:
        """Asks the Mac for an ACK: an empty DATA frame, unless a frame already waits for one."""
        if self.link.pending is None and not self.link.queue:
            self.link.send(eo_link.DATA, b"")

    def keepalive(self) -> None:
        """A Mac silent for --keepalive seconds gets a probe; one that never acknowledges is found dead by the link."""
        if (self.args.keepalive > 0 and self.linked and self.mac.is_up and
                time.monotonic() - self.mac.last_heard >= self.args.keepalive):
            self.probe()

    def run(self, seconds: float | None) -> int:
        deadline = None if seconds is None else clock() + seconds
        self.log("waiting for the Mac")
        if self.mac.kind == "serial":
            self.mac_connected()
        while deadline is None or clock() < deadline:
            if self.selector.get_map():
                events = self.selector.select(timeout=0.01)
            else:  # a serial line and no game connection yet: Windows' select() takes no empty set
                time.sleep(0.01)
                events = []
            for key, _ in events:
                if key.data == "listen":
                    self.mac.accept()
                elif key.data == "mac":
                    self.mac.readable()
                elif key.data == "game" and self.game is not None:
                    try:
                        data = self.game.recv(65536)
                    except BlockingIOError:
                        continue
                    except OSError:
                        data = b""
                    if not data:
                        self.close_game("the server closed the connection")
                    else:
                        self.link.send(eo_link.DATA, data)
            self.mac.poll()
            if self.mac.is_up:
                self.keepalive()
                try:
                    self.link.pump()
                except ConnectionError as error:
                    self.log(str(error))
                    self.mac.dead("the Mac stopped answering")
                    continue
                self.stats()
        print(f"[bridge] link bytes: {self.bytes_to_mac} to the Mac, {self.mac.bytes_read} from the Mac; "
              f"bad frames received {self.link.decoder.bad_frames}", flush=True)
        return 0


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    mac = parser.add_mutually_exclusive_group(required=True)
    mac.add_argument("--serial", help="the serial port wired to the Mac's modem port, or a pyserial URL "
                                      "(needs pyserial)")
    mac.add_argument("--listen", help="host:port of a TCP socket that stands in for the serial cable")
    parser.add_argument("--baud", type=int, default=19200,
                        help="the line rate toward the Mac in bits a second: the serial port's rate, and resends "
                             "for a Mac that does not give its own")
    parser.add_argument("--rtscts", action="store_true",
                        help="hardware handshaking on --serial (a modem answering at 57600 or 115200)")
    parser.add_argument("--server", required=True, help="host:port of the game server's TCP listener")
    parser.add_argument("--seconds", type=float, help="stop after this long (tests)")
    parser.add_argument("--keepalive", type=float, default=20.0,
                        help="seconds of silence from the Mac before the bridge checks it still answers (0: never)")
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args(argv)
    return Bridge(args).run(args.seconds)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
