/*
 * MacTcp.c - a TCP connection through the MacTCP driver (MacTcp.h).
 *
 * The parameter blocks are written out from the MacTCP Programmer's Guide (the interfaces' MacTCP.h is not in
 * Retro68's), in the 68000's two-byte alignment as the driver reads them on every Mac.
 */
#include "MacTcp.h"

#include <Devices.h>
#include <Memory.h>
#include <OSUtils.h>
#include <Events.h>

#include <string.h>

/* The driver's Control codes. */
enum {
    kTcpCreate = 30,
    kTcpActiveOpen = 32,
    kTcpSend = 34,
    kTcpReceive = 37,
    kTcpAbort = 39,
    kTcpStatus = 40,
    kTcpRelease = 42
};

/* MacTCP's "a call still running" ioResult, and its stream states (TCPStatus's connectionState). */
enum { kInProgress = 1 };
enum { kStateEstablished = 8 };

/* The receive buffer MacTCP keeps for the stream: its guide's minimum is 4 KB; a map's worth of packets fits in 16. */
enum { kReceiveBufferSize = 16384 };

/* How long data the Mac sent may wait for the peer's acknowledgement before MacTCP aborts the connection (the ULP
 * timeout), in seconds. The acknowledgement comes back behind whatever the server has already sent and the line
 * has not yet carried: up to the receive window, 16 KB, which at 2400 bps (about 220 bytes a second over PPP) is
 * about 75 s. With 30 s, a Mac on a 2400 bps PPP line lost the connection whenever the server sent it more than
 * about 6 KB at once. */
enum { kUlpTimeoutSeconds = 120 };
/* The open's own time limit: the server answers a connection at once. */
enum { kOpenTimeoutSeconds = 30 };
/* The most bytes one TCPSend carries (its WDS entry's length is 16 bits). */
enum { kLargestSend = 16384 };

#pragma pack(push, 2)

typedef struct WdsEntry {
    unsigned short length;
    Ptr ptr;
} WdsEntry;

typedef struct TcpCreateParams {
    Ptr receive_buffer;
    unsigned long receive_buffer_length;
    void *notify_proc;
    Ptr user_data;
} TcpCreateParams;

typedef struct TcpOpenParams {
    SInt8 ulp_timeout_value;
    SInt8 ulp_timeout_action;
    SInt8 validity_flags;
    SInt8 command_timeout_value;
    unsigned long remote_host;
    unsigned short remote_port;
    unsigned long local_host;
    unsigned short local_port;
    SInt8 tos_flags;
    SInt8 precedence;
    Boolean dont_fragment;
    SInt8 time_to_live;
    SInt8 security;
    SInt8 option_count;
    SInt8 options[40];
    Ptr user_data;
} TcpOpenParams;

typedef struct TcpSendParams {
    SInt8 ulp_timeout_value;
    SInt8 ulp_timeout_action;
    SInt8 validity_flags;
    Boolean push_flag;
    Boolean urgent_flag;
    SInt8 filler;
    Ptr wds;
    unsigned long send_free;
    unsigned short send_length;
    Ptr user_data;
} TcpSendParams;

typedef struct TcpReceiveParams {
    SInt8 command_timeout_value;
    SInt8 filler;
    Boolean mark_flag;
    Boolean urgent_flag;
    Ptr receive_buffer;
    unsigned short receive_buffer_length;
    Ptr rds;
    unsigned short rds_length;
    unsigned short second_time_stamp;
    Ptr user_data;
} TcpReceiveParams;

typedef struct TcpStatusParams {
    SInt8 ulp_timeout_value;
    SInt8 ulp_timeout_action;
    long unused;
    unsigned long remote_host;
    unsigned short remote_port;
    unsigned long local_host;
    unsigned short local_port;
    SInt8 tos_flags;
    SInt8 precedence;
    SInt8 connection_state;
    SInt8 filler;
    unsigned short send_window;
    unsigned short receive_window;
    unsigned short unacknowledged;
    unsigned short unread;
    Ptr security_level;
    unsigned long send_unacknowledged;
    unsigned long send_next;
    unsigned long congestion_window;
    unsigned long receive_next;
    unsigned long srtt;
    unsigned long last_rtt;
    unsigned long send_max_segment;
    Ptr connection_statistics;
    Ptr user_data;
} TcpStatusParams;

typedef struct TcpParamBlock {
    SInt8 fill12[12];
    void *io_completion;
    volatile short io_result;
    Ptr io_name;
    short io_vrefnum;
    short io_crefnum;
    short cs_code;
    unsigned long stream;
    union {
        TcpCreateParams create;
        TcpOpenParams open;
        TcpSendParams send;
        TcpReceiveParams receive;
        TcpStatusParams status;
    } params;
} TcpParamBlock;

