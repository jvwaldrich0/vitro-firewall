// SPDX-License-Identifier: GPL-2.0-or-later
// The part of Waldrich Firewall that runs as root. systemd starts it, never the window: "serve" is a service on the system bus that
// takes a configuration (numbers, addresses, names of a list), checks it, asks polkit, and writes the rules itself. No path,
// command or text of anybody reaches nftables.
#include "bus.h"

#include <cerrno>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

int main(int argc, char *argv[])
{
    clearenv();
    umask(077);
    const std::string what = argc == 2 ? argv[1] : "";
    bool known = what == "serve";
    for (const char *one : {"load", "back", "network", "unload", "off", "status"})
        known |= what == one;
    if (!known) {
        fputs("usage: waldrich-firewall-engine status | off\n", stderr);
        return 2;
    }
    if (geteuid() != 0 || getuid() != 0) {
        fputs("waldrich-firewall-engine runs as root: systemd starts it.\n", stderr);
        return 1;
    }
    const Places places;
    if (chdir("/") != 0 || (mkdir(places.run.c_str(), 0700) != 0 && errno != EEXIST))
        return 1;
    sd_bus *bus = nullptr;
    const int r = sd_bus_open_system(&bus); // when the computer starts there may be none yet
    int code = 1;
    if (what != "serve")
        code = console(r < 0 ? nullptr : bus, places, what);
    else if (r < 0)
        fprintf(stderr, "waldrich-firewall-engine: no system bus: %s\n", strerror(-r));
    else
        code = serve(bus, places);
    sd_bus_flush_close_unref(bus);
    return code;
}
