/*
 * MacTcp.c - a TCP connection through the MacTCP driver (MacTcp.h).
 *
 * The parameter blocks are written out from the MacTCP Programmer's Guide (the interfaces' MacTCP.h is not in
 * Retro68's), in the 68000's two-byte alignment as the driver reads them on every Mac.
 */
#include "MacTcp.h"

#ifndef VERITY_MACTCP_TEST
#include <Devices.h>
#include <Memory.h>
#include <OSUtils.h>
#include <Events.h>
#include <Windows.h>
#endif

#include <string.h>

/* The driver's Control codes. */
enum {
    kTcpCreate = 30,
    kTcpActiveOpen = 32,
    kTcpSend = 34,
    kTcpReceive = 37,
    kTcpStatus = 40,
    kTcpRelease = 42
};

enum { kInProgress = 1, kStateEstablished = 8, kInvalidStream = -23010, kCommandTimeout = -23016 };
#if defined(VERITY_MONO_SURFACES)
enum { kReceiveBufferSize = 4096 }; /* At PPP speeds, a 4 KiB window is ample. */
#else
enum { kReceiveBufferSize = 16384 };
#endif
enum { kReadSize = 512, kSendSize = 4096 };
/* A PPP download can hold a send's ACK well past the connection establishment deadline. */
enum { kUlpTimeoutSeconds = 120 };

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

#pragma pack(pop)

#ifndef VERITY_MACTCP_TEST
_Static_assert(offsetof(TcpParamBlock, io_result) == 16 && offsetof(TcpParamBlock, cs_code) == 26 &&
                   offsetof(TcpParamBlock, stream) == 28 && offsetof(TcpParamBlock, params) == 32,
               "MacTCP parameter block layout");
#endif

struct MacTcpState {
    short driver;
    unsigned long stream;
    unsigned long open_address;
    unsigned short open_port;
    unsigned long open_started;
    unsigned long empty_at;
    unsigned long release_at;
    unsigned long retired_at;
    int is_open;
    int read_pending;
    int release_issued;
    int flush_writes;
    short error;
    unsigned short send_begin;
    unsigned short send_count;
    unsigned short send_pending;
    unsigned short read_offset;
    unsigned short read_count;
    TcpParamBlock lifecycle;
    TcpParamBlock release;
    TcpParamBlock read;
    TcpParamBlock send;
    WdsEntry wds[3];
    unsigned char receive_buffer[kReceiveBufferSize];
    unsigned char read_buffer[kReadSize];
    unsigned char send_buffer[kSendSize];
};

/* The classic client uses one TCP stream. Keep a retired stream until MacTCP has returned every pending call. */
static MacTcpState *retired;
static MacTcpConnection *active;
static void pump_send(MacTcpState *state);

static void prepare(TcpParamBlock *pb, const MacTcpState *state, short code)
{
    memset(pb, 0, sizeof *pb);
    pb->io_crefnum = state->driver;
    pb->cs_code = code;
    pb->stream = state->stream;
}

static void start(TcpParamBlock *pb)
{
    const OSErr error = PBControlAsync((ParmBlkPtr)pb);
    if (error < 0 && pb->io_result == noErr)
        pb->io_result = error;
}

void mac_tcp_service(void)
{
    MacTcpState *state = retired;
    if (state == NULL)
        return;
    if (state->flush_writes && TickCount() - state->retired_at < 30) {
        pump_send(state);
        if (state->send_count != 0 && state->error == noErr)
            return;
    }
    state->flush_writes = 0;
    if (state->lifecycle.cs_code == kTcpCreate) {
        if (state->lifecycle.io_result == kInProgress)
            return;
        if (state->lifecycle.io_result == noErr)
            state->stream = state->lifecycle.stream;
    }
    if (state->stream != 0) {
        if (!state->release_issued ||
            (state->release.io_result < 0 && state->release.io_result != kInvalidStream &&
             TickCount() - state->release_at >= 60)) {
            state->release_issued = 1;
            state->release_at = TickCount();
            prepare(&state->release, state, kTcpRelease);
            start(&state->release);
        }
        if ((state->release.io_result != noErr && state->release.io_result != kInvalidStream) ||
            state->lifecycle.io_result == kInProgress ||
            state->read.io_result == kInProgress || state->send.io_result == kInProgress)
            return;
    }
    DisposePtr((Ptr)state);
    retired = NULL;
}