/* An asynchronous TCPSend: its parameter block and the WDS it points to, which MacTCP reads until it completes. */
typedef struct SendBlock {
    TcpParamBlock pb;
    WdsEntry wds[2];
} SendBlock;

#pragma pack(pop)

static void prepare(TcpParamBlock *pb, const MacTcpConnection *connection, short code)
{
    memset(pb, 0, sizeof *pb);
    pb->io_crefnum = connection->driver;
    pb->cs_code = code;
    pb->stream = connection->stream;
}

static OSErr control(TcpParamBlock *pb)
{
    return PBControlSync((ParmBlkPtr)pb);
}

short mac_tcp_open(MacTcpConnection *connection, unsigned long address, unsigned short port)
{
    TcpParamBlock pb;
    TcpParamBlock *open;
    OSErr error;

    memset(connection, 0, sizeof *connection);
    error = OpenDriver("\p.IPP", &connection->driver);
    if (error != noErr)
        return error;
    connection->receive_buffer = NewPtr(kReceiveBufferSize);
    if (connection->receive_buffer == NULL)
        return memFullErr;
    prepare(&pb, connection, kTcpCreate);
    pb.params.create.receive_buffer = connection->receive_buffer;
    pb.params.create.receive_buffer_length = kReceiveBufferSize;
    error = control(&pb);
    if (error != noErr) {
        DisposePtr(connection->receive_buffer);
        connection->receive_buffer = NULL;
        return error;
    }
    connection->stream = pb.stream;
    /* The open runs asynchronously, so the game keeps drawing while it connects. */
    open = (TcpParamBlock *)NewPtrClear(sizeof *open);
    if (open == NULL) {
        mac_tcp_close(connection);
        return memFullErr;
    }
    prepare(open, connection, kTcpActiveOpen);
    open->params.open.remote_host = address;
    open->params.open.remote_port = port;
    open->params.open.ulp_timeout_value = kUlpTimeoutSeconds; /* the connection's, for every send after */
    open->params.open.command_timeout_value = kOpenTimeoutSeconds;
    open->params.open.validity_flags = (SInt8)0xC0; /* the timeout value and action given */
    open->params.open.ulp_timeout_action = 1;       /* abort when it runs out */
    connection->open_block = open;
    error = PBControlAsync((ParmBlkPtr)open);
    if (error != noErr) {
        mac_tcp_close(connection);
        return error;
    }
    return noErr;
}

short mac_tcp_poll_open(MacTcpConnection *connection)
{
    TcpParamBlock *open = (TcpParamBlock *)connection->open_block;
    short result;

    if (connection->is_open)
        return 1;
    if (open == NULL)
        return -1;
    result = open->io_result;
    if (result == kInProgress)
        return 0;
    DisposePtr((Ptr)open);
    connection->open_block = NULL;
    if (result != noErr)
        return result < 0 ? result : -1;
    connection->is_open = 1;
    return 1;
}

void mac_tcp_close(MacTcpConnection *connection)
{
    TcpParamBlock pb;

    if (connection->stream != 0) {
        /* Abort, not Close: the link has said its goodbye in its own protocol, and Close would wait for the peer. */
        prepare(&pb, connection, kTcpAbort);
        control(&pb);
        if (connection->open_block != NULL) {
            /* The abort ends the open too; its block is the driver's until then. */
            while (((TcpParamBlock *)connection->open_block)->io_result == kInProgress) {
            }
            DisposePtr((Ptr)connection->open_block);
            connection->open_block = NULL;
        }
        if (connection->send_block != NULL) {
            /* And the send in flight: its block and bytes are the driver's until it completes. */
            while (((SendBlock *)connection->send_block)->pb.io_result == kInProgress) {
            }
            DisposePtr((Ptr)connection->send_block);
            connection->send_block = NULL;
        }
        prepare(&pb, connection, kTcpRelease);
        control(&pb);
        connection->stream = 0;
    }
    if (connection->receive_buffer != NULL) {
        DisposePtr(connection->receive_buffer);
        connection->receive_buffer = NULL;
    }
    if (connection->sending != NULL) {
        DisposePtr(connection->sending);
        connection->sending = NULL;
    }
    if (connection->queued != NULL) {
        DisposePtr(connection->queued);
        connection->queued = NULL;
    }
    connection->queued_length = 0;
    connection->queued_capacity = 0;
    connection->send_failed = 0;
    connection->is_open = 0;
}

/* Ends the send in flight once MacTCP has completed it, then starts the next with the bytes queued meanwhile (at most
 * kLargestSend of them). Returns 0, or -1 when a send failed (the connection is gone). */
