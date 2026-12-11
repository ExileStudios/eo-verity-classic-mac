#!/usr/bin/env python3
"""A Hayes modem emulator over TCP, in the style of tcpser, with the line rate and delay of a real modem.

It stands where the Mac's modem would: the Mac (or an emulator's serial port, or the host test client) talks AT
commands to it. "ATDT host:port" dials: the emulator opens a TCP connection there (only to the targets --allow lists),
trains up as a real modem pair does, answers CONNECT <rate>, then relays bytes both ways as the line would carry them:
ten bits a byte (start, eight data, stop) at each direction's own rate, plus a one-way delay on top. When the far end
hangs up it says NO CARRIER and goes back to command mode, as a modem does.

The terminal side either listens (--listen, for the Mac side or a test client that connects) or connects (--connect,
for an emulator whose serial port is a TCP server). Profiles give the classic standards; each value can be overridden:

    profile   down / up (bps)   one-way delay   train-up to CONNECT
    v22bis    2400 / 2400       125 ms          12-15 s
    v32bis    14400 / 14400     70 ms           about 8 s
    v34       33600 / 33600     60 ms           about 10 s
    v90       53000 / 33600     80 ms           about 15 s

"down" is toward the terminal (the Mac), "up" is from it. Without --profile the line is --rate both ways (2400 by
default), with no delay and no train-up, as before.

    python -I modem_sim.py --listen 127.0.0.1:47401 --profile v22bis --allow 127.0.0.1:47400
    python -I modem_sim.py --connect 127.0.0.1:2323 --profile v34 --allow 127.0.0.1:47400

Every line it logs carries a timestamp (perf_counter: one clock for every process on the machine): the dial, CONNECT,
NO CARRIER, and the first byte of each burst from the terminal (with its first bytes in hex), so a keypress can be
followed to its effect.

Supported: AT, ATZ, ATE0/E1, ATV1, ATS0=n, ATH, ATDT/ATDP/ATD. Not supported: the +++ escape (hang up by closing).
This is a test tool; tcpser itself (github.com/go4retro/tcpser) does the same for emulators that need a full one.
"""

from __future__ import annotations

import argparse
import random
import socket
import sys
import threading
import time
from collections import deque

# name: (down bps, up bps, one-way delay ms, train-up seconds low, high)
PROFILES = {
    "v22bis": (2400, 2400, 125, 12.0, 15.0),
    "v32bis": (14400, 14400, 70, 7.0, 9.0),
    "v34": (33600, 33600, 60, 9.0, 11.0),
    "v90": (53000, 33600, 80, 14.0, 16.0),
}
BURST_GAP_S = 0.05  # terminal bytes after this much silence start a new burst


def clock() -> float:
    return time.perf_counter()


def log(text: str) -> None:
    print(f"[modem] t={clock():.6f} {text}", flush=True)


class Line:
    """One direction of the line: paced to its rate (ten bits a byte), then delayed by the one-way latency.

    Bytes are scheduled as they arrive: each leaves the sending modem when the line is free, and reaches the far end
    the latency later. A worker thread delivers them in groups, so the average rate is exact even where the operating
    system's sleep is coarser than one byte's time.
    """

    def __init__(self, rate: int, latency_s: float, sink: socket.socket) -> None:
        self.seconds_per_byte = 10.0 / rate if rate > 0 else 0.0
        self.latency_s = latency_s
        self.sink = sink
        self.next_free = 0.0
        self.scheduled: deque[tuple[float, int]] = deque()
        self.condition = threading.Condition()
        self.closed = False
        threading.Thread(target=self.deliver, daemon=True).start()

    def put(self, data: bytes) -> None:
        with self.condition:
            now = clock()
            for byte in data:
                self.next_free = max(self.next_free, now) + self.seconds_per_byte
                self.scheduled.append((self.next_free + self.latency_s, byte))
            self.condition.notify()

    def drained(self) -> bool:
        with self.condition:
            return not self.scheduled

    def close(self) -> None:
        with self.condition:
            self.closed = True
            self.condition.notify()

    def deliver(self) -> None:
        while True:
            with self.condition:
                while not self.scheduled and not self.closed:
                    self.condition.wait()
                if self.closed and not self.scheduled:
                    return
                now = clock()
                ready = bytearray()
                while self.scheduled and self.scheduled[0][0] <= now:
                    ready.append(self.scheduled.popleft()[1])
                wait = self.scheduled[0][0] - now if self.scheduled and not ready else 0.0
            if ready:
                try:
                    self.sink.sendall(bytes(ready))
                except OSError:
                    with self.condition:
                        self.scheduled.clear()
                        self.closed = True
                    return
            elif wait > 0:
                time.sleep(min(wait, 0.05))


