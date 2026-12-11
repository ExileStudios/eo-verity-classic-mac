/*
 * mac_serial.c - a serial port through the Serial Driver's Control and Status calls, and the ports the
 * Communications Resource Manager lists. See mac_serial.h.
 *
 * Control and Status codes, and the configuration word, are the Serial Driver's from Inside Macintosh II (Serial
 * Drivers): Control 8 resets the port with a configuration, 9 gives the driver a larger input buffer, 10 sets
 * handshaking; Status 2 reports how many bytes are waiting.
 */
#include "mac_serial.h"

#include <Devices.h>
#include <Memory.h>
#include <OSUtils.h>

#include <stddef.h>

#define SERIAL_RESET 8
#define SERIAL_SET_BUFFER 9
#define SERIAL_HANDSHAKE 10
#define SERIAL_BYTES_WAITING 2

/* The configuration word: the baud field, then data bits, parity and stop bits. */
#define CONFIG_DATA8 0x0C00
#define CONFIG_NO_PARITY 0x2000
#define CONFIG_STOP1 0x4000

#define INPUT_BUFFER_SIZE 4096L

static short baud_field(long baud)
{
    /* The driver's divisors for the rates the SCC's clock gives exactly. */
    if (baud >= 57600L)
        return 0;
    if (baud >= 19200L)
        return 4;
    if (baud >= 9600L)
        return 10;
    if (baud >= 4800L)
        return 22;
    if (baud >= 2400L)
        return 46;
    if (baud >= 1200L)
        return 94;
    return 380; /* 300 */
}

static OSErr open_driver(ConstStr255Param name, short *ref)
{
    IOParam pb;

    pb.ioCompletion = NULL;
    pb.ioNamePtr = (StringPtr)name;
    /* fsCurPerm: the SE ROM refuses .AOut opened with fsRdWrPerm (openErr, found under PCE); the Serial Driver
     * glue (OpenDriver) asks for the current permission too. */
    pb.ioPermssn = fsCurPerm;
    pb.ioMisc = NULL;
    pb.ioVRefNum = 0;
    if (PBOpenSync((ParmBlkPtr)&pb) != noErr)
        return pb.ioResult;
    *ref = pb.ioRefNum;
    return noErr;
}

static OSErr control(short ref, short code, const short *params, short count)
{
    CntrlParam pb;
    short i;

    pb.ioCompletion = NULL;
    pb.ioVRefNum = 0;
    pb.ioCRefNum = ref;
    pb.csCode = code;
    for (i = 0; i < 11; i++)
        pb.csParam[i] = i < count ? params[i] : 0;
    return PBControlSync((ParmBlkPtr)&pb);
}

/* A C string as a Pascal string (at most 63 characters). */
static void to_pascal(const char *text, unsigned char *out)
{
    unsigned char length = 0;

    while (text[length] != '\0' && length < 63) {
        out[length + 1] = (unsigned char)text[length];
        ++length;
    }
    out[0] = length;
}

/* A Pascal string in a handle as a C string of at most size - 1 characters ("" for no handle). */
static void from_handle(StringHandle text, char *out, size_t size)
{
    size_t length = 0;
    size_t i;

    if (text != NULL && *text != NULL) {
        length = (*text)[0];
        if (length > size - 1)
            length = size - 1;
        for (i = 0; i < length; i++)
            out[i] = (char)(*text)[i + 1];
    }
    out[length] = '\0';
}

int mac_serial_devices(MacSerialDevice *devices, int capacity)
{
    int count = 0;
#if defined(__powerpc__) || defined(__ppc__)
    /* InterfaceLib has the Communications Resource Manager; its queue holds one record per device, the serial ports
     * with a CRMSerialRecord each (Inside Macintosh: Communications Toolbox). */
    CRMRec request;
    CRMRecPtr found;

    InitCRM();
    request.qLink = NULL;
    request.qType = crmType;
    request.crmVersion = crmRecVersion;
    request.crmPrivate = 0;
    request.crmReserved = 0;
    request.crmDeviceType = crmSerialDevice;
    request.crmDeviceID = 0; /* the first device with an id above this */
    request.crmAttributes = 0;
    request.crmStatus = 0;
    request.crmRefCon = 0;
    while (count < capacity && (found = (CRMRecPtr)CRMSearch((QElemPtr)&request)) != NULL) {
        const CRMSerialRecord *serial = (const CRMSerialRecord *)found->crmAttributes;
        if (serial != NULL) {
            from_handle(serial->name, devices[count].name, sizeof devices[count].name);
            from_handle(serial->inputDriverName, devices[count].input, sizeof devices[count].input);
            from_handle(serial->outputDriverName, devices[count].output, sizeof devices[count].output);
            if (devices[count].input[0] != '\0' && devices[count].output[0] != '\0')
                ++count;
        }
        request.crmDeviceID = found->crmDeviceID;
    }
    if (count == 0) {
        /* Nothing found by search: the queue itself, walked (the same records, if CRMSearch is not what this
         * system answers). */
        QHdrPtr header = CRMGetHeader();
        CRMRecPtr record = header != NULL ? (CRMRecPtr)header->qHead : NULL;
        while (count < capacity && record != NULL) {
            const CRMSerialRecord *serial = (const CRMSerialRecord *)record->crmAttributes;
            if (record->crmDeviceType == crmSerialDevice && serial != NULL) {
                from_handle(serial->name, devices[count].name, sizeof devices[count].name);
                from_handle(serial->inputDriverName, devices[count].input, sizeof devices[count].input);
                from_handle(serial->outputDriverName, devices[count].output, sizeof devices[count].output);
                if (devices[count].input[0] != '\0' && devices[count].output[0] != '\0')
                    ++count;
            }
            record = (CRMRecPtr)record->qLink;
        }
    }
#else
    (void)devices;
    (void)capacity;
#endif
    return count;
}