static int pump_sends(MacTcpConnection *connection)
{
    SendBlock *block = (SendBlock *)connection->send_block;
    unsigned long length;

    if (connection->send_failed)
        return -1;
    if (block != NULL && block->pb.io_result == kInProgress)
        return 0;
    if (block != NULL && block->pb.io_result != noErr) {
        connection->send_failed = 1;
        return -1;
    }
    if (connection->queued_length == 0)
        return 0;
    /* No room for a block or a buffer now: the bytes stay queued, and the next call tries again. */
    if (block == NULL) {
        block = (SendBlock *)NewPtrClear(sizeof *block);
        if (block == NULL)
            return 0;
        connection->send_block = block;
    }
    if (connection->sending == NULL) {
        connection->sending = NewPtr(kLargestSend);
        if (connection->sending == NULL)
            return 0;
    }
    length = connection->queued_length < kLargestSend ? connection->queued_length : kLargestSend;
    memcpy(connection->sending, connection->queued, length);
    connection->queued_length -= length;
    if (connection->queued_length > 0)
        memmove(connection->queued, connection->queued + length, connection->queued_length);
    block->wds[0].length = (unsigned short)length;
    block->wds[0].ptr = connection->sending;
    block->wds[1].length = 0;
    block->wds[1].ptr = NULL;
    prepare(&block->pb, connection, kTcpSend);
    block->pb.params.send.wds = (Ptr)block->wds;
    block->pb.params.send.push_flag = true;
    block->pb.params.send.ulp_timeout_value = kUlpTimeoutSeconds;
    block->pb.params.send.ulp_timeout_action = 1; /* abort */
    block->pb.params.send.validity_flags = (SInt8)0xC0;
    if (PBControlAsync((ParmBlkPtr)&block->pb) != noErr) {
        connection->send_failed = 1;
        return -1;
    }
    return 0;
}

/* Queues the bytes and returns: they go out in order, each TCPSend once the one before it has completed. A
 * synchronous TCPSend returns only when the peer has acknowledged the bytes; on a 2400 bps line behind a download
 * that held the game (and, on a Mac without preemptive tasks, the whole Mac) for many seconds at each packet. */
static long tcp_write(void *context, const unsigned char *data, size_t length)
{
    MacTcpConnection *connection = (MacTcpConnection *)context;

    if (!connection->is_open || pump_sends(connection) < 0)
        return -1;
    if (connection->queued_length + length > connection->queued_capacity) {
        unsigned long capacity = connection->queued_capacity ? connection->queued_capacity : 4096;
        Ptr grown;
        while (capacity < connection->queued_length + length)
            capacity *= 2;
        grown = NewPtr((Size)capacity);
        if (grown == NULL)
            return -1;
        if (connection->queued != NULL) {
            memcpy(grown, connection->queued, connection->queued_length);
            DisposePtr(connection->queued);
        }
        connection->queued = grown;
        connection->queued_capacity = capacity;
    }
    memcpy(connection->queued + connection->queued_length, data, length);
    connection->queued_length += length;
    if (pump_sends(connection) < 0)
        return -1;
    return (long)length;
}

static long tcp_read(void *context, unsigned char *data, size_t capacity)
{
    MacTcpConnection *connection = (MacTcpConnection *)context;
    TcpParamBlock pb;
    unsigned short waiting;

    if (!connection->is_open || pump_sends(connection) < 0)
        return -1;
    prepare(&pb, connection, kTcpStatus);
    if (control(&pb) != noErr)
        return -1;
    waiting = pb.params.status.unread;
    if (waiting == 0)
        return pb.params.status.connection_state == kStateEstablished ? 0 : -1;
    if (waiting > capacity)
        waiting = (unsigned short)capacity;
    prepare(&pb, connection, kTcpReceive);
    pb.params.receive.receive_buffer = (Ptr)data;
    pb.params.receive.receive_buffer_length = waiting;
    pb.params.receive.command_timeout_value = 1;
    if (control(&pb) != noErr)
        return -1;
    return pb.params.receive.receive_buffer_length;
}

static unsigned long tcp_ticks(void *context)
{
    (void)context;
    return (unsigned long)TickCount();
}

void mac_tcp_transport(MacTcpConnection *connection, EoTransport *transport)
{
    transport->context = connection;
    transport->write = tcp_write;
    transport->read = tcp_read;
    transport->ticks = tcp_ticks;
}

unsigned long mac_tcp_parse_address(const char *text)
{
    unsigned long address = 0;
    int part;

    for (part = 0; part < 4; ++part) {
        unsigned long value = 0;
        int digits = 0;
        while (*text >= '0' && *text <= '9' && digits < 3) {
            value = value * 10 + (unsigned long)(*text++ - '0');
            ++digits;
        }
        if (digits == 0 || value > 255)
            return 0;
        address = (address << 8) | value;
        if (part < 3 && *text++ != '.')
            return 0;
    }
    return *text == '\0' ? address : 0;
}
