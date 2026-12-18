/*
 * MacTcp.h - a TCP connection through the MacTCP driver (.IPP), as an EoTransport: the classic client's other line to
 * the bridge, beside the modem port (link/mac_serial.h). The bridge's --listen takes the link protocol over TCP
 * as it does over the serial cable, so everything above the bytes is the same.
 *
 * The driver interface is the MacTCP Programmer's Guide's (Control calls on .IPP); Mac OS 7.5 to 9 provide it
 * through Open Transport's MacTCP compatibility, the System 7 Macs through MacTCP itself. Its calls go through the
 * Device Manager, so no glue library is needed, on the 68000 or on PowerPC.
 */
#ifndef MAC_TCP_H
#define MAC_TCP_H

#include "link/eo_transport.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MacTcpState MacTcpState;
typedef struct MacTcpConnection {
    MacTcpState *state;
} MacTcpConnection;

enum { kMacTcpOpenSeconds = 30 };

/* Starts a connection to address:port (address in network order, as 10.0.2.2 is 0x0A000202). Returns 0 when the
 * connection is on its way (mac_tcp_poll_open says when it is up) or the driver's error. */
short mac_tcp_open(MacTcpConnection *connection, unsigned long address, unsigned short port);

/* 1: connected; 0: still opening; < 0: the open failed (the driver's error). */
short mac_tcp_poll_open(MacTcpConnection *connection);

void mac_tcp_close(MacTcpConnection *connection, int flush_writes);

/* Reap a closed stream when MacTCP no longer owns any of its memory. */
void mac_tcp_service(void);
/* Advance a read during drawing without dispatching game events or consuming its bytes. */
void mac_tcp_prefetch(void);
short mac_tcp_shutdown(void);

/* An EoTransport over the open connection (read never blocks; write copies into a bounded send queue). */
void mac_tcp_transport(MacTcpConnection *connection, EoTransport *transport);

/* "a.b.c.d" to an address in network order; 0 when it is not one. */
unsigned long mac_tcp_parse_address(const char *text);

#ifdef __cplusplus
}
#endif

#endif /* MAC_TCP_H */
