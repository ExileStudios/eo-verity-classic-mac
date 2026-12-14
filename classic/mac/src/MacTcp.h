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

#include <Types.h>

#include "link/eo_transport.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MacTcpConnection {
    short driver;        /* .IPP's reference number */
    unsigned long stream; /* the TCP stream, 0 when none */
    Ptr receive_buffer;  /* the driver's buffer for the stream (MacTCP's own; at least 4 KB) */
    void *open_block;    /* the asynchronous TCPActiveOpen's parameter block, while it runs */
    int is_open;         /* connected */
    /* Sending (asynchronous: MacTCP completes a TCPSend only once the peer has acknowledged it, which on a 2400 bps
     * line behind a download is many seconds, and a synchronous call holds the whole Mac that long): */
    void *send_block;      /* the TCPSend in flight, or NULL */
    Ptr sending;           /* its bytes (MacTCP reads them until it completes) */
    Ptr queued;            /* the bytes written since, sent when it completes */
    unsigned long queued_length;
    unsigned long queued_capacity;
    int send_failed;       /* a TCPSend ended in an error: the connection is gone */
} MacTcpConnection;

/* Starts a connection to address:port (address in network order, as 10.0.2.2 is 0x0A000202). Returns 0 when the
 * connection is on its way (mac_tcp_poll_open says when it is up) or the driver's error. */
short mac_tcp_open(MacTcpConnection *connection, unsigned long address, unsigned short port);

/* 1: connected; 0: still opening; < 0: the open failed (the driver's error). */
short mac_tcp_poll_open(MacTcpConnection *connection);

void mac_tcp_close(MacTcpConnection *connection);

/* An EoTransport over the open connection (neither blocks: write queues the bytes, and they go out in order as
 * MacTCP completes the sends before them). */
void mac_tcp_transport(MacTcpConnection *connection, EoTransport *transport);

/* "a.b.c.d" to an address in network order; 0 when it is not one. */
unsigned long mac_tcp_parse_address(const char *text);

#ifdef __cplusplus
}
#endif

#endif /* MAC_TCP_H */
