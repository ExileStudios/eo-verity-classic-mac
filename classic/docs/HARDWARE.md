# Connecting a real Mac

A classic Mac running EO Verity Classic Mac reaches the game in one of three ways:

1. through a **bridge** (`bridge/eo_bridge.py`, on a modern PC) that holds the TCP connection to the game server. The
   Mac talks to the bridge in the link protocol ([LINK.md](LINK.md)) over its modem port: a cable to the PC, or a
   **modem** that dials the bridge (a phone line to a modem on the bridge's side, or a WiFi modem that turns the dial
   into a TCP connection);
2. through the bridge over **TCP**, where the Mac has MacTCP or Open Transport and a network;
3. **directly** to the game server over TCP, with no bridge (Mac OS 9 with Open Transport, or any Mac with MacTCP and
   a network).

Everything here was tested in emulators only (PCE as a Macintosh SE and Plus, Basilisk II as a Quadra 800, QEMU as a
Power Mac G4 on Mac OS 9.2.2, the modems emulated by `tests/modem_sim.py`). No real Mac, cable or modem has been tried
yet: treat each setup below as the first test of it.

## Settings

The app reads its settings from the `STR#` 128 resource (`mac/rsrc/verity.r`, editable with ResEdit), then from a
text file named **Verity Settings** beside the app, if there is one. Each line of the file is `name = value`; `#`
starts a comment. SimpleText or TeachText can edit it. Lines in the file win over the resource.

| name | resource item | meaning | default |
| --- | --- | --- | --- |
| `baud` | 1 | the modem port's speed | `19200` |
| `data` | 2 | the data folder, beside the app | `data` |
| `sound` | | `on` or `off` for WAV effects and ambience (compact and PowerPC builds) | SE template: `off`; PowerPC: `on` |
| `music` | | `on` or `off` for map and jukebox MIDI (compact and PowerPC builds) | SE template: `off`; PowerPC: `on` |
| `low_resource` | | `on` for lighter rendering, `off` for normal rendering, `auto` for hardware detection. The compact build always uses it. | `auto` |
| | 3 | close after this many milliseconds (unattended tests) | never |
| `line` | 4 | empty: the modem port. `tcp:host:port`: the bridge's `--listen` over TCP. `direct:host:port`: the game server over TCP, no bridge. `direct`: the host and port from the game's `setup.ini`. Each host can be a DNS name or IPv4 address. | empty |
| `init` | 5 | the modem's set-up command | `ATZ` |
| `dial` | 6 | the dial command: `ATDT` and a phone number, or `ATDT` and `host:port` for a WiFi modem. Empty: no modem (a cable) | empty |
| `handshake` | 7 | `hardware` (the Mac sends only while the modem holds CTS up) or `none`. Empty: hardware when dialing above 9600 bps | empty |
| `port` | | the serial port: its name in the system's list (`Internal Modem`), or its drivers' prefix (`A`: `.AIn` and `.AOut`, the modem port), or `list` to show the system's list of ports and their drivers in a message box when the game connects | found by the app |

The two audio keys override `data:config:setup.ini` independently. Add them to an existing `Verity Settings` if missing, save as MacRoman with CR line breaks and restart. The settings file is not overwritten on an in-place SE install. Install the full audio-enabled set once before using app-only updates.

For a slower colour Mac, try `low_resource = on` and restart. The launch notice confirms it is active. This keeps the original colour graphics and audio files. The PowerPC client allocates about 1 MiB of additional memory when music first plays. Normal windowed rendering uses 32-bit surfaces. If returning to the menu runs out of memory after an upgrade, quit the application and check its preferred size in Finder's Get Info: use 32,768 KiB on PowerPC.

Without `port`, the app asks the Communications Resource Manager (Mac OS 8 and 9 on PowerPC) for the serial ports,
and takes one named like an internal modem, else one named like a modem, else `.AIn` and `.AOut` (every 68k Mac's
modem port). An iMac has no modem port of its own: its internal modem is in that list. The trace (test builds:
`verity-trace.txt`) has every port found.

The `line` value `tcpmodem:host:port` carries the modem's serial line over TCP instead (a modem server); the app
dials through it as through the modem port. The tests use it with an emulated modem.

## 1. A modem that dials the bridge

