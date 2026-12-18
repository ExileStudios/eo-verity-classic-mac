/* The MacTCP DNR resource, also provided by Open Transport's MacTCP compatibility layer. */
#include "MacDns.h"

#ifndef VERITY_DNS_TEST
#include <Devices.h>
#include <Events.h>
#include <Memory.h>
#include <MixedMode.h>
#include <OSUtils.h>
#include <Resources.h>
#endif

#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { kCacheFault = -23042, kNoAnswer = -23046, kResolverError = -23047 };

#pragma pack(push, 2)
typedef struct HostInfo {
    int32_t result;
    char canonical[255];
    uint32_t addresses[4];
} HostInfo;
#pragma pack(pop)

_Static_assert(offsetof(HostInfo, addresses) == 260 && sizeof(HostInfo) == 276, "MacTCP hostInfo layout");

typedef pascal void (*ResultProc)(HostInfo*, char*);

struct MacDnsState {
    Handle code;
#if TARGET_RT_MAC_CFM
    UniversalProcPtr callback;
#else
    ResultProc callback;
#endif
    char name[256];
    HostInfo answer;
    volatile short complete;
    uint32_t started;
    uint32_t retry_at;
    unsigned retry_seconds;
    int retrying;
    int opened;
};

/* Called at interrupt time, possibly before StrToAddr has returned. No A5 globals or Toolbox calls. */
static pascal void resolved(HostInfo* answer, char* context)
{
    (void)answer;
    ((MacDnsState*)context)->complete = 1;
}

int mac_dns_is_name(const char* name)
{
    size_t i, label = 0;
    int numeric = 1;
    for (i = 0; name[i]; ++i) {
        const char c = name[i];
        if (i >= 253 && !(i == 253 && c == '.' && !name[i + 1]))
            return 0;
        if (c == '.') {
            if (!label || name[i - 1] == '-')
                return 0;
            label = 0;
            continue;
        }
        if (c < '0' || c > '9') {
            if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && !(c == '-' && label))
                return 0;
            numeric = 0;
        }
        if (++label > 63)
            return 0;
    }
    return i && !numeric && name[i - 1] != '-';
}

static Handle load_resolver(void)
{
    static const unsigned char dnr[] = "\012MacTCP DNR";
    static const unsigned char control[] = "\006MacTCP";
    const short previous = CurResFile();
    SysEnvRec system = {0};
    Handle code = NULL;
    short file;
    if (SysEnvirons(1, &system) != noErr)
        return NULL;
    file = OpenRFPerm(dnr, system.sysVRefNum, fsRdPerm);
    if (file == -1)
        file = OpenRFPerm(control, system.sysVRefNum, fsRdPerm);
    if (file == -1)
        return NULL;
    UseResFile(file);
    code = Get1IndResource('dnrp', 1);
    if (code) {
        LoadResource(code);
        if (*code && GetHandleSize(code) > 0) {
            DetachResource(code);
            if (ResError() == noErr) {
                MoveHHi(code);
                HLock(code);
            } else {
                code = NULL;
            }
        } else {
            code = NULL;
        }
    }
    CloseResFile(file);
    UseResFile(previous);
    return code;
}

/* dnrp is 68k C code. Its selector and result are longs, all arguments are four bytes.
 * The reverse call is Pascal with two pointer arguments and no result. */
#if TARGET_RT_MAC_CFM
enum { kOpenInfo = 0x3f1, kCloseInfo = 0xf1, kLookupInfo = 0xfff1, kCallbackInfo = 0x3c0 };
#define DNR(state, info, ...) CallUniversalProc((UniversalProcPtr)(*(state)->code), info, __VA_ARGS__)
#else
typedef long (*ResolverProc)(long selector, ...);
#define DNR(state, info, ...) ((ResolverProc)(*(state)->code))(__VA_ARGS__)
#endif

static void lookup(MacDnsState* state)
{
    short result;
    memset(&state->answer, 0, sizeof state->answer);
    state->complete = 0;
    state->retrying = 0;
    result = (short)DNR(state, kLookupInfo, 3L, state->name, &state->answer, state->callback, (char*)state);
    if (result != kCacheFault) {
        if (result != noErr)
            state->answer.result = result;
        state->complete = 1;
    }
}

void mac_dns_cancel(MacDns* query)
{
    MacDnsState* state = query->state;
    if (!state)
        return;
    query->state = NULL;
    /* CloseResolver cancels outstanding requests. Keep the code, callback and result alive until it returns. */
    if (state->opened)
        DNR(state, kCloseInfo, 2L);
#if TARGET_RT_MAC_CFM
    if (state->callback)
        DisposeRoutineDescriptor(state->callback);
#endif
    if (state->code) {
        HUnlock(state->code);
        DisposeHandle(state->code);
    }
    DisposePtr((Ptr)state);
}

short mac_dns_start(MacDns* query, const char* name)
{
    static const unsigned char ipp[] = "\004.IPP";
    short driver, error;
    MacDnsState* state;
    if (query->state)
        return fBsyErr;
    if (!mac_dns_is_name(name))
        return kDnsBadName;
    error = OpenDriver(ipp, &driver);
    if (error != noErr)
        return error;
    state = (MacDnsState*)NewPtrClear(sizeof *state);
    if (!state)
        return memFullErr;
    query->state = state;
    state->code = load_resolver();
    if (!state->code) {
        mac_dns_cancel(query);
        return kDnsUnavailable;
    }
#if TARGET_RT_MAC_CFM
    state->callback = NewRoutineDescriptor((ProcPtr)resolved, kCallbackInfo, GetCurrentArchitecture());
    if (!state->callback) {
        mac_dns_cancel(query);
        return memFullErr;
    }
#else
    state->callback = resolved;
#endif
    error = (short)DNR(state, kOpenInfo, 1L, (char*)NULL);
    if (error != noErr) {
        mac_dns_cancel(query);
        return error;
    }
    state->opened = 1;
    strcpy(state->name, name);
    state->started = TickCount();
    state->retry_seconds = 5;
    lookup(state);
    return noErr;
}

short mac_dns_poll(MacDns* query, unsigned long* address)
{
    MacDnsState* state = query->state;
    const uint32_t now = TickCount();
    short result;
    if (!state)
        return kDnsUnavailable;
    if (now - state->started >= kDnsTimeoutSeconds * 60UL) {
        mac_dns_cancel(query);
        return kDnsTimeout;
    }
    if (state->retrying) {
        if ((int32_t)(now - state->retry_at) < 0)
            return 0;
        lookup(state);
    }
    if (!state->complete)
        return 0;
    result = (short)state->answer.result;
    if (result == kNoAnswer || result == kResolverError) {
        state->retry_at = now + state->retry_seconds * 60;
        state->retry_seconds = state->retry_seconds < 15 ? state->retry_seconds * 2 : 30;
        state->retrying = 1;
        return 0;
    }
    if (result == noErr) {
        *address = state->answer.addresses[0];
        result = *address ? 1 : kDnsNotFound;
    }
    mac_dns_cancel(query);
    return result;
}
