// compat/Thread.h for the classic Mac build, in place of compat/core's (which needs std::thread). The client creates
// no threads: client/game and the platform layer never derive from TThread, and TCriticalSection guards nothing that
// a second thread could reach. The declarations are compat/core's own, so every unit that includes <vcl.h> compiles
// unchanged; a TThread that were ever started runs its Execute to the end at once, on the one thread there is.
// docs/DEVIATIONS.md, "The C++ library".
#pragma once

#include <compat/Classes.h>

// The same standard headers as compat/core's, which units reach through <vcl.h>.
#include <atomic>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>

namespace Classes {

enum TThreadPriority : std::uint8_t { tpIdle, tpLowest, tpLower, tpNormal, tpHigher, tpHighest, tpTimeCritical };

class TThread : public TObject {
public:
    using Call = std::function<void()>;
    using StartScheduler = std::function<void(Call start)>;
    using SyncHandler = std::function<void(const Call& call)>;

    explicit TThread(bool createSuspended) : Suspended(createSuspended) {}
    TThread(const TThread&) = delete;
    TThread(TThread&&) = delete;
    TThread& operator=(const TThread&) = delete;
    TThread& operator=(TThread&&) = delete;
    ~TThread() override = default;

    void Resume()
    {
        if (finished_)
            return;
        Suspended = false;
        finished_ = true;
        try {
            Execute();
        } catch (...) {
            FatalException = std::current_exception();
        }
    }
    void Suspend() { Suspended = true; }
    void Terminate() { Terminated = true; }
    void WaitFor() {}

    static void SetStartScheduler(StartScheduler) {}
    static void SetSynchronizeHandler(SyncHandler) {}
    static void SetThreadStartHook(Call) {}

    TThreadPriority Priority = tpNormal;
    bool FreeOnTerminate = false;
    std::exception_ptr FatalException;
    bool Suspended = false;

protected:
    virtual void Execute() = 0;
    void Synchronize(const Call& call) { call(); }
    bool Terminated = false;

private:
    bool finished_ = false;
};

class TCriticalSection : public TObject {
public:
    void Acquire() {}
    void Release() {}
    void Enter() {}
    void Leave() {}
};

} // namespace Classes

namespace Syncobjs {
using Classes::TCriticalSection;
} // namespace Syncobjs