The Mac's modem port drives a Hayes-compatible modem. When the game connects (after Play Game), the app sends the
set-up command, waits for `OK`, sends the dial command, and starts the link once the modem says `CONNECT`. It shows
the rate the modems agreed (`Connected at 33600 bps`) for a few seconds in the window's bottom-left corner, and times
the link for that rate. `NO CARRIER`, `BUSY`, `NO DIALTONE`, `NO ANSWER`, `ERROR`, or 90 s without `CONNECT` ends the
attempt as a refused connection. Leaving the game hangs the modem up (`+++`, then `ATH`).

The modem port and the phone line run at different speeds. Set the port **faster than the line** and let the modems
negotiate the line's rate:

| Mac | modem | `baud` | `handshake` | `init` |
| --- | --- | --- | --- | --- |
| Macintosh SE, Plus | external 2400 bps | `2400` | `none` (or a hardware handshaking cable and `hardware`) | `ATZ` |
| Macintosh SE, Plus | external 14400 to 33600 bps | `19200` or `57600` | `hardware` (needs a hardware handshaking cable) | `AT&F` |
| iMac G3, Power Macs | internal or external 33600 / 56k | `57600` | empty (hardware) | `AT&F` |

`AT&F` loads the modem's factory settings, which on most modems turn on its error correction (V.42/LAPM) and data
compression (V.42bis), and hardware flow control. Keep them on: the link resends what a noisy line damages, and the
modem's compression helps the game's text. A modem that needs more (for example `AT&F1` on a US Robotics, or a
`&K3`) takes its own set-up command in `init`. The modem port's fastest rate is 57600 bps; the Serial Driver has no
115200 on these Macs. A 56k line at 57600 is limited by the port, not the line, and the game needs a small fraction of
either.

The bridge's side:

- **WiFi modem** on the Mac (it dials `host:port` over the internet): run the bridge on a PC the WiFi modem can reach,
  with `--listen` on that address, and put that address in the dial command (`dial = ATDT192.168.1.20:47400`). The
  WiFi modem must pass every byte unchanged (no telnet translation: the link carries every byte value).
- **Phone line**: a modem on the bridge PC answers (`ATS0=1`), and the bridge runs on its serial port with
  `--serial COM3 --baud 57600 --rtscts`. One bridge answers calls at any rate: the Mac tells it its `CONNECT` rate
  when the link starts, and the bridge times its resends by it.

```
python -I bridge/eo_bridge.py --listen 0.0.0.0:47400 --server <game server host>:<port>
python -I bridge/eo_bridge.py --serial COM3 --baud 57600 --rtscts --server <game server host>:<port>
```

On the Mac: the modem in the **modem port** (on an iMac, its internal modem), AppleTalk **off** (Chooser: AppleTalk
Inactive; AppleTalk holds the same port), and nothing else using the port (close any fax or Remote Access software).

## 2. Null-modem cable to a PC

You need:

- a Mac 8-pin mini-DIN to DB-9 (or DB-25) serial cable, with a null-modem adapter, or a cable that is already
  null-modem;
- on the PC, a serial port or a USB-to-serial adapter;
- Python 3.10 or newer, and pyserial (`python -m pip install pyserial`) on the PC.

| setting | value |
| --- | --- |
| port | the Mac's **modem port** (the one with the phone icon). The printer port is not used. |
| speed | `baud`, `19200` by default; the bridge's `--baud` must match |
| format | 8 data bits, no parity, 1 stop bit (8N1) |
| flow control | **none**. The link carries every byte value, so XON/XOFF can't be used. |
| AppleTalk | **off** (Chooser: AppleTalk Inactive). AppleTalk holds the same port. |

On the PC:

```
python -I bridge/eo_bridge.py --serial COM3 --baud 19200 --server <game server host>:<port>
```

(On Linux the port is a name like `/dev/ttyUSB0`.) The bridge sizes the link's frames and resend timeout from
`--baud`. Start EO Verity on the Mac and play as on any other platform: the link comes up when the game connects.

## 3. TCP to the bridge

A Mac with Ethernet and MacTCP (System 7) or Open Transport (Mac OS 7.5 to 9) can reach the bridge over the network
instead. Set `line` to `tcp:` and the bridge PC's address and port, for example `tcp:192.168.1.20:47400`, and run the
bridge on that PC, listening on an address the Mac can reach (not `127.0.0.1`):

```
python -I bridge/eo_bridge.py --listen 0.0.0.0:47400 --server <game server host>:<port>
```

