"""The serial link between a classic Macintosh and the bridge: the Python half of mac/src/link/eo_link.c.

SLIP framing (RFC 1055) around type, seq, ack, payload and a CRC-16/CCITT-FALSE (big endian). Every frame type but
ACK is sequenced and acknowledged, stop-and-wait in each direction. docs/LINK.md describes the protocol.
"""

from __future__ import annotations

import time
from dataclasses import dataclass
from typing import Callable

LINK_VERSION = 1
MAX_PAYLOAD = 512
END, ESC, ESC_END, ESC_ESC = 0xC0, 0xDB, 0xDC, 0xDD

HELLO, HELLO_OK, OPEN, OPENED, CLOSED, DATA, ACK = range(1, 8)
MODE_RELAY = 0
TYPE_NAMES = {HELLO: "HELLO", HELLO_OK: "HELLO_OK", OPEN: "OPEN", OPENED: "OPENED", CLOSED: "CLOSED", DATA: "DATA",
              ACK: "ACK"}

RESEND_SECONDS = 1.5
MAX_RETRIES = 8
# HELLO's flags byte (after the line's rate): the Mac's link runs over TCP end to end, where nothing is lost.
HELLO_RELIABLE = 1
# There a frame is resent only after this long without its ACK (the Mac's kReliableResendSeconds).
RELIABLE_RESEND_SECONDS = 30.0
# A Mac that has not acknowledged for this long is gone. A slow one (an SE loading a map) can leave the line unread
# for many seconds and then carry on; the server itself drops a player after two unanswered pings, 20 to 40 s.
GIVE_UP_SECONDS = 45.0
# Past MAX_RETRIES a frame is resent this many times less often, so a busy Mac's input buffer is not filled with copies.
SLOW_RESEND_FACTOR = 4


def crc16(data: bytes, crc: int = 0xFFFF) -> int:
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def encode(frame_type: int, seq: int, ack: int, payload: bytes = b"") -> bytes:
    if len(payload) > MAX_PAYLOAD:
        raise ValueError(f"payload of {len(payload)} bytes exceeds {MAX_PAYLOAD}")
    body = bytes((frame_type, seq & 0xFF, ack & 0xFF)) + payload
    crc = crc16(body)
    body += bytes((crc >> 8, crc & 0xFF))
    out = bytearray((END,))
    for byte in body:
        if byte == END:
            out += bytes((ESC, ESC_END))
        elif byte == ESC:
            out += bytes((ESC, ESC_ESC))
        else:
            out.append(byte)
    out.append(END)
    return bytes(out)


@dataclass(frozen=True)
class Frame:
    type: int
    seq: int
    ack: int
    payload: bytes


class Decoder:
    """Bytes in, complete frames out; damaged frames are counted and dropped."""

    def __init__(self) -> None:
        self.buffer = bytearray()
        self.escaped = False
        self.bad_frames = 0

    def feed(self, data: bytes) -> list[Frame]:
        frames = []
        for byte in data:
            if byte == END:
                if self.buffer:
                    frame = self._finish()
                    if frame:
                        frames.append(frame)
                self.buffer.clear()
                self.escaped = False
                continue
            if self.escaped:
                self.escaped = False
                byte = {ESC_END: END, ESC_ESC: ESC}.get(byte, byte)
            elif byte == ESC:
                self.escaped = True
                continue
            self.buffer.append(byte)
        return frames

    def _finish(self) -> Frame | None:
        body = bytes(self.buffer)
        if len(body) < 5 or len(body) > 5 + MAX_PAYLOAD or crc16(body[:-2]) != (body[-2] << 8 | body[-1]):
            self.bad_frames += 1
            return None
        return Frame(body[0], body[1], body[2], body[3:-2])


class LinkPeer:
    """One end of the link: sequencing, acknowledgement, resends, and a queue of frames to send in order."""

    def __init__(self, write: Callable[[bytes], None], max_payload: int = MAX_PAYLOAD,
                 clock: Callable[[], float] = time.monotonic) -> None:
        self.write = write
        self.max_payload = max_payload
        self.clock = clock
        self.decoder = Decoder()
        self.resend_seconds = RESEND_SECONDS
        self.reset()

    def reset(self) -> None:
        self.next_seq = 1
        self.last_received = 0
        self.pending: tuple[int, bytes] | None = None
        self.pending_sent = 0.0
        self.pending_first_sent = 0.0
        self.retries = 0
        self.queue: list[tuple[int, bytes]] = []

    def send(self, frame_type: int, payload: bytes = b"") -> None:
        """Queues a sequenced frame; DATA longer than the peer's limit is split."""
        if frame_type == DATA:
            for start in range(0, len(payload), self.max_payload):
                self.queue.append((DATA, payload[start:start + self.max_payload]))
        else:
            self.queue.append((frame_type, payload))
        self.pump()

    def pump(self) -> None:
        """Sends the next queued frame if none is waiting for its ACK; resends one that waited too long."""
        now = self.clock()
        if self.pending is not None:
            wait = self.resend_seconds * (SLOW_RESEND_FACTOR if self.retries >= MAX_RETRIES else 1)
            if now - self.pending_sent >= wait:
                self.retries += 1
                if self.retries > MAX_RETRIES and now - self.pending_first_sent >= GIVE_UP_SECONDS:
                    raise ConnectionError("the Mac stopped acknowledging")
                self.pending_sent = now
                self.write(self.pending[1])
            return
        if self.queue:
            frame_type, payload = self.queue.pop(0)
            # DATA queued behind each other goes in one frame, up to the peer's limit: one frame waits for its ACK
            # at a time, and a slow Mac acknowledges about once a game loop, so many small frames would back up.
            if frame_type == DATA:
                while (self.queue and self.queue[0][0] == DATA
                       and len(payload) + len(self.queue[0][1]) <= self.max_payload):
                    payload += self.queue.pop(0)[1]
            seq = self.next_seq
            self.next_seq = 1 if seq == 255 else seq + 1
            encoded = encode(frame_type, seq, self.last_received, payload)
            self.pending = (seq, encoded)
            self.pending_sent = now
            self.pending_first_sent = now
            self.retries = 0
            self.write(encoded)

    def receive(self, data: bytes) -> list[Frame]:
        """Handles received bytes; returns each new sequenced frame once, in order."""
        fresh = []
        for frame in self.decoder.feed(data):
            if self.pending is not None and frame.ack == self.pending[0]:
                self.pending = None
            if frame.type == ACK:
                continue
            if frame.type == HELLO and frame.seq != self.last_received:
                # A Mac starting over: forget the old session's sequence numbers.
                self.reset()
            if frame.seq == self.last_received:
                self.write(encode(ACK, 0, self.last_received))
                continue
            self.last_received = frame.seq
            self.write(encode(ACK, 0, self.last_received))
            fresh.append(frame)
        self.pump()
        return fresh


def resend_seconds_for(baud: int) -> float:
    """How long a frame waits for its ACK: the largest frame and an ACK across the line, plus half a second."""
    payload = payload_for_baud(baud)
    frame_bits = 10 * (2 * (payload + 5) + 2 + 12)
    return frame_bits / max(baud, 300) + 0.5


def payload_for_baud(baud: int) -> int:
    """EO_LINK_PAYLOAD_FOR_BAUD: small frames on slow lines, so a damaged one is cheap to resend."""
    return 64 if baud <= 2400 else 256 if baud <= 9600 else MAX_PAYLOAD

