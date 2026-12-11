/*
 * mac_serial.h - a Mac serial port through the classic Serial Driver, as an EoTransport.
 *
 * System 6 has no serial API above the Device Manager, so this opens a driver pair (.AIn and .AOut, the modem port)
 * and talks to it with Control and Status calls: the same calls the Serial Driver glue (SerReset, SerSetBuf,
 * SerGetBuf) makes, written out so the app needs no glue library. It works on every 68000 Mac and on a PowerPC Mac
 * running Mac OS 8 or 9, where the Communications Resource Manager lists the ports and their drivers' names (an
 * iMac's internal modem among them).
 */
#ifndef MAC_SERIAL_H
#define MAC_SERIAL_H

#include <Types.h>

#include "eo_transport.h"

typedef struct MacSerialPort {
    short input_ref;
    short output_ref;
    Ptr input_buffer; /* a larger receive buffer than the driver's 64 bytes, so a slow frame draw loses nothing */
    long input_buffer_size;
    int is_open;
} MacSerialPort;

/* A serial port as the Communications Resource Manager lists it: its name ("Modem Port", "Internal Modem") and its
 * drivers' names (".AIn", ".AOut"), as C strings. */
typedef struct MacSerialDevice {
    char name[64];
    char input[32];
    char output[32];
} MacSerialDevice;

/* The serial ports the Communications Resource Manager lists, up to capacity: how many. 0 where it lists none or the
 * build cannot reach it (the 68000 build: its calls need the Communications Toolbox's glue). */
int mac_serial_devices(MacSerialDevice *devices, int capacity);

/* Opens the serial port whose drivers are input and output (".AIn" and ".AOut": the modem port) at baud with 8 data
 * bits, no parity, 1 stop bit; with hardware, hardware handshaking (the Mac sends only while the modem holds CTS
 * up), else none. Returns 0 on success or the Device Manager's error. */
short mac_serial_open(MacSerialPort *port, const char *input, const char *output, long baud, int hardware);

void mac_serial_close(MacSerialPort *port);

/* An EoTransport over the open port (read and write never block; ticks is TickCount). */
void mac_serial_transport(MacSerialPort *port, EoTransport *transport);

#endif /* MAC_SERIAL_H */
