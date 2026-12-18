// cc -std=c11 -Wall -Wextra -Werror -Wno-multichar classic/tests/mac_dns_test.c -o mac_dns_test
#include <assert.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define VERITY_DNS_TEST
#define pascal
typedef char* Ptr;
typedef Ptr* Handle;
typedef struct {
    short sysVRefNum;
} SysEnvRec;
enum { noErr = 0, memFullErr = -108, fBsyErr = -47, fsRdPerm = 1 };

static uint32_t ticks;
static int opens, closes, requests, locks, allocations;
static int missing, start_error, immediate, inline_reply;
static short current = 7;
static long resolver(long selector, ...);
static Ptr entry = (Ptr)resolver;

static uint32_t TickCount(void)
{
    return ticks;
}
static short CurResFile(void)
{
    return current;
}
static void UseResFile(short file)
{
    current = file;
}
static void CloseResFile(short file)
{
    assert(file == 9);
}
static void LoadResource(Handle code)
{
    assert(code == &entry);
}
static long GetHandleSize(Handle code)
{
    return code == &entry ? 512 : 0;
}
static void DetachResource(Handle code)
{
    assert(code == &entry);
}
static void MoveHHi(Handle code)
{
    assert(code == &entry);
}
static short ResError(void)
{
    return noErr;
}
static void HLock(Handle code)
{
    assert(code == &entry);
    ++locks;
}
static void HUnlock(Handle code)
{
    assert(code == &entry && locks == 1);
    --locks;
}
static void DisposeHandle(Handle code)
{
    assert(code == &entry && !locks);
}
static Ptr NewPtrClear(size_t size)
{
    ++allocations;
    return calloc(1, size);
}
static void DisposePtr(Ptr state)
{
    assert(allocations == 1 && !locks);
    --allocations;
    free(state);
}
static short SysEnvirons(short version, SysEnvRec* system)
{
    assert(version == 1);
    system->sysVRefNum = -42;
    return noErr;
}
static short OpenRFPerm(const unsigned char* name, short volume, int permission)
{
    assert(volume == -42 && permission == fsRdPerm);
    assert((name[0] == 10 && !memcmp(name + 1, "MacTCP DNR", 10)) || (name[0] == 6 && !memcmp(name + 1, "MacTCP", 6)));
    return missing ? -1 : 9;
}
static Handle Get1IndResource(unsigned long type, short index)
{
    assert(current == 9 && type == 'dnrp' && index == 1);
    return &entry;
}
static short OpenDriver(const unsigned char* name, short* driver)
{
    assert(!memcmp(name, "\004.IPP", 5));
    *driver = -9;
    return noErr;
}

