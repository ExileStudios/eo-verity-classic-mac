// verity::net::Transport for the classic Mac: the game's TCP byte stream, carried over the modem port to the serial
// bridge (classic/bridge/eo_bridge.py) in the link protocol's relay mode (docs/LINK.md). The bridge holds the TCP
// connection to the server; the bytes in DATA frames are the stream's own, so the game's packet code (client/game)
// runs unchanged above it, as over Winsock.
//
// With the Line setting "tcp:a.b.c.d:port" the same link runs over a TCP connection through MacTCP (MacTcp.h) to the
// bridge's --listen instead of the modem port: for Macs and emulators whose serial port cannot reach the bridge.
// With "direct:a.b.c.d:port" (or "direct": the game's own server address) there is no bridge and no link: the game's
// bytes go straight over the TCP connection to the server, as on Windows (a Mac on a network, Mac OS 9's Open
// Transport through its MacTCP interface).
//
// With a Dial setting the modem port drives a Hayes modem first: the set-up command, then the dial command ("ATDT" and
// a phone number, or a host:port for a WiFi modem, which opens a raw TCP connection to the bridge's --listen), and the
// link starts on CONNECT, timed for the rate CONNECT reports (shown to the player for a few seconds). Closing hangs
// the modem up ("+++", then ATH). Above 9600 bps on the modem port, or with the Handshake setting "hardware", the port
// waits for the modem's CTS, so a modem whose phone line is slower than the port holds the Mac back instead of losing
// bytes: the port can run at 57600 while the modems agree whatever rate the line takes.
//
// The link layer is link/eo_link.c (framing and CRC) and link/mac_serial.c (the Serial Driver); the reliability here
// is stop-and-wait: one sequenced frame in flight each way, resent until acknowledged.
#include <verity/net/Transport.h>
#include <classic/LowResource.h>

#include "MacHost.h"
#include "MacTcp.h"
#include "Settings.h"

extern "C" {
#include "link/eo_link.h"
#include "link/mac_serial.h"
}

#include <OSUtils.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>

namespace verity::classic {

namespace {

// Test runs: the link's steps on the screen (MacHost's Trace).
void LinkTrace([[maybe_unused]] const std::string& line)
{
#if defined(VERITY_TRACE)
    Trace("link: " + line);
#endif
}

// After this many resends of one frame the bridge is taken to be gone.
constexpr int kMaxRetries = 10;
// Over the Mac's own TCP connection (the Line setting "tcp:"), a frame is resent only after this long unacknowledged.
constexpr unsigned long kReliableResendSeconds = 30;
// HELLO's flags byte (after the line's rate): the link runs over TCP end to end (LINK.md).
constexpr unsigned char kHelloReliable = 1;

struct SerialDrivers {
    std::string input = ".AIn"; // the modem port
    std::string output = ".AOut";
};

std::string Lower(std::string text)
{
    for (char& c : text)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return text;
}

// The serial port to use. The Communications Resource Manager's list (Mac OS 8 and 9 on PowerPC) names each port
// and its drivers; an iMac has no modem port, only its internal modem, whose drivers need not be .AIn and .AOut. The
// Port setting picks one by its name in the list ("Internal Modem"), or by its drivers' prefix ("A": .AIn and .AOut);
// "list" shows the list in a message box first. Without one: a port named like an internal modem, else one named
// like a modem, else .AIn and .AOut. Every port found goes in the trace.
SerialDrivers ChooseSerialPort(const std::string& setting)
{
    MacSerialDevice devices[8];
    const int count = mac_serial_devices(devices, 8);
    std::string listing;
    for (int i = 0; i < count; ++i) {
        const std::string line =
            std::string(devices[i].name) + " (" + devices[i].input + ", " + devices[i].output + ")";
        LinkTrace("serial port: " + line);
        listing += line + "\r";
    }
    const std::string wanted = Lower(setting);
    if (wanted == "list")
        host::Current().ShowMessage("Serial ports", count > 0 ? listing
                                                              : std::string("The system lists no serial ports. The "
                                                                            "app uses .AIn and .AOut."));
    SerialDrivers chosen;
    const auto use = [&chosen](const MacSerialDevice& device) {
        chosen.input = device.input;
        chosen.output = device.output;
    };
    if (!wanted.empty() && wanted != "list") {
        for (int i = 0; i < count; ++i)
            if (Lower(devices[i].name) == wanted) {
                use(devices[i]);
                return chosen;
            }
        chosen.input = "." + setting + "In";
        chosen.output = "." + setting + "Out";
        return chosen;
    }
    for (const char* like : {"internal modem", "modem"})
        for (int i = 0; i < count; ++i)
            if (Lower(devices[i].name).find(like) != std::string::npos) {
                use(devices[i]);
                return chosen;
            }
    return chosen;
}

class LinkTransport final : public net::Transport {
public:
    LinkTransport() = default;
    ~LinkTransport() override { ClosePort(); }
    LinkTransport(const LinkTransport&) = delete;
    LinkTransport& operator=(const LinkTransport&) = delete;