short mac_tcp_shutdown(void)
{
    const unsigned long begin = TickCount();
    if (active != NULL)
        mac_tcp_close(active, 0);
    while (retired != NULL) {
        mac_tcp_service();
        if (retired == NULL)
            break;
        if (TickCount() - begin >= 30)
            return retired->release.io_result < 0 ? retired->release.io_result : kCommandTimeout;
        SystemTask();
    }
    return noErr;
}

short mac_tcp_open(MacTcpConnection *connection, unsigned long address, unsigned short port)
{
    const unsigned char ipp[] = {4, '.', 'I', 'P', 'P'};
    MacTcpState *state;
    short driver;
    OSErr error;
    mac_tcp_service();
    if (retired != NULL || active != NULL)
        return fBsyErr;
    error = OpenDriver(ipp, &driver);
    if (error != noErr)
        return error;
    /* No callbacks into the app. If the driver stalls during quit, it can still own this nonrelocatable block. */
    state = (MacTcpState *)NewPtrSysClear(sizeof *state);
    if (state == NULL)
        return memFullErr;
    connection->state = state;
    active = connection;
    state->driver = driver;
    state->open_started = TickCount();
    state->open_address = address;
    state->open_port = port;
    prepare(&state->lifecycle, state, kTcpCreate);
    state->lifecycle.params.create.receive_buffer = (Ptr)state->receive_buffer;
    state->lifecycle.params.create.receive_buffer_length = kReceiveBufferSize;
    start(&state->lifecycle);
    return noErr;
}

short mac_tcp_poll_open(MacTcpConnection *connection)
{
    MacTcpState *state = connection->state;
    TcpParamBlock *pb;
    short result;
    if (state == NULL)
        return -1;
    if (state->is_open)
        return 1;
    pb = &state->lifecycle;
    result = pb->io_result;
    if (result == kInProgress)
        return TickCount() - state->open_started >= kMacTcpOpenSeconds * 60UL ? kCommandTimeout : 0;
    if (result != noErr)
        return result < 0 ? result : -1;
    if (pb->cs_code == kTcpCreate) {
        state->stream = pb->stream;
        if (!state->stream)
            return -1;
        prepare(pb, state, kTcpActiveOpen);
        pb->params.open.remote_host = state->open_address;
        pb->params.open.remote_port = state->open_port;
        pb->params.open.command_timeout_value = kMacTcpOpenSeconds;
        pb->params.open.ulp_timeout_value = kUlpTimeoutSeconds;
        pb->params.open.validity_flags = (SInt8)0xC0; /* the timeout value and action given */
        pb->params.open.ulp_timeout_action = 1; /* abort when it runs out */
        start(pb);
        return 0;
    }
    state->is_open = 1;
    state->empty_at = TickCount() - 1;
    return 1;
}

void mac_tcp_close(MacTcpConnection *connection, int flush_writes)
{
    if (connection->state != NULL) {
        /* Release aborts outstanding I/O. The blocks stay fixed until release AND their own calls complete. */
        retired = connection->state;
        retired->flush_writes = flush_writes && retired->is_open;
        retired->retired_at = TickCount();
        connection->state = NULL;
        active = NULL;
        mac_tcp_service();
    }
}

static unsigned short contiguous(unsigned short offset, unsigned short count)
{
    return count < kSendSize - offset ? count : kSendSize - offset;
}

