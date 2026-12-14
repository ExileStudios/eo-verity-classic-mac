# The link between the Mac and the bridge

The Mac and the bridge talk over the serial line in small, checked frames. The Mac side is
`mac/src/link/eo_link.c` (framing and CRC), `mac/src/link/mac_serial.c` (the Serial Driver) and
`mac/src/LinkTransport.cpp` (Verity's transport over the link); the bridge side is `bridge/eo_link.py` and
`bridge/eo_bridge.py`.

```
Mac                                  serial cable, or TCP through MacTCP     bridge (a modern PC)       server
eo_link.c          SLIP frames + CRC  <========== 19200 bps and up ==========>  eo_link.py
LinkTransport.cpp  the game's bytes in DATA frames                              eo_bridge.py  <-TCP->  server
```

## Frames

SLIP framing (RFC 1055): END (0xC0), the frame, END. Inside a frame, 0xC0 is sent as 0xDB 0xDC and 0xDB as 0xDB 0xDD.

| field | bytes | meaning |
| --- | --- | --- |
| type | 1 | below |
| seq | 1 | 1 to 255, wrapping; 0 in ACK |
| ack | 1 | the last sequence number received in order |
| payload | 0 to 512 | depends on the type |
| crc | 2 | CRC-16/CCITT-FALSE (0x1021, start 0xFFFF), big-endian, over type, seq, ack and payload |

| type | name | direction | payload |
| --- | --- | --- | --- |
| 1 | HELLO | Mac to bridge | link version (1), largest payload (2), mode (1: 0, relay), then optionally the line's rate in bits a second (4, big-endian: a modem's CONNECT rate; the bridge times its resends by it), then optionally flags (1: bit 0, the link runs over TCP end to end) |
| 2 | HELLO_OK | bridge to Mac | link version (1), largest payload (2), bridge name |
| 3 | OPEN | Mac to bridge | connect to the bridge's server |
| 4 | OPENED | bridge to Mac | connected |
| 5 | CLOSED | either way | reason (text) |
| 6 | DATA | either way | the game's TCP bytes, unchanged |
| 7 | ACK | either way | none |

**Reliability.** Stop-and-wait: every frame but ACK is numbered and acknowledged; a duplicate is acknowledged again
and dropped; a frame that fails its CRC is dropped and resent after a timeout. The line speed sets the largest
payload (64 bytes at 2400 bps, 256 at 9600, 512 above) and the timeout (about 1.1 s at 2400 bps). The bridge sends
DATA queued behind each other in one frame, up to that payload. After eight resends it resends four times less often,
and it gives the Mac up after 45 s without an ACK: an SE loading a map can leave the line unread for many seconds.

**Over TCP end to end.** With the Line setting `tcp:` the link runs over the Mac's own TCP connection (MacTCP or
Open Transport, on a network or a PPP line), where nothing is lost or damaged. The Mac then sends HELLO's flag
bit 0, uses 512-byte frames whatever its `baud` setting, and both sides resend a frame only after 30 s without its
ACK. Timed for the line rate, a 2400 bps PPP line (where a frame and its ACK take about as long as the 1.1 s resend
time) got copies of nearly every frame. The copies queued behind each other, and after ten resends the Mac gave the
bridge up. A WiFi modem or a modem over TCP (`tcpmodem:`) still uses the serial timing, since a serial line is part
of its path.

## Relay

DATA frames carry the game's TCP bytes unchanged in both directions. Verity's own packet code on the Mac runs the
0.0.28 protocol itself, encryption included, as it does over Winsock; the bridge only relays. The Mac opens the
link with HELLO, then OPEN; the bridge connects to the one server it was started with and answers OPENED. A
CLOSED either way ends the game connection. An empty DATA frame carries nothing for the game: the bridge sends one
to ask a silent Mac for an ACK.

The same frames run over a TCP connection in place of the serial line (the Line setting `tcp:a.b.c.d:port`,
through MacTCP), for Macs and emulators whose serial port cannot reach the bridge.
