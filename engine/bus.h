// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "guard.h"

#include <systemd/sd-bus.h>

#define NAME "io.github.jvwaldrich0.VitroFirewall"

std::vector<Fire::Link> links(sd_bus *bus); // the interfaces and the connections that NetworkManager has on them
int serve(sd_bus *bus, const Places &places); // the service, until nobody needs it for a while
int console(sd_bus *bus, const Places &places, const std::string &what); // load, back, network, unload, off, status
