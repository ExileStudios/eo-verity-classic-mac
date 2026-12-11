/*
 * eo_transport.h - a line to the bridge as LinkTransport.cpp uses it: the modem port (mac_serial.h) or a TCP connection
 * through MacTCP (../MacTcp.h).
 */
#ifndef EO_TRANSPORT_H
#define EO_TRANSPORT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Moves bytes to and from the bridge. read and write never block: they move what they can now. */
typedef struct EoTransport {
    void *context;
    long (*write)(void *context, const unsigned char *data, size_t length); /* bytes written, or -1 on error */
    long (*read)(void *context, unsigned char *data, size_t capacity);      /* bytes read (0: none), -1 on error */
    unsigned long (*ticks)(void *context);                                  /* a 60 Hz clock, as TickCount */
} EoTransport;

#ifdef __cplusplus
}
#endif

#endif /* EO_TRANSPORT_H */
