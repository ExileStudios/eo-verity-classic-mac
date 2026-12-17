#include <classic/CompactInput.h>
#include <classic/FileProgress.h>
#include <classic/GameClock.h>
#include <classic/Menu.h>
#include <classic/RenderBudget.h>
#include <classic/WorldLoad.h>

#include "../mac/src/Settings.h"

#include <cassert>
#include <vector>

classic::GameClock classic::game_clock;

namespace {

void ReplayedActions()
{
    struct Host {
        std::uint64_t elapsed = 1450;
        std::uint64_t NowMs() const { return elapsed; }
    } host;
    using namespace classic;
    game_clock.start_seconds = 86399;
    const auto now = [&] {
        const auto time = game_clock.Read(host);
        return time.seconds * 1000 + time.milliseconds;
    };
    const auto wall = now();
    {
        const TimerTime first(960);
        const auto before = now();
        assert(before == wall - 490);
        {
            const TimerTime next(1440);
            assert(now() - before == 480);
            assert(game_clock.Read(host).seconds == 86400);
        }
        assert(now() == before);
    }
    assert(now() == wall);
    host.elapsed += 17;
    assert(now() == wall + 17);
}

void WorldEntry(bool map_missing)
{
    using namespace classic;
    struct Menu {
        WorldLoad world;
        bool entering = false;
        int request_delay_ticks = 0;
        std::uint32_t now = 0xfffffff0;

        bool IsEnteringGame() const { return entering; }
        bool IsRequestDelayDone()
        {
            if (!request_delay_ticks || !world.DelayDone(now))
                return false;
            request_delay_ticks = 0;
            return true;
        }
    } menu;
    std::vector<WorldPart> parts;
    int downloads = 0;
    int enters = 0;
    const auto request = [&] {
        if (map_missing)
            ++downloads;
        else
            ++enters;
    };
    const auto advance = [&] {
        return menu.world.Advance(menu,
                                  !menu.entering ? 1
                                  : map_missing  ? 2
                                                 : 3,
                                  map_missing, request, [&](WorldPart part) { parts.push_back(part); });
    };
    assert(advance());
    assert(!advance() && parts.empty() && !downloads && !enters);
    menu.entering = true;
    menu.request_delay_ticks = 1;
    menu.world.request_started = menu.now;
    assert(advance() && parts.empty());
    menu.now += 23;
    assert(!advance() && !downloads && !enters);
    menu.now++;
    if (map_missing) {
        assert(!advance() && downloads == 1 && parts.empty());
        assert(!advance() && parts.size() == 1 && downloads == 1);
        map_missing = false;
        menu.request_delay_ticks = 1;
        menu.world.request_started = menu.now;
        assert(advance());
        menu.now += 24;
    }
    for (int pass = 0; pass < 20; ++pass) {
        const auto prior = parts.size();
        assert(!advance() && parts.size() <= prior + 1);
        if (enters)
            assert(parts.back() == WorldPart::Social);
    }
    assert(parts.front() == WorldPart::Surfaces && parts.back() == WorldPart::Social);
    assert(enters == 1);
}

void DownloadProgress()
{
    verity::classic::FileProgress progress;
    std::string bytes("\0\0\xff\xff\x05", 5);
    const std::uint32_t start = 0xfffffff0;
    assert(!progress.Update(bytes.substr(0, 4), 1005, start));
    assert(progress.Update(bytes, 1005, start));
    assert(progress.received == 0 && progress.total == 1000);
    bytes.resize(405);
    assert(!progress.Update(bytes, 1005, start + 59));
    assert(progress.Update(bytes, 1005, start + 60));
    assert(progress.received == 400);
    bytes.resize(1020);
    assert(progress.Update(bytes, 1005, start + 61));
    assert(progress.received == 1000 && progress.total == 1000);

    bytes[4] = 6;
    bytes.resize(5);
    assert(!progress.Update(bytes, 34345, 50));
    bytes.resize(206);
    assert(progress.Update(bytes, 34345, 50));
    assert(progress.received == 200 && progress.total == 34339);
    bytes[4] = 9;
    assert(!progress.Update(bytes, 206, 120));
    bytes[4] = 5;
    bytes[2] = 0;
    assert(!progress.Update(bytes, 206, 120));
}

} // namespace