#if TARGET_RT_MAC_CFM
typedef void (*ProcPtr)(void);
typedef Ptr UniversalProcPtr;
static int descriptors;
static UniversalProcPtr NewRoutineDescriptor(ProcPtr proc, unsigned info, int isa)
{
    assert(isa == 1 && info == 0x3c0);
    ++descriptors;
    return (Ptr)proc;
}
static void DisposeRoutineDescriptor(UniversalProcPtr callback)
{
    assert(callback && descriptors == 1 && locks == 1);
    --descriptors;
}
#define GetCurrentArchitecture() 1
#define CallUniversalProc(proc, info, selector, ...)                                                                   \
    (assert((proc) == entry && (info) == ((selector) == 1   ? 0x3f1                                                    \
                                          : (selector) == 2 ? 0xf1                                                     \
                                                            : 0xfff1)),                                                \
     resolver(selector, ##__VA_ARGS__))
#endif

#include "../mac/src/MacDns.c"

static HostInfo* pending;
static ResultProc finish;
static char* user;

static void answer(int result, uint32_t address)
{
    assert(pending && locks && allocations);
    pending->result = result;
    pending->addresses[0] = address;
    finish(pending, user);
    pending = NULL;
}

static long resolver(long selector, ...)
{
    assert(locks == 1 && current == 7);
    va_list args;
    va_start(args, selector);
    if (selector == 1) {
        assert(!va_arg(args, char*));
        va_end(args);
        if (!start_error)
            ++opens;
        return start_error;
    }
    if (selector == 2) {
        assert(opens > closes);
        ++closes;
        pending = NULL;
        va_end(args);
        return noErr;
    }
    assert(selector == 3 && !pending);
    assert(!strcmp(va_arg(args, char*), "game.home.arpa"));
    pending = va_arg(args, HostInfo*);
#if TARGET_RT_MAC_CFM
    finish = (ResultProc)va_arg(args, UniversalProcPtr);
#else
    finish = va_arg(args, ResultProc);
#endif
    user = va_arg(args, char*);
    va_end(args);
    ++requests;
    if (inline_reply)
        answer(noErr, 0x0a000020);
    if (immediate != kCacheFault) {
        pending->addresses[0] = 0x0a000021;
        pending = NULL;
    }
    return immediate;
}

int main(void)
{
    const char* name = "game.home.arpa";
    MacDns query = {0};
    unsigned long address = 0;
    assert(mac_dns_is_name("Game-2.EXAMPLE.org.") && mac_dns_is_name("my-server"));
    assert(!mac_dns_is_name("") && !mac_dns_is_name("bad..name") && !mac_dns_is_name("server-"));
    assert(!mac_dns_is_name("-bad.test") && !mac_dns_is_name("http://game.test") && !mac_dns_is_name("1.2.3.999"));
    assert(!mac_dns_is_name("10.0.0.10") && !mac_dns_is_name("::1") && !mac_dns_is_name("x_1.local"));
    char label[65];
    memset(label, 'x', sizeof label);
    label[64] = 0;
    assert(!mac_dns_is_name(label));
    label[63] = 0;
    assert(mac_dns_is_name(label));

    missing = 1;
    assert(mac_dns_start(&query, name) == kDnsUnavailable && !query.state);
    missing = 0;
    start_error = kDnsNoServer;
    assert(mac_dns_start(&query, name) == kDnsNoServer && !query.state);
    start_error = 0;
    assert(mac_dns_start(&query, name) == 0);
    assert(mac_dns_poll(&query, &address) == 1 && address == 0x0a000021);
    immediate = kDnsNotFound;
    assert(mac_dns_start(&query, name) == 0);
    assert(mac_dns_poll(&query, &address) == kDnsNotFound && !query.state);
    immediate = kCacheFault;
    inline_reply = 1;
    assert(mac_dns_start(&query, name) == 0);
    assert(mac_dns_poll(&query, &address) == 1 && address == 0x0a000020);
    inline_reply = 0;

    ticks = UINT32_MAX - 100;
    assert(mac_dns_start(&query, name) == 0);
    assert(mac_dns_start(&query, name) == fBsyErr);
    ticks += 75 * 60;
    assert(mac_dns_poll(&query, &address) == 0 && pending);
    answer(noErr, 0xc0000203);
    assert(mac_dns_poll(&query, &address) == 1 && address == 0xc0000203);

    assert(mac_dns_start(&query, name) == 0);
    answer(kNoAnswer, 0);
    const int before = requests;
    assert(mac_dns_poll(&query, &address) == 0);
    ticks += 299;
    assert(mac_dns_poll(&query, &address) == 0 && requests == before);
    ++ticks;
    assert(mac_dns_poll(&query, &address) == 0 && requests == before + 1);
    ticks += 115 * 60;
    assert(mac_dns_poll(&query, &address) == kDnsTimeout && !pending);
    mac_dns_cancel(&query);
    assert(mac_dns_start(&query, name) == 0);
    mac_dns_cancel(&query);
    assert(!pending && !allocations && !locks && opens == closes);
#if TARGET_RT_MAC_CFM
    assert(!descriptors);
#endif
}
