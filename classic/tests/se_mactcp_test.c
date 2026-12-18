// cc -std=c11 -Wall -Wextra -Werror -Iclassic classic/tests/se_mactcp_test.c -o se_mactcp_test
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef char *Ptr;
typedef int8_t SInt8;
typedef uint8_t Boolean;
typedef short OSErr;
typedef void *ParmBlkPtr;
enum { noErr = 0, fBsyErr = -47, memFullErr = -108 };

static OSErr OpenDriver(const unsigned char *name, short *driver);
static OSErr PBControlAsync(ParmBlkPtr block);
static Ptr NewPtrSysClear(size_t size);
static void DisposePtr(Ptr p);
static unsigned long TickCount(void);
static void SystemTask(void);

#define VERITY_MACTCP_TEST
#include "../mac/src/MacTcp.c"

static unsigned long ticks;
static int allocations;
static int release_calls;
static TcpParamBlock *pending[43];

static OSErr OpenDriver(const unsigned char *name, short *driver)
{
    assert(memcmp(name, "\004.IPP", 5) == 0);
    *driver = -9;
    return noErr;
}

static OSErr PBControlAsync(ParmBlkPtr block)
{
    TcpParamBlock *pb = block;
    assert(pb->io_crefnum == -9 && pb->cs_code > 0 && pb->cs_code <= kTcpRelease);
    assert(pending[pb->cs_code] == NULL);
    pb->io_result = kInProgress;
    pending[pb->cs_code] = pb;
    release_calls += pb->cs_code == kTcpRelease;
    return noErr;
}

static Ptr NewPtrSysClear(size_t size)
{
    ++allocations;
    return calloc(1, size);
}

static void DisposePtr(Ptr p)
{
    for (int code = 0; code <= kTcpRelease; ++code)
        assert(pending[code] == NULL);
    --allocations;
    free(p);
}

static unsigned long TickCount(void)
{
    return ticks;
}

static void SystemTask(void)
{
    ++ticks;
}

static void complete(short code, short result)
{
    assert(pending[code] != NULL);
    pending[code]->io_result = result;
    pending[code] = NULL;
}

static void start_open(MacTcpConnection *connection)
{
    assert(mac_tcp_open(connection, 0x01020304, 8078) == noErr);
    assert(mac_tcp_poll_open(connection) == 0);
    assert(pending[kTcpCreate]->params.create.receive_buffer_length >= 4096);
    pending[kTcpCreate]->stream = 17;
    complete(kTcpCreate, noErr);
    assert(mac_tcp_poll_open(connection) == 0);
    assert(pending[kTcpActiveOpen]->params.open.remote_host == 0x01020304);
    assert(pending[kTcpActiveOpen]->params.open.remote_port == 8078);
    assert(pending[kTcpActiveOpen]->params.open.command_timeout_value == 30);
    assert(pending[kTcpActiveOpen]->params.open.ulp_timeout_value == 120);
}

static void cancelled_open_keeps_driver_memory(void)
{
    MacTcpConnection connection = {0};
    start_open(&connection);
    ticks += kMacTcpOpenSeconds * 60UL;
    assert(mac_tcp_poll_open(&connection) == kCommandTimeout);
    mac_tcp_close(&connection, 0);
    assert(allocations == 1 && pending[kTcpRelease] && connection.state == NULL);
    complete(kTcpRelease, noErr);
    assert(mac_tcp_open(&connection, 0x01020304, 8078) == fBsyErr);
    complete(kTcpActiveOpen, -23007);
    mac_tcp_service();
    assert(allocations == 0);
}

static void receive_and_queued_write(void)
{
    MacTcpConnection connection = {0};
    EoTransport io;
    unsigned char output[kSendSize - 2], read[8];
    start_open(&connection);
    complete(kTcpActiveOpen, noErr);
    assert(mac_tcp_poll_open(&connection) == 1);
    mac_tcp_transport(&connection, &io);

    memset(output, 'A', sizeof output);
    assert(io.write(io.context, output, sizeof output) == sizeof output);
    ticks += 75 * 60UL;
    assert(pending[kTcpSend]->params.send.ulp_timeout_value == 120);
    assert(io.write(io.context, output, 1) == 1);
    assert(io.write(io.context, output, 2) == -1);
    memset(output, 'B', 5);
    const WdsEntry* wds = (const WdsEntry*)pending[kTcpSend]->params.send.wds;
    assert(wds[0].length == sizeof output && wds[0].ptr[0] == 'A');
    complete(kTcpSend, noErr);
    assert(io.write(io.context, output, 5) == 5);
    assert(wds[0].length == 1 && wds[0].ptr[0] == 'A');
    complete(kTcpSend, noErr);
    memset(output, 'C', 5);

    assert(io.read(io.context, read, sizeof read) == 0);
    assert(wds[0].length == 1 && wds[1].length == 4 && wds[2].length == 0);
    assert(wds[0].ptr[0] == 'B' && memcmp(wds[1].ptr, "BBBB", 4) == 0);
    pending[kTcpStatus]->params.status.unread = 6;
    complete(kTcpStatus, noErr);
    mac_tcp_prefetch();
    assert(pending[kTcpReceive]->params.receive.receive_buffer_length == 6);
    memcpy(pending[kTcpReceive]->params.receive.receive_buffer, "abcdef", 6);
    complete(kTcpReceive, noErr);
    mac_tcp_prefetch();
    mac_tcp_prefetch();
    assert(io.read(io.context, read, 2) == 2 && memcmp(read, "ab", 2) == 0);
    assert(io.read(io.context, read, sizeof read) == 4 && memcmp(read, "cdef", 4) == 0);

    mac_tcp_close(&connection, 1);
    assert(pending[kTcpRelease] == NULL);
    complete(kTcpSend, noErr);
    mac_tcp_service();
    assert(pending[kTcpRelease] != NULL);
    complete(kTcpRelease, noErr);
    mac_tcp_service();
    assert(allocations == 0);
}

static void failed_release_retries_without_blocking(void)
{
    MacTcpConnection connection = {0};
    start_open(&connection);
    complete(kTcpActiveOpen, -23007);
    assert(mac_tcp_poll_open(&connection) < 0);
    mac_tcp_close(&connection, 0);
    complete(kTcpRelease, -23001);
    const int released = release_calls;
    assert(mac_tcp_shutdown() == -23001 && release_calls == released && allocations == 1);
    ticks += 60;
    mac_tcp_service();
    assert(release_calls == released + 1);
    complete(kTcpRelease, kInvalidStream);
    mac_tcp_service();
    assert(allocations == 0);
}

int main(void)
{
    cancelled_open_keeps_driver_memory();
    receive_and_queued_write();
    failed_release_retries_without_blocking();
}