class ModemSession:
    def __init__(self, terminal: socket.socket, args: argparse.Namespace) -> None:
        self.terminal = terminal
        self.args = args
        self.echo = True
        self.remote: socket.socket | None = None
        self.to_terminal: Line | None = None
        self.to_remote: Line | None = None
        self.last_terminal_byte = 0.0

    def reply(self, text: str) -> None:
        self.terminal.sendall(f"\r\n{text}\r\n".encode("ascii"))

    def command(self, line: str) -> None:
        text = line.strip().upper()
        if not text.startswith("AT"):
            return
        body = text[2:]
        if body.startswith(("DT", "DP", "D")):
            target = line.strip()[2:].lstrip("DdTtPp").strip()
            self.dial(target)
            return
        if body.startswith("H"):
            self.hang_up()
        if body.startswith("Z"):
            self.echo = True
        if "E0" in body:
            self.echo = False
        if "E1" in body:
            self.echo = True
        self.reply("OK")

    def dial(self, target: str) -> None:
        log(f"dial {target}")
        if target not in self.args.allow:
            log(f"dial refused: {target!r} is not an allowed target")
            self.reply("NO ANSWER")
            return
        host, port = target.rsplit(":", 1)
        try:
            remote = socket.create_connection((host, int(port)), timeout=10)
        except OSError:
            log("NO CARRIER (the far end did not answer)")
            self.reply("NO CARRIER")
            return
        remote.settimeout(None)  # the connect timeout must not become a silence timeout: calls go quiet
        remote.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        if self.args.train > 0:
            log(f"training {self.args.train:.1f} s")
            time.sleep(self.args.train)  # ringing, the answer tone, then the modems' handshake
        self.remote = remote
        self.to_terminal = Line(self.args.rate_down, self.args.latency_s, self.terminal)
        self.to_remote = Line(self.args.rate_up, self.args.latency_s, remote)
        log(f"CONNECT {self.args.rate_down} to {target} (down {self.args.rate_down}, up {self.args.rate_up} bps, "
            f"delay {self.args.latency_s * 1000:.0f} ms)")
        self.reply(f"CONNECT {self.args.rate_down}")
        threading.Thread(target=self.remote_to_terminal, args=(remote,), daemon=True).start()

    def hang_up(self) -> None:
        if self.remote is not None:
            try:
                self.remote.close()
            except OSError:
                pass
            self.remote = None

    def remote_to_terminal(self, remote: socket.socket) -> None:
        line = self.to_terminal
        assert line is not None
        try:
            while True:
                data = remote.recv(4096)
                if not data:
                    break
                line.put(data)
        except OSError:
            pass
        while not line.drained() and not line.closed:
            time.sleep(0.02)  # what is already on the line still arrives before the carrier drops
        line.close()
        if self.to_remote is not None:
            self.to_remote.close()
        if self.remote is remote:
            self.remote = None
        try:
            self.reply("NO CARRIER")
        except OSError:
            pass
        log("NO CARRIER")

    def from_terminal(self, data: bytes) -> None:
        """Data mode: the bytes go up the line; the first byte of each burst is logged."""
        now = clock()
        if now - self.last_terminal_byte > BURST_GAP_S:
            print(f"[modem] t={now:.6f} burst from terminal: first={data[:8].hex()}", flush=True)
        self.last_terminal_byte = now
        if self.to_remote is not None:
            self.to_remote.put(data)

    def run(self) -> None:
        line = bytearray()
        try:
            while True:
                data = self.terminal.recv(1024)
                if not data:
                    break
                if self.remote is not None:
                    self.from_terminal(data)
                    continue
                for at, byte in enumerate(data):
                    if self.echo:
                        self.terminal.sendall(bytes((byte,)))
                    if byte in (13, 10):
                        if line:
                            self.command(line.decode("ascii", "replace"))
                            line.clear()
                            if self.remote is not None:
                                if data[at + 1:]:
                                    self.from_terminal(data[at + 1:])  # what follows the dial belongs to the call
                                break
                    else:
                        line.append(byte)
        except OSError:
            pass
        self.hang_up()
        for side in (self.to_terminal, self.to_remote):
            if side is not None:
                side.close()
        try:
            self.terminal.close()
        except OSError:
            pass
        log("terminal gone")


