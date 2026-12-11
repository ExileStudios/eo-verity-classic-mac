/*
 * verity.r - the classic Mac client's resources: its memory partition and its settings.
 */
#include "Types.r"

/* The partition the Finder (or MultiFinder) gives the client. docs/DEVIATIONS.md, "Memory", has where it goes. System
 * 6 without MultiFinder ignores SIZE and gives the application all free memory. */
#ifndef VERITY_PARTITION_KB
#define VERITY_PARTITION_KB 6144
#endif
#ifndef VERITY_MINIMUM_KB
#define VERITY_MINIMUM_KB 3072
#endif
resource 'SIZE' (-1) {
    dontSaveScreen,
    acceptSuspendResumeEvents,
    enableOptionSwitch,
    canBackground,
    multiFinderAware,
    backgroundAndForeground,
    dontGetFrontClicks,
    ignoreChildDiedEvents,
    is32BitCompatible,
    reserved, reserved, reserved, reserved, reserved, reserved, reserved,
    VERITY_PARTITION_KB * 1024,
    VERITY_MINIMUM_KB * 1024
};

/* Settings (src/Settings.h), editable with ResEdit: the modem port's rate to the bridge, the data folder beside the
 * application, and for unattended test runs a time after which the client closes (empty: never). A text file
 * "Verity Settings" beside the application overrides them (src/Settings.h). */
#ifndef VERITY_BAUD
#define VERITY_BAUD "19200"
#endif
#ifndef VERITY_DATA_FOLDER
#define VERITY_DATA_FOLDER "data"
#endif
#ifndef VERITY_EXIT_AFTER_MS
#define VERITY_EXIT_AFTER_MS ""
#endif
/* The line: empty for the modem port, "tcp:a.b.c.d:port" for the bridge's --listen through MacTCP, or
 * "direct:a.b.c.d:port" for the server itself (no bridge). */
#ifndef VERITY_LINE
#define VERITY_LINE ""
#endif
/* A Hayes modem on the modem port: its set-up command (empty: "ATZ"), and the dial command, "ATDT" and a phone number,
 * or a host:port for a WiFi modem. With no dial command the port is a cable to the bridge. */
#ifndef VERITY_MODEM_INIT
#define VERITY_MODEM_INIT ""
#endif
#ifndef VERITY_DIAL
#define VERITY_DIAL ""
#endif
/* The modem port's handshaking: "hardware" (CTS), "none", or empty: hardware when dialing above 9600 bps. */
#ifndef VERITY_HANDSHAKE
#define VERITY_HANDSHAKE ""
#endif
resource 'STR#' (128, "Settings") {
    {
        VERITY_BAUD;
        VERITY_DATA_FOLDER;
        VERITY_EXIT_AFTER_MS;
        VERITY_LINE;
        VERITY_MODEM_INIT;
        VERITY_DIAL;
        VERITY_HANDSHAKE
    }
};
