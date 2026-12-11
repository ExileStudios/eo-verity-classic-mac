"""The bridge's side of the line to the Mac: a serial cable or a TCP listener.

Two kinds, chosen by eo_bridge.py's options:

- serial (--serial PORT): a null-modem cable. The line is always up.
- listen (--listen HOST:PORT): a TCP socket in place of the cable, for the Mac's own MacTCP, a serial-to-TCP adapter
  or an emulator. One Mac at a time.
  A connection that reads 0 bytes, fails, or stops answering frees the slot. A new call while one is up replaces it
  when the Mac on that one no longer answers (the bridge probes it); a Mac that still answers keeps the line.

The port reports to the bridge through three callbacks: connected(), data(bytes) and gone(reason). The bridge calls
dead(reason) when the link finds the Mac has stopped acknowledging, and probe_window() tells it how long a probe may
take. PORT may be a pyserial URL, such as socket://host:port for tests.
"""

from __future__ import annotations

import selectors
import socket
import sys
import time
from typing import Callable

TCP_KEEPALIVE_IDLE = 20  # seconds of silence before the operating system probes a TCP peer
TCP_KEEPALIVE_INTERVAL = 5
TCP_KEEPALIVE_COUNT = 3
SEND_TIMEOUT = 5.0  # a TCP write that can't finish in this long means the peer is gone


def notice(text: str) -> None:
    print(f"[bridge] {text}", flush=True)


def tcp_keepalive(sock: socket.socket) -> None:
    """Lets the operating system find a peer that vanished without closing (an adapter switched off)."""
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_KEEPALIVE, 1)
    if hasattr(socket, "SIO_KEEPALIVE_VALS"):  # Windows
        sock.ioctl(socket.SIO_KEEPALIVE_VALS, (1, TCP_KEEPALIVE_IDLE * 1000, TCP_KEEPALIVE_INTERVAL * 1000))
        return
    for name, value in (("TCP_KEEPIDLE", TCP_KEEPALIVE_IDLE), ("TCP_KEEPALIVE", TCP_KEEPALIVE_IDLE),
                        ("TCP_KEEPINTVL", TCP_KEEPALIVE_INTERVAL), ("TCP_KEEPCNT", TCP_KEEPALIVE_COUNT)):
        option = getattr(socket, name, None)
        if option is not None:
            try:
                sock.setsockopt(socket.IPPROTO_TCP, option, value)
            except OSError:
                pass


class MacPort:
    """The Mac's side of the bridge: a serial port or a TCP listener (see the module's doc)."""

    def __init__(self, args, selector: selectors.BaseSelector, connected: Callable[[], None],
                 data: Callable[[bytes], None], gone: Callable[[str], None],
                 probe: Callable[[], None], probe_window: Callable[[], float]) -> None:
        self.selector = selector
        self.connected_cb = connected
        self.data_cb = data
        self.gone_cb = gone
        self.probe_cb = probe
        self.probe_window = probe_window
        self.serial = None
        self.listener: socket.socket | None = None
        self.connection: socket.socket | None = None
        self.contender: socket.socket | None = None
        self.contender_deadline = 0.0
        self.contender_mark = 0
        self.bytes_read = 0
        self.last_heard = time.monotonic()
        if args.serial:
            import serial  # pyserial

            self.serial = serial.serial_for_url(args.serial, args.baud, timeout=0, rtscts=args.rtscts, xonxoff=False,
                                                dsrdtr=False)
        else:
            host, port = args.listen.rsplit(":", 1)
            self.listener = socket.create_server((host, int(port)))
            self.listener.setblocking(False)
            selector.register(self.listener, selectors.EVENT_READ, "listen")

    @property
    def kind(self) -> str:
        return "listen" if self.listener is not None else "serial"

    @property
    def is_up(self) -> bool:
        return self.serial is not None or self.connection is not None

    def _heard(self, data: bytes) -> None:
        self.bytes_read += len(data)
        self.last_heard = time.monotonic()
        self.data_cb(data)

    # ---- serial ----

    def poll(self) -> None:
        """Every turn of the bridge's loop: the serial port's bytes, a waiting second call."""
        if self.serial is not None:
            data = self.serial.read(4096)
            if data:
                self._heard(data)
        if self.contender is not None:
            self._settle_contender()

    # ---- listen ----

    def accept(self) -> None:
        assert self.listener is not None
        try:
            connection, peer = self.listener.accept()
        except OSError:
            return
        connection.setblocking(False)
        try:
            tcp_keepalive(connection)
        except OSError:
            pass
        if self.connection is None:
            self._adopt(connection)
            return
        if self.contender is not None:
            notice("a third call while one waits: refused")
            connection.close()
            return
        # A Mac is on the line already. If it still answers, it keeps the line; if not, this call takes its place.
        self.contender = connection
        self.contender_mark = self.bytes_read
        self.contender_deadline = time.monotonic() + self.probe_window()
        notice("a new call while a Mac is on the line: checking that one still answers")
        self.probe_cb()

    def _settle_contender(self) -> None:
        assert self.contender is not None
        if self.connection is None:
            contender, self.contender = self.contender, None
            self._adopt(contender)
        elif self.bytes_read > self.contender_mark:
            notice("the Mac on the line still answers: the new call is refused")
            self.contender.close()
            self.contender = None
        elif time.monotonic() >= self.contender_deadline:
            notice("the Mac on the line no longer answers: the new call takes its place")
            contender, self.contender = self.contender, None
            self.drop("replaced by a new call")
            self._adopt(contender)

    def _adopt(self, connection: socket.socket) -> None:
        self.connection = connection
        self.last_heard = time.monotonic()
        self.selector.register(connection, selectors.EVENT_READ, "mac")
        notice("a Mac connected")
        self.connected_cb()

    def drop(self, reason: str) -> None:
        """Frees the line (listen) and tells the bridge the Mac has gone."""
        if self.connection is not None:
            self.selector.unregister(self.connection)
            try:
                self.connection.close()
            except OSError:
                pass
            self.connection = None
            notice(f"the Mac's connection closed: {reason}")
            self.gone_cb(reason)

    def readable(self) -> None:
        """The listen socket has bytes, or has closed (a read of 0 bytes)."""
        if self.connection is None:
            return
        try:
            data = self.connection.recv(4096)
        except BlockingIOError:
            return
        except OSError as error:
            self.drop(f"read failed: {error}")
            return
        if not data:
            self.drop("the other end closed it")
            return
        self._heard(data)

    # ---- both ----

    def dead(self, reason: str) -> None:
        """The link finds the Mac stopped acknowledging: free a TCP line, or reset a cable."""
        if self.connection is not None:
            self.drop(reason)
        else:
            self.gone_cb(reason)

    def write(self, data: bytes) -> None:
        if self.serial is not None:
            self.serial.write(data)
        elif self.connection is not None:
            try:
                self.connection.settimeout(SEND_TIMEOUT)
                self.connection.sendall(data)
                self.connection.setblocking(False)
            except OSError as error:
                self.drop(f"write failed: {error}")


if __name__ == "__main__":
    sys.exit("mac_port.py is a module of eo_bridge.py")
