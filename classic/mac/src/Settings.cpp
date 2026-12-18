#include "Settings.h"

#include "MacSystem.h"

#include <TextUtils.h>

#include <cstdio>
#include <cstdlib>

namespace verity::classic {

namespace {

constexpr short kSettingsId = 128;
enum : short { kBaud = 1, kDataFolder = 2, kExitAfterMs = 3, kLine = 4, kModemInit = 5, kDial = 6, kHandshake = 7 };

// The player's own settings: a text file beside the application, one "name = value" a line (# starts a comment).
constexpr const char* kSettingsFile = "Verity Settings";

std::string Item(short index)
{
    Str255 text;
    text[0] = 0;
    GetIndString(text, kSettingsId, index);
    return std::string(reinterpret_cast<const char*>(text + 1), text[0]);
}

std::string Trim(const std::string& text)
{
    const std::size_t first = text.find_first_not_of(" \t");
    if (first == std::string::npos)
        return std::string();
    return text.substr(first, text.find_last_not_of(" \t") + 1 - first);
}

std::string Lower(std::string text)
{
    for (char& c : text)
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
    return text;
}

void Apply(Settings& settings, const std::string& name, const std::string& value)
{
    if (name == "baud") {
        if (!value.empty())
            settings.baud = std::strtol(value.c_str(), nullptr, 10);
    } else if (name == "data") {
        if (!value.empty())
            settings.data_folder = value;
    } else if (name == "line") {
        settings.line = value;
    } else if (name == "init") {
        settings.modem_init = value;
    } else if (name == "dial") {
        settings.dial = value;
    } else if (name == "handshake") {
        settings.handshake = value;
    } else if (name == "port") {
        settings.port = value;
    } else if (name == "low_resource") {
        const auto flag = Lower(value);
        if (flag == "auto")
            settings.low_resource.reset();
        else if (flag == "on" || flag == "off")
            settings.low_resource = flag == "on";
        else
            StopWithAlert("In Verity Settings, set low_resource to auto, on or off.");
    } else if (name == "sound" || name == "music") {
        const auto flag = Lower(value);
        if (flag != "on" && flag != "off")
            StopWithAlert("In Verity Settings, set " + name + " to on or off.");
        (name == "sound" ? settings.sound : settings.music) = flag == "on";
    }
}

// The file's lines end in CR (a Mac editor's), LF or CR LF.
void ReadFile(Settings& settings)
{
    std::FILE* file = std::fopen(kSettingsFile, "r");
    if (file == nullptr)
        return;
    std::string line;
    int c;
    do {
        c = std::fgetc(file);
        if (c != EOF && c != '\r' && c != '\n') {
            line += static_cast<char>(c);
            continue;
        }
        const std::size_t hash = line.find('#');
        if (hash != std::string::npos)
            line.erase(hash);
        const std::size_t equals = line.find('=');
        if (equals != std::string::npos)
            Apply(settings, Lower(Trim(line.substr(0, equals))), Trim(line.substr(equals + 1)));
        line.clear();
    } while (c != EOF);
    std::fclose(file);
}

Settings Read()
{
    Settings settings;
    const std::string baud = Item(kBaud);
    if (!baud.empty())
        settings.baud = std::strtol(baud.c_str(), nullptr, 10);
    const std::string folder = Item(kDataFolder);
    if (!folder.empty())
        settings.data_folder = folder;
    const std::string exit_after = Item(kExitAfterMs);
    if (!exit_after.empty())
        settings.exit_after_ms = std::strtoull(exit_after.c_str(), nullptr, 10);
    settings.line = Item(kLine);
    settings.modem_init = Item(kModemInit);
    settings.dial = Item(kDial);
    settings.handshake = Item(kHandshake);
    ReadFile(settings);
    return settings;
}

} // namespace

const Settings& LineSettings()
{
    static const Settings settings = Read();
    return settings;
}

} // namespace verity::classic