    bool Connect(const std::string&, int) override;
    void Close() override;
    int Send(const std::string& bytes) override;
    std::vector<net::TransportEvent> Poll() override;
    bool Connected() const override { return state_ == State::kOpen; }

private:
    enum class State { kIdle, kModem, kDialing, kLinking, kOpening, kOpen };

    struct Pending {
        bool in_use = false;
        int seq = 0;
        int retries = 0;
        unsigned long sent_at = 0;
        std::size_t length = 0;
        unsigned char encoded[EO_LINK_MAX_ENCODED];
    };

    void ClosePort(bool flush_writes = false);
    void StartModem();
    void StartLink();
    void Fail(int error_code);
    void Write(const unsigned char* data, std::size_t length);
    void SendFrame(int type, const unsigned char* payload, std::size_t length);
    void SendAck();
    void Handle(const EoLinkFrame& frame);
    void Flush();
    void ModemWrite(const std::string& command);
    void PollModem();
    void HangUp();

    State state_ = State::kIdle;
    bool modem_ = false;            // the port drives a Hayes modem (the Dial setting)
    bool modem_dialed_ = false;     // the dial command is out (else the set-up command)
    unsigned long modem_since_ = 0; // TickCount when the last command went out
    std::string modem_reply_;       // what the modem has said since
    MacSerialPort port_{};
    MacTcpConnection tcp_{};
    bool use_tcp_ = false;
    bool line_open_ = false;        // the modem port or the TCP connection is open
    EoTransport io_{};
    EoLinkDecoder decoder_{};
    EoLinkFrame frame_{};
    Pending pending_;
    int next_seq_ = 1;
    bool open_sent_ = false;        // OPEN is out: it goes once, and its own resends cover a lost one
    int last_received_ = 0;
    std::size_t payload_ = 64;      // the largest DATA payload this line takes (EO_LINK_PAYLOAD_FOR_BAUD)
    unsigned long resend_ticks_ = 60;
    std::string outgoing_;          // the game's bytes not yet in a frame
    std::vector<net::TransportEvent> events_;
    bool direct_ = false;           // the Line setting "direct": the game's TCP stream to the server, no bridge
    bool reliable_ = false;         // the link runs over the Mac's own TCP connection ("tcp:"): nothing is lost
    long line_rate_ = 0;            // the modem's CONNECT rate (0: none reported, or no modem)
};

bool LinkTransport::Connect(const std::string& host, int game_port)
{
    // The bridge dials only the one server it was started with: the host and port the game asks for are the
    // bridge's to choose, as the original's were the setup's. In direct mode they are the server's.
    ClosePort();
    events_.clear();
    const Settings& settings = LineSettings();
    const long baud = settings.baud;
    int opened;
    direct_ = settings.line == "direct" || settings.line.rfind("direct:", 0) == 0;
    const bool tcp_modem = settings.line.rfind("tcpmodem:", 0) == 0;
    use_tcp_ = direct_ || tcp_modem || settings.line.rfind("tcp:", 0) == 0;
    modem_ = !direct_ && !settings.dial.empty();
    reliable_ = use_tcp_ && !direct_ && !tcp_modem && !modem_;
    line_rate_ = 0;
    if (use_tcp_) {
        // "tcp:a.b.c.d:port" (the bridge), "tcpmodem:a.b.c.d:port" (a modem's serial line carried over TCP: a modem
        // server, or an emulator whose serial port carries nothing), "direct:a.b.c.d:port", or "direct": the game's
        // own host and port (from its setup.ini; the host as a.b.c.d: MacTCP's address, no name lookup).
        const std::string target = settings.line == "direct" ? host + ":" + std::to_string(game_port)
                                   : direct_                 ? settings.line.substr(7)
                                   : tcp_modem               ? settings.line.substr(9)
                                                             : settings.line.substr(4);
        const std::size_t colon = target.rfind(':');
        const unsigned long address =
            colon == std::string::npos ? 0 : mac_tcp_parse_address(target.substr(0, colon).c_str());
        const long port = colon == std::string::npos ? 0 : std::strtol(target.c_str() + colon + 1, nullptr, 10);
        LinkTrace("connect over tcp to " + target);
        opened = address == 0 || port <= 0 || port > 65535
                     ? -1
                     : mac_tcp_open(&tcp_, address, static_cast<unsigned short>(port));
        LinkTrace("tcp open: " + std::to_string(opened));
    } else {
        LinkTrace("connect at " + std::to_string(baud));
        const bool hardware = settings.handshake == "hardware" ||
                              (settings.handshake.empty() && !settings.dial.empty() && baud > 9600);
        const SerialDrivers drivers = ChooseSerialPort(settings.port);
        LinkTrace(std::string("handshake: ") + (hardware ? "hardware" : "none") + ", drivers " + drivers.input + " " +
                  drivers.output);
        opened = mac_serial_open(&port_, drivers.input.c_str(), drivers.output.c_str(), baud, hardware ? 1 : 0);
        LinkTrace("modem port open: " + std::to_string(opened));
    }
    if (opened != 0) {
        if (use_tcp_)
            mac_tcp_close(&tcp_, false);
        net::TransportEvent error(net::TransportEvent::Type::kError);
        error.error_code = net::kWsaConnectionRefused;
        error.during_connect = true;
        events_.push_back(error);
        return false;
    }
    line_open_ = true;
    if (use_tcp_) {
        state_ = State::kDialing; // Poll goes on once the connection is up
        return true;
    }
    mac_serial_transport(&port_, &io_);
    if (modem_) {
        StartModem();
        return true;
    }
    StartLink();
    return true;
}

// The modem's set-up command; PollModem takes it from there.
void LinkTransport::StartModem()
{
    const std::string& init = LineSettings().modem_init;
    state_ = State::kModem;
    modem_dialed_ = false;
    modem_reply_.clear();
    ModemWrite(init.empty() ? std::string("ATZ") : init);
}

// The modem's replies end in CR LF; its commands end in CR.
void LinkTransport::ModemWrite(const std::string& command)
{
    LinkTrace("modem: " + command);
    const std::string line = command + "\r";
    Write(reinterpret_cast<const unsigned char*>(line.data()), line.size());
    modem_since_ = TickCount();
}

// The set-up command's OK (or 3 s without one: a modem set to say nothing), the dial command, then its CONNECT. A
// refusal (NO CARRIER, BUSY, NO DIALTONE, NO ANSWER, ERROR) or 90 s without CONNECT fails the connection.
void LinkTransport::PollModem()
{
    unsigned char bytes[64];
    long count;
    while (line_open_ && (count = io_.read(io_.context, bytes, sizeof bytes)) > 0)
        modem_reply_.append(reinterpret_cast<const char*>(bytes), static_cast<std::size_t>(count));
    if (!line_open_)
        return;
    if (modem_reply_.size() > 256)
        modem_reply_.erase(0, modem_reply_.size() - 256);
    const unsigned long waited = TickCount() - modem_since_;
    if (!modem_dialed_) {
        if (modem_reply_.find("OK") == std::string::npos && waited < 3 * 60)
            return;
        modem_reply_.clear();
        modem_dialed_ = true;
        const std::string& dial = LineSettings().dial;
        ModemWrite(dial.rfind("AT", 0) == 0 || dial.rfind("at", 0) == 0 ? dial : "ATDT" + dial);
        return;
    }
    const std::size_t connect = modem_reply_.find("CONNECT");
    if (connect != std::string::npos) {
        // The rest of the CONNECT line (its rate) is the modem's; the link starts after it.
        if (modem_reply_.find('\n', connect) == std::string::npos && waited < 90 * 60)
            return;
        // "CONNECT 33600/ARQ/V34/LAPM/V42BIS": the rate the modems agreed on the phone line (or what a WiFi modem
        // reports), shown to the player and used for the link's frame size and resend time.
        std::string reply = modem_reply_.substr(connect, modem_reply_.find_first_of("\r\n", connect) - connect);
        LinkTrace("modem: " + reply);
        line_rate_ = std::strtol(reply.c_str() + 7, nullptr, 10);
        if (reply.size() > 48)
            reply.resize(48);
        ShowLineNotice(line_rate_ > 0 ? "Connected at " + std::to_string(line_rate_) + " bps (" + reply + ")"
                                      : "Connected (" + reply + ")");
        modem_reply_.clear();
        StartLink();
        return;
    }
    for (const char* refusal : {"NO CARRIER", "BUSY", "NO DIALTONE", "NO DIAL TONE", "NO ANSWER", "ERROR"})
        if (modem_reply_.find(refusal) != std::string::npos) {
            LinkTrace(std::string("modem: ") + refusal);
            Fail(net::kWsaConnectionRefused);
            return;
        }
    if (waited >= 90 * 60) {
        LinkTrace("modem: no CONNECT in 90 s");
        Fail(net::kWsaConnectionRefused);
    }
}

// Back to the modem's command mode (a second's silence either side of "+++"), then hang up.
void LinkTransport::HangUp()
{
    LONGINT until;
    Delay(66, &until);
    Write(reinterpret_cast<const unsigned char*>("+++"), 3);
    Delay(66, &until);
    if (line_open_) {
        Write(reinterpret_cast<const unsigned char*>("ATH\r"), 4);
        Delay(30, &until);
    }
}

void LinkTransport::StartLink()
{
    // The slower of the modem port and the phone line (the modems' own compression can only make it faster).
    const long port_rate = LineSettings().baud;
    const long baud = line_rate_ > 0 ? std::min(line_rate_, port_rate) : port_rate;
    eo_link_decoder_init(&decoder_);
    payload_ = EO_LINK_PAYLOAD_FOR_BAUD(baud);
    // Ten bits a byte on the line; the largest frame (escaping can double it) and its ACK, then half a second.
    const unsigned long frame_bits = 10UL * (2UL * (payload_ + 5UL) + 2UL + 12UL);
    resend_ticks_ = 60UL * frame_bits / static_cast<unsigned long>(baud) + 30UL;
    if (reliable_) {
        // Over the Mac's own TCP connection (MacTCP or Open Transport, on a network or a PPP line) no frame is lost
        // or damaged: TCP resends for itself. The link's resends, timed for a serial line, only add copies: on a
        // 2400 bps PPP line a frame and its ACK take about a second, as long as the resend time, so frames went
        // twice, the copies queued behind each other, and after ten the Mac gave the bridge up. Over TCP the frames
        // are the largest (fewer round trips on a slow line), a resend follows only a long silence, and HELLO's
        // flags tell the bridge to do the same.
        payload_ = EO_LINK_MAX_PAYLOAD;
        resend_ticks_ = kReliableResendSeconds * 60UL;
    }
    pending_.in_use = false;
    next_seq_ = 1;
    open_sent_ = false;
    last_received_ = 0;
    outgoing_.clear();
    // The line's rate after the mode: the bridge times its own resends by it (one bridge answers calls at any rate).
    // Then the flags: a link over TCP end to end, where the bridge resends only after a long silence too.
    const unsigned long rate = static_cast<unsigned long>(baud);
    const unsigned char hello[9] = {EO_LINK_VERSION,
                                    static_cast<unsigned char>(payload_ >> 8),
                                    static_cast<unsigned char>(payload_ & 0xFF),
                                    EO_LINK_MODE_RELAY,
                                    static_cast<unsigned char>(rate >> 24),
                                    static_cast<unsigned char>((rate >> 16) & 0xFF),
                                    static_cast<unsigned char>((rate >> 8) & 0xFF),
                                    static_cast<unsigned char>(rate & 0xFF),
                                    reliable_ ? kHelloReliable : static_cast<unsigned char>(0)};
    state_ = State::kLinking;
    SendFrame(EO_LINK_HELLO, hello, sizeof hello);
}

void LinkTransport::Close()
{
    if (state_ == State::kOpen && !direct_) {
        // Best effort: tell the bridge to drop the server connection; the line closes either way.
        const unsigned char reason[] = "closed";
        unsigned char encoded[EO_LINK_MAX_ENCODED];
        const std::size_t length =
            eo_link_encode(EO_LINK_CLOSED, next_seq_, last_received_, reason, sizeof reason - 1, encoded);
        Write(encoded, length);
    }
    ClosePort(true);
    events_.clear();
}

void LinkTransport::ClosePort(bool flush_writes)
{
    if (line_open_ && modem_ && state_ != State::kDialing) { // kDialing: the TCP connection to the modem isn't up
        modem_ = false; // once: a failed write in HangUp comes back here
        HangUp();
    }
    if (port_.is_open)
        mac_serial_close(&port_);
    mac_tcp_close(&tcp_, flush_writes);
    line_open_ = false;
    state_ = State::kIdle;
    pending_.in_use = false;
    outgoing_.clear();
}

void LinkTransport::Fail(int error_code)
{
    const bool connecting = state_ != State::kOpen;
    LinkTrace("failed: " + std::to_string(error_code));
    ClosePort();
    net::TransportEvent error(net::TransportEvent::Type::kError);
    error.error_code = error_code;
    error.during_connect = connecting;
    events_.push_back(error);
}

void LinkTransport::Write(const unsigned char* data, std::size_t length)
{
    if (line_open_ && io_.write(io_.context, data, length) < 0)
        Fail(net::kWsaConnectionReset);
}

void LinkTransport::SendFrame(int type, const unsigned char* payload, std::size_t length)
{
    pending_.seq = next_seq_;
    next_seq_ = next_seq_ == 255 ? 1 : next_seq_ + 1;
    pending_.length = eo_link_encode(type, pending_.seq, last_received_, payload, length, pending_.encoded);
    pending_.in_use = true;
    pending_.retries = 0;
    pending_.sent_at = TickCount();
    Write(pending_.encoded, pending_.length);
}

void LinkTransport::SendAck()
{
    unsigned char encoded[16];
    const std::size_t length = eo_link_encode(EO_LINK_ACK, 0, last_received_, nullptr, 0, encoded);
    Write(encoded, length);
}

void LinkTransport::Handle(const EoLinkFrame& frame)
{
    // Every frame acknowledges ours through its ack field.
    if (pending_.in_use && frame.ack == pending_.seq)
        pending_.in_use = false;
    if (frame.type == EO_LINK_ACK)
        return;
    // A sequenced frame: acknowledge it; handle it once.
    if (frame.seq == last_received_) {
        SendAck(); // a resend: our ACK was lost
        return;
    }
    last_received_ = frame.seq;
    SendAck();
    switch (frame.type) {
    case EO_LINK_HELLO_OK:
        LinkTrace("hello ok");
        if (state_ == State::kLinking) {
            state_ = State::kOpening;
            if (!pending_.in_use) {
                open_sent_ = true;
                SendFrame(EO_LINK_OPEN, nullptr, 0);
            }
        }
        break;
    case EO_LINK_OPENED:
        LinkTrace("opened: the bridge is connected to the server");
        if (state_ == State::kOpening) {
            state_ = State::kOpen;
            events_.emplace_back(net::TransportEvent::Type::kConnected);
        }
        break;
    case EO_LINK_DATA:
        // An empty DATA frame is the bridge asking for an ACK (its keepalive): nothing for the game.
        if (state_ == State::kOpen && frame.payload_length > 0) {
            net::TransportEvent data(net::TransportEvent::Type::kData);
            data.bytes.assign(reinterpret_cast<const char*>(frame.payload), frame.payload_length);
            events_.push_back(std::move(data));
            ScriptNoteData();
        }
        break;
    case EO_LINK_CLOSED: {
        const bool was_open = state_ == State::kOpen;
        ClosePort();
        if (was_open) {
            events_.emplace_back(net::TransportEvent::Type::kClosed);
        } else {
            net::TransportEvent error(net::TransportEvent::Type::kError);
            error.error_code = net::kWsaConnectionRefused;
            error.during_connect = true;
            events_.push_back(error);
        }
        break;
    }
    default:
        break;
    }
}

void LinkTransport::Flush()
{
    if (pending_.in_use || !line_open_)
        return;
    if (state_ == State::kOpening) {
        // HELLO_OK arrived while HELLO's own frame was still in flight. Once only: with OPEN acknowledged and OPENED
        // still on its way (a fast line), a second OPEN would make the bridge drop and redial the server.
        if (!open_sent_) {
            open_sent_ = true;
            SendFrame(EO_LINK_OPEN, nullptr, 0);
        }
        return;
    }
    if (state_ != State::kOpen || outgoing_.empty())
        return;
    const std::size_t length = std::min(outgoing_.size(), payload_);
    SendFrame(EO_LINK_DATA, reinterpret_cast<const unsigned char*>(outgoing_.data()), length);
    outgoing_.erase(0, length);
}

int LinkTransport::Send(const std::string& bytes)
{
    if (state_ != State::kOpen)
        return 0;
    if (direct_) {
        Write(reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size());
        return line_open_ ? static_cast<int>(bytes.size()) : 0;
    }
    outgoing_ += bytes;
    Flush();
    return static_cast<int>(bytes.size());
}

std::vector<net::TransportEvent> LinkTransport::Poll()
{
    mac_tcp_service();
    if (state_ == State::kModem) {
        PollModem();
        std::vector<net::TransportEvent> events;
        events.swap(events_);
        return events;
    }
    if (state_ == State::kDialing) {
        const short dialed = mac_tcp_poll_open(&tcp_);
        if (dialed == 1) {
            LinkTrace("tcp connected");
            mac_tcp_transport(&tcp_, &io_);
            if (direct_) {
                state_ = State::kOpen;
                events_.emplace_back(net::TransportEvent::Type::kConnected);
            } else if (modem_) {
                StartModem();
            } else {
                StartLink();
            }
        } else if (dialed < 0) {
            Fail(net::kWsaConnectionRefused);
        }
        std::vector<net::TransportEvent> events;
        events.swap(events_);
        return events;
    }
    if (direct_) {
        // The game's bytes straight from the server: no link, no frames.
        unsigned char bytes[512];
        long count = 0;
        const int chunks_per_poll = ::classic::LowResource() ? 8 : 4;
        for (int chunks = 0;
             chunks < chunks_per_poll && line_open_ && (count = io_.read(io_.context, bytes, sizeof bytes)) > 0;
             ++chunks) {
            net::TransportEvent data(net::TransportEvent::Type::kData);
            data.bytes.assign(reinterpret_cast<const char*>(bytes), static_cast<std::size_t>(count));
            events_.push_back(std::move(data));
            ScriptNoteData();
        }
        if (line_open_ && count < 0) {
            ClosePort();
            events_.emplace_back(net::TransportEvent::Type::kClosed);
        }
        std::vector<net::TransportEvent> events;
        events.swap(events_);
        return events;
    }
    if (line_open_) {
        unsigned char bytes[256];
        long count = 0;
        for (int chunks = 0; chunks < 8 && line_open_ && (count = io_.read(io_.context, bytes, sizeof bytes)) > 0;
             ++chunks) {
            for (long i = 0; i < count && line_open_; ++i)
                if (eo_link_decode_byte(&decoder_, bytes[i], &frame_))
                    Handle(frame_);
        }
        if (line_open_ && count < 0)
            Fail(net::kWsaConnectionReset);
    }
    if (line_open_ && pending_.in_use && TickCount() - pending_.sent_at >= resend_ticks_) {
        if (++pending_.retries > kMaxRetries) {
            Fail(state_ == State::kOpen ? net::kWsaConnectionReset : net::kWsaConnectionRefused);
        } else {
            pending_.sent_at = TickCount();
            Write(pending_.encoded, pending_.length);
        }
    }
    Flush();
    std::vector<net::TransportEvent> events;
    events.swap(events_);
    return events;
}

} // namespace

} // namespace verity::classic

namespace verity::net {

std::unique_ptr<Transport> Transport::Create()
{
    return std::make_unique<classic::LinkTransport>();
}

} // namespace verity::net
