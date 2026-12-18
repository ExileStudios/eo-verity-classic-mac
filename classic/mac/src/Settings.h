// The classic Mac build's own settings, in the application's 'STR#' 128 resource (rsrc/verity.r; editable with
// ResEdit), then the player's text file "Verity Settings" beside the application, whose lines override it:
//
//     baud = 57600            # the modem port's rate
//     init = AT&F             # the modem's set-up command
//     dial = ATDT5551234      # or ATDT host:port for a WiFi modem; empty: a cable to the bridge
//     handshake = hardware    # or none; empty: hardware when dialing above 9600 bps
//     port = Internal Modem   # a serial port by its name, or A (.AIn and .AOut), or list; empty: found itself
//     line = direct:host:port      # instead of the modem port: TCP (tcp: the bridge, direct: the server,
//                                  # tcpmodem: a modem's serial line carried over TCP)
//     data = data             # the game's data folder
//     sound = on              # WAV effects, overriding setup.ini
//     music = on              # map and jukebox MIDI
//     low_resource = auto     # auto, on or off for the colour builds
//
// What the platform needs that a Windows or Linux build gets from its command line or environment.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace verity::classic {

struct Settings {
    long baud = 19200;                // the modem port's rate to the bridge
    std::string data_folder = "data"; // the game's data, beside the application
    std::uint64_t exit_after_ms = 0;  // > 0: close after this long (unattended test runs)
    std::string line;                 // empty: the modem port; "tcp:host:port": the bridge over MacTCP;
                                      // "direct:host:port" or "direct": the server itself over MacTCP;
                                      // "tcpmodem:host:port": the modem's line over MacTCP (dial as usual)
    std::string modem_init;           // a Hayes modem on the modem port: its set-up command (empty: "ATZ")
    std::string dial;                 // ... and the dial command ("ATDT host:port" or a number); empty: a cable
    std::string handshake;            // "hardware" or "none"; empty: hardware when dialing above 9600 bps
    std::string port;                 // the serial port: a name in the system's list ("Internal Modem"), a drivers'
                                      // prefix ("A": .AIn and .AOut), or "list"; empty: an internal modem, else a
                                      // modem, else .AIn and .AOut (LinkTransport.cpp, ChooseSerialPort)
    std::optional<bool> sound;
    std::optional<bool> music;
    std::optional<bool> low_resource;

    std::string EndpointHost() const
    {
        if (!line.starts_with("direct:") && !line.starts_with("tcp:") && !line.starts_with("tcpmodem:"))
            return {};
        const auto start = line.find(':') + 1;
        const auto end = line.rfind(':');
        return end > start ? line.substr(start, end - start) : std::string{};
    }

    void ApplyAudio(char& effects, char& tunes) const
    {
        if (sound)
            effects = *sound;
        if (music)
            tunes = *music;
    }
};

// Read once: the resource, then the settings file; the defaults above where an item is missing or empty.
const Settings& LineSettings();

} // namespace verity::classic