short mac_serial_open(MacSerialPort *port, const char *input, const char *output, long baud, int hardware)
{
    short params[4];
    OSErr err;
    long address;
    unsigned char output_name[64];
    unsigned char input_name[64];

    port->is_open = 0;
    port->input_buffer = NULL;
    to_pascal(output, output_name);
    to_pascal(input, input_name);
    err = open_driver(output_name, &port->output_ref);
    if (err != noErr)
        return err;
    err = open_driver(input_name, &port->input_ref);
    if (err != noErr) {
        IOParam pb;
        pb.ioCompletion = NULL;
        pb.ioRefNum = port->output_ref;
        PBCloseSync((ParmBlkPtr)&pb);
        return err;
    }

    params[0] = (short)(baud_field(baud) | CONFIG_DATA8 | CONFIG_NO_PARITY | CONFIG_STOP1);
    control(port->output_ref, SERIAL_RESET, params, 1);
    control(port->input_ref, SERIAL_RESET, params, 1);

    /* Never XON/XOFF (the link's bytes may be any value). The record: fXOn, fCTS, xOn, xOff, errs, evts (bytes).
     * Hardware: fCTS, the output waits while the modem holds CTS down. The input needs no flow control: the link has
     * one frame in flight each way, far less than the input buffer. DTR stays up (a modem set to &D2 hangs up when
     * DTR drops). */
    params[0] = params[1] = params[2] = params[3] = 0;
    if (hardware)
        params[0] = 0x0001; /* fXOn 0, fCTS 1 */
    control(port->output_ref, SERIAL_HANDSHAKE, params, 4);
    control(port->input_ref, SERIAL_HANDSHAKE, params, 4);

    port->input_buffer = NewPtr(INPUT_BUFFER_SIZE);
    if (port->input_buffer != NULL) {
        port->input_buffer_size = INPUT_BUFFER_SIZE;
        address = (long)port->input_buffer;
        params[0] = (short)(address >> 16);
        params[1] = (short)(address & 0xFFFF);
        params[2] = (short)INPUT_BUFFER_SIZE;
        control(port->input_ref, SERIAL_SET_BUFFER, params, 3);
    }
    port->is_open = 1;
    return noErr;
}

void mac_serial_close(MacSerialPort *port)
{
    IOParam pb;
    short params[3];

    if (!port->is_open)
        return;
    /* Give the driver back its own buffer before ours goes away. */
    params[0] = params[1] = params[2] = 0;
    control(port->input_ref, SERIAL_SET_BUFFER, params, 3);
    pb.ioCompletion = NULL;
    pb.ioRefNum = port->input_ref;
    PBKillIOSync((ParmBlkPtr)&pb);
    PBCloseSync((ParmBlkPtr)&pb);
    pb.ioRefNum = port->output_ref;
    PBKillIOSync((ParmBlkPtr)&pb);
    PBCloseSync((ParmBlkPtr)&pb);
    if (port->input_buffer != NULL)
        DisposePtr(port->input_buffer);
    port->is_open = 0;
}

static long serial_write(void *context, const unsigned char *data, size_t length)
{
    MacSerialPort *port = (MacSerialPort *)context;
    IOParam pb;

    /* A synchronous write returns once the driver has sent the bytes: at most one link frame, a third of a second
     * at 2400 bps. An asynchronous write with a completion routine is the next step for smooth animation. */
    pb.ioCompletion = NULL;
    pb.ioRefNum = port->output_ref;
    pb.ioBuffer = (Ptr)data;
    pb.ioReqCount = (long)length;
    pb.ioPosMode = fsAtMark;
    pb.ioPosOffset = 0;
    if (PBWriteSync((ParmBlkPtr)&pb) != noErr)
        return -1;
    return pb.ioActCount;
}

static long serial_read(void *context, unsigned char *data, size_t capacity)
{
    MacSerialPort *port = (MacSerialPort *)context;
    CntrlParam status;
    IOParam pb;
    long waiting;

    status.ioCompletion = NULL;
    status.ioVRefNum = 0;
    status.ioCRefNum = port->input_ref;
    status.csCode = SERIAL_BYTES_WAITING;
    if (PBStatusSync((ParmBlkPtr)&status) != noErr)
        return -1;
    waiting = ((long)(unsigned short)status.csParam[0] << 16) | (unsigned short)status.csParam[1];
    if (waiting <= 0)
        return 0;
    if (waiting > (long)capacity)
        waiting = (long)capacity;
    pb.ioCompletion = NULL;
    pb.ioRefNum = port->input_ref;
    pb.ioBuffer = (Ptr)data;
    pb.ioReqCount = waiting;
    pb.ioPosMode = fsAtMark;
    pb.ioPosOffset = 0;
    if (PBReadSync((ParmBlkPtr)&pb) != noErr)
        return -1;
    return pb.ioActCount;
}

static unsigned long serial_ticks(void *context)
{
    (void)context;
    return (unsigned long)TickCount();
}

void mac_serial_transport(MacSerialPort *port, EoTransport *transport)
{
    transport->context = port;
    transport->write = serial_write;
    transport->read = serial_read;
    transport->ticks = serial_ticks;
}
