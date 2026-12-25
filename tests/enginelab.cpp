// SPDX-License-Identifier: GPL-2.0-or-later
// The engine as the tests start it: without being root, with the folders, the bus and the short trial of the test. It refuses to
// work in the network of the computer: whoever starts it says which one that is.
#include "bus.h"

#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

int main(int argc, char *argv[])
{
    const auto from = [](const char *name) { const char *value = getenv(name); return std::string(value ? value : ""); };
    struct stat info{};
    if (argc != 2 || from("LAB_OUTSIDE").empty() || stat("/proc/self/ns/net", &info) != 0 || std::to_string(info.st_ino) == from("LAB_OUTSIDE"))
        return 9;
    umask(077);
    Places places{from("LAB") + "/etc", from("LAB") + "/run", atoi(from("LAB_TRIAL").c_str()), atoi(from("LAB_IDLE").c_str())};
    sd_bus *bus = nullptr;
    if (sd_bus_new(&bus) < 0 || sd_bus_set_address(bus, from("LAB_BUS").c_str()) < 0 || sd_bus_set_bus_client(bus, 1) < 0 || sd_bus_start(bus) < 0)
        bus = sd_bus_unref(bus);
    const int code = !strcmp(argv[1], "serve") ? serve(bus, places) : console(bus, places, argv[1]);
    sd_bus_flush_close_unref(bus);
    return code;
}