def apply_profile(args: argparse.Namespace) -> None:
    """Fills in the rates, the delay and the train-up from --profile; explicit flags win."""
    base = PROFILES[args.profile] if args.profile else (2400, 2400, 0, 0.0, 0.0)
    args.rate_down = args.rate_down or args.rate or base[0]
    args.rate_up = args.rate_up or args.rate or base[1]
    args.latency_s = (args.latency_ms if args.latency_ms is not None else base[2]) / 1000.0
    args.train = args.train_s if args.train_s is not None else random.Random(args.seed).uniform(base[3], base[4])


def serve_terminal(terminal: socket.socket, args: argparse.Namespace) -> threading.Thread:
    terminal.settimeout(None)
    terminal.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    session = threading.Thread(target=ModemSession(terminal, args).run, daemon=True)
    session.start()
    return session


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    side = parser.add_mutually_exclusive_group(required=True)
    side.add_argument("--listen", help="host:port where the Mac's serial side connects")
    side.add_argument("--connect", help="host:port of an emulator's serial port (a TCP server) to connect to")
    parser.add_argument("--profile", choices=sorted(PROFILES), help="a standard's rates, delay and train-up")
    parser.add_argument("--rate", type=int, help="line rate both ways in bits a second (default 2400 or the profile)")
    parser.add_argument("--rate-down", type=int, help="rate toward the terminal (the Mac)")
    parser.add_argument("--rate-up", type=int, help="rate from the terminal")
    parser.add_argument("--latency-ms", type=float, help="one-way delay on top of the pacing")
    parser.add_argument("--train-s", type=float, help="seconds from the dial to CONNECT (default: the profile's)")
    parser.add_argument("--seed", type=int, help="seed for the train-up time within the profile's range")
    parser.add_argument("--allow", action="append", default=[], help="host:port that ATDT may dial (repeatable)")
    parser.add_argument("--seconds", type=float, help="stop after this long (tests)")
    parser.add_argument("--verbose", action="store_true", help="kept for older scripts: every line is logged now")
    args = parser.parse_args(argv)
    apply_profile(args)
    log(f"profile {args.profile or 'plain'}: down {args.rate_down}, up {args.rate_up} bps, "
        f"delay {args.latency_s * 1000:.0f} ms, train-up {args.train:.1f} s")
    deadline = None if args.seconds is None else clock() + args.seconds
    if args.connect:
        host, port = args.connect.rsplit(":", 1)
        while deadline is None or clock() < deadline:
            try:
                terminal = socket.create_connection((host, int(port)), timeout=5)
            except OSError:
                time.sleep(1.0)
                continue
            terminal.settimeout(None)
            log(f"connected to the terminal at {args.connect}")
            session = serve_terminal(terminal, args)
            while session.is_alive() and (deadline is None or clock() < deadline):
                session.join(0.5)
            time.sleep(1.0)
        return 0
    host, port = args.listen.rsplit(":", 1)
    server = socket.create_server((host, int(port)))
    server.settimeout(0.5)
    while deadline is None or clock() < deadline:
        try:
            terminal, _ = server.accept()
        except socket.timeout:
            continue
        serve_terminal(terminal, args)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