static void pump_send(MacTcpState *state)
{
    TcpParamBlock *pb = &state->send;
    unsigned short first;
    if (state->send_pending != 0) {
        if (pb->io_result == kInProgress)
            return;
        if (pb->io_result != noErr) {
            state->error = pb->io_result;
            return;
        }
        state->send_begin = (state->send_begin + state->send_pending) % kSendSize;
        state->send_count -= state->send_pending;
        state->send_pending = 0;
    }
    if (state->send_count == 0)
        return;
    first = contiguous(state->send_begin, state->send_count);
    state->wds[0].length = first;
    state->wds[0].ptr = (Ptr)(state->send_buffer + state->send_begin);
    state->wds[1].length = state->send_count - first;
    state->wds[1].ptr = (Ptr)state->send_buffer;
    state->wds[2].length = 0;
    state->wds[2].ptr = NULL;
    prepare(pb, state, kTcpSend);
    pb->params.send.wds = (Ptr)state->wds;
    pb->params.send.push_flag = true;
    pb->params.send.ulp_timeout_value = kUlpTimeoutSeconds;
    pb->params.send.ulp_timeout_action = 1;
    pb->params.send.validity_flags = (SInt8)0xC0;
    state->send_pending = state->send_count;
    start(pb);
}

static long tcp_write(void *context, const unsigned char *data, size_t length)
{
    MacTcpState *state = ((MacTcpConnection *)context)->state;
    unsigned short end, first;
    if (state == NULL || !state->is_open || state->error != noErr)
        return -1;
    pump_send(state);
    if (state->error != noErr || length > (size_t)(kSendSize - state->send_count))
        return -1;
    end = (state->send_begin + state->send_count) % kSendSize;
    first = contiguous(end, (unsigned short)length);
    memcpy(state->send_buffer + end, data, first);
    if (length > first)
        memcpy(state->send_buffer, data + first, length - first);
    state->send_count += (unsigned short)length;
    pump_send(state);
    return (long)length;
}

static long tcp_read(void *context, unsigned char *data, size_t capacity)
{
    MacTcpState* state = ((MacTcpConnection*)context)->state;
    TcpParamBlock* pb;
    unsigned short waiting;
    if (state == NULL || !state->is_open || state->error != noErr)
        return -1;
    pump_send(state);
    if (state->error != noErr)
        return -1;
    pb = &state->read;
    if (state->read_count == 0) {
        if (!state->read_pending) {
            if (TickCount() == state->empty_at)
                return 0;
            prepare(pb, state, kTcpStatus);
            start(pb);
            state->read_pending = 1;
        }
        if (pb->io_result == kInProgress)
            return 0;
        if (pb->cs_code == kTcpStatus) {
            if (pb->io_result != noErr)
                return -1;
            waiting = pb->params.status.unread;
            if (waiting == 0) {
                state->read_pending = 0;
                state->empty_at = TickCount();
                return pb->params.status.connection_state == kStateEstablished ? 0 : -1;
            }
            prepare(pb, state, kTcpReceive);
            pb->params.receive.receive_buffer = (Ptr)state->read_buffer;
            pb->params.receive.receive_buffer_length = waiting > kReadSize ? kReadSize : waiting;
            pb->params.receive.command_timeout_value = 1;
            start(pb);
        }
        if (pb->io_result == kInProgress)
            return 0;
        state->read_pending = 0;
        if (pb->io_result == kCommandTimeout) {
            state->empty_at = TickCount();
            return 0;
        }
        if (pb->io_result != noErr || pb->params.receive.receive_buffer_length > kReadSize)
            return -1;
        state->read_offset = 0;
        state->read_count = pb->params.receive.receive_buffer_length;
    }
    if (capacity == 0)
        return 0;
    waiting = state->read_count;
    if (capacity < waiting)
        waiting = (unsigned short)capacity;
    memcpy(data, state->read_buffer + state->read_offset, waiting);
    state->read_offset += waiting;
    state->read_count -= waiting;
    return waiting;
}

void mac_tcp_prefetch(void)
{
    if (active && active->state->is_open && tcp_read(active, NULL, 0) < 0)
        active->state->error = -1;
}

static unsigned long tcp_ticks(void* context)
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