int main()
{
    ReplayedActions();
    WorldEntry(true);
    WorldEntry(false);
    DownloadProgress();
    using namespace classic;
    constexpr unsigned long mb = 1024 * 1024;
    assert(NeedsLowResource(8000000, 4 * mb, 3328 * 1024, true));
    assert(!NeedsLowResource(333000000, 512 * mb, 24 * mb, false));
    assert(NeedsLowResource(100000000, 32 * mb, 20 * mb, false));
    assert(!NeedsLowResource(100000001, 32 * mb, 20 * mb, true));
    assert(NeedsLowResource(200000000, 32 * mb - 1, 20 * mb, false));
    assert(NeedsLowResource(200000000, 64 * mb, 20 * mb - 1, false));
    assert(NeedsLowResource(0, 0, 0, true));
    assert(!NeedsLowResource(0, 0, 0, false));

    CompactInput input;
    std::uint8_t snapshot[256]{};
    input.Change(0x2A, true, true);
    input.Change(0x1E, true, false);
    input.Change(0x1E, true, false);
    input.CopyTo(snapshot);
    assert(snapshot[0x1E] == 0x80 && snapshot[0x2A] == 0x80 && input.typing == 1);
    input.Change(0x1E, false, false);
    input.Change(0x1E, false, false);
    input.CopyTo(snapshot);
    assert(snapshot[0x1E] == 0 && snapshot[0x2A] == 0x80 && input.typing == 0);
    input.Change(0x30, true, false);
    input.Clear();
    input.CopyTo(snapshot);
    assert(snapshot[0x30] == 0 && snapshot[0x2A] == 0 && input.typing == 0);

    MenuCache menu;
    assert(menu.Next(4, 0, 1, 3, false).full);
    const auto idle = menu.Next(4, 0, 1, 0, false);
    assert(!idle.full && !idle.buttons && !idle.edits);
    assert(menu.Next(4, 0, 1, 1, false).edits == 1);
    assert(menu.Next(4, 0, 2, 0, false).edits == 3); // Tab erases one caret and shows the other.
    assert(menu.Next(4, 0, 0, 0, false).edits == 2);
    assert(menu.Next(5, 8, 0, 0, false).full);
    const auto hover = menu.Next(5, 32, 0, 0, false);
    assert(!hover.full && hover.buttons == (8 | 32) && !hover.edits);
    assert(menu.Next(5, 32, 0, 0, true).full); // A standing sheet finished loading.
    assert(menu.Next(0, 0, 0, 0, false).full);
    assert(menu.Next(5, 32, 0, 0, false).full); // Restore the slots after a modal dialog.

    verity::classic::Settings settings;
    settings.line = "direct:Game.example.org:8078";
    assert(settings.EndpointHost() == "Game.example.org");
    settings.line = "tcp:192.0.2.1:47400";
    assert(settings.EndpointHost() == "192.0.2.1");
    settings.line = "direct";
    assert(settings.EndpointHost().empty());
    settings.line = "direct:missing-port";
    assert(settings.EndpointHost().empty());

    struct Actor {
        int x, y;
    };
    const std::vector<Actor> actors{{1, 0}, {1, 0}, {18, 0}, {19, 7}, {10, 10}};
    const TileSpan columns{0, 19};
    int next = 0;
    for (int y = 0; y < 20; ++y) {
        auto row = columns.InRange(10, 10, y, 4);
        row.Include(actors, next, y, columns);
        for (int x = 0; x < 20; ++x) {
            if (std::abs(x - 10) + std::abs(y - 10) <= 4)
                assert(x >= row.first && x <= row.last);
            if (x >= row.first && x <= row.last)
                while (OnCell(actors, next, x, y))
                    ++next;
        }
    }
    assert(next == 5);

    auto& view = MapCull();
    view = {true, true, 56, 54, 568, 216};
    const TileSpan wide{0, 249};
    for (int y = 0; y < 100; ++y) {
        const auto ground = wide.Visible(y, 278, 134 - 32 * 50, true);
        const auto objects = wide.Visible(y, 278, 134 - 32 * 50);
        for (int x = 0; x < 100; ++x) {
            const int px = 32 * (x - y) + 278;
            const int py = 16 * (x + y - 100) + 134;
            if (MayShow(px, py, 0, 0, 64, 32))
                assert(x >= ground.first && x <= ground.last);
            if (MayShow(px, py, 224, 480, 288, 96))
                assert(x >= objects.first && x <= objects.last);
        }
    }

    unsigned char mask[90][90]{};
    MinimapEdges edges;
    mask[3][2] = 1;
    assert(edges.At(mask, 0, 0) == 3);
    assert(edges.At(mask, 3, 3) == 1);
    assert(edges.At(mask, 4, 2) == 0);
    assert(edges.At(mask, 74, 2) == 2);
    assert(edges.At(mask, 4, 66) == 2);
    assert(edges.At(mask, 4, 2) == 0);
    mask[3][2] = 0;
    edges.Reset();
    assert(edges.At(mask, 4, 2) == 2);

    struct Entry {
        int graphic_id;
    };
    std::vector<Entry> entries{{11}, {75}, {2}};
    assert(GraphicIndex(entries, 75) == 1);
    entries.erase(entries.begin());
    assert(GraphicIndex(entries, 75) == 0);
    assert(GraphicIndex(entries, 11) == -1);
}