`--listen` takes one Mac at a time, and needs no restart between connections. It also takes a serial-to-TCP adapter
or a WiFi modem on the Mac's modem port, if it passes every byte unchanged (raw, no telnet translation: the link
carries every byte value, 0xFF included). A connection is let go when:

- it closes, or a read or a write on it fails (the operating system's TCP keepalive also finds a peer that vanished
  without closing);
- the Mac stops answering: after `--keepalive` seconds of silence (20 by default) the bridge sends the Mac an empty
  frame, which the Mac must acknowledge; a Mac that doesn't, through the link's resends, is taken for gone;
- a new connection comes in and the Mac on the old one no longer answers. The bridge probes it at once, and if no
  answer comes within about 3 s, the new connection takes the line. If the old Mac does answer, it keeps the line and
  the new connection is closed.

## 4. TCP straight to the server

On a Mac with MacTCP or Open Transport's MacTCP compatibility layer, set `line` in **Verity Settings** beside the application, then restart. Use the game server's native TCP port.

```ini
line = direct:game.example.org:8078
```

Replace the example with your own server. A dotted address such as `direct:203.0.113.5:8078` bypasses the resolver entirely. A name needs an IPv4 (A) answer, not just IPv6. Prefer a fully qualified name; use the ASCII form of international names.

For dial-up, connect in Config PPP or Remote Access before playing. The game doesn't check PPP status, prompt to dial or manage the call. Opening MacTCP can still trigger automatic dialing if enabled in the system software.

### System DNS

- **System 6:** Open MacTCP, select PPP, then **More**. Under **Domain Name Server Information**, set a reachable default resolver. Leave `MacTCP DNR` in the System Folder. Restart after changing MacTCP.
- **Mac OS 8 or 9:** In the TCP/IP control panel, use the DNS servers supplied by your connection or set **Name server addr.** explicitly. The MacTCP compatibility software must be installed.
- **Private DNS (including Pi-hole):** The resolver must accept ordinary DNS from the Mac's PPP or LAN address, and the dial-in network must route to it. Configure the resolver's address in the control panel, not as the game server. A blocked reply of `0.0.0.0` is not a usable address.

**Resolving server...** precedes the TCP connection. Only temporary lookup failures are retried, with backoff and a 120-second total limit. An unknown name or missing resolver fails without waiting out the limit. The 30-second TCP open deadline and direct-mode 30-second first-reply deadline start separately, after DNS. No game session is open during lookup.

## Slow lines (PPP at 2400 bps)

MacTCP or Open Transport over PPP on a slow modem works with `tcp:` (the bridge, see LINK.md, "Over TCP end to end")
and `direct:`. Over `direct:` the app's sends are asynchronous (the game never waits for the server's
acknowledgement), and MacTCP aborts the connection only after 120 s without an acknowledgement. Behind a download
that fills the colour build's 16 KB receive window, one comes after about 75 s at 2400 bps. The SE uses 4 KB.

An Etheos log entry saying `hanging up on idle client` just after INIT means the server did not receive the connection confirmation before `HangupDelay` (10 seconds by default). This is separate from DNS, ping replies and how long you take to type. The compact client sends the confirmation before loading the login or account creation form.

Low Resource Mode keeps the loading picture still and updates its text as each file type changes. After the server identifies missing files, the client waits 24 Mac ticks (about 400 ms) before requesting the first one. It checks the network between batches of interface graphics. A still picture does not mean the modem has disconnected. If the modem drops carrier, check Config PPP before retrying.

In either mode, the bottom-left box shows `Progress: 1234/34339 bytes` once a map or PUB download starts. The count updates about once a second as data arrives and shows the final count for one second. Each PUB part has its own total. Files already on disk don't show a download counter.

The game server has its own limit, which the client can't change. It pings every player and drops one that doesn't
answer in time: EO Verity pings every 20 s and drops a player who has answered neither of the last two. A ping goes
out behind whatever the server has already queued for that player. At 2400 bps (about 220 bytes a second), a map or
pub file larger than about 8 KB holds it back past that limit (the item file is 34 KB, about 2.5 minutes). On a slow
line, use a disk whose maps and pub files match the server's, so nothing has to be downloaded, or a server whose
ping allowance covers the line.

## The game server

The bridge connects to one game server, the one given in `--server`, and nothing else: it is not an open proxy. It
runs against an unchanged EO Verity server, on any port, the game's usual 8078 included.
