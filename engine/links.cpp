// SPDX-License-Identifier: GPL-2.0-or-later
#include "bus.h"

#include <algorithm>
#include <memory>

using Message = std::unique_ptr<sd_bus_message, decltype(&sd_bus_message_unref)>;

// NetworkManager isn't started for this, and isn't waited for long: at the start of the computer it isn't there yet
static Message get(sd_bus *bus, const char *path, const char *interface, const char *property, const char *type)
{
    sd_bus_message *m = nullptr, *reply = nullptr;
    if (sd_bus_message_new_method_call(bus, &m, "org.freedesktop.NetworkManager", path, "org.freedesktop.DBus.Properties", "Get") >= 0 && sd_bus_message_set_auto_start(m, 0) >= 0 && sd_bus_message_append(m, "ss", interface, property) >= 0)
        sd_bus_call(bus, m, 1500000, nullptr, &reply);
    sd_bus_message_unref(m);
    if (reply && sd_bus_message_enter_container(reply, 'v', type) < 0)
        reply = sd_bus_message_unref(reply);
    return {reply, sd_bus_message_unref};
}

static std::vector<std::string> paths(const Message &m)
{
    std::vector<std::string> out;
    const char *path = nullptr;
    if (m && sd_bus_message_enter_container(m.get(), 'a', "o") >= 0)
        while (out.size() < 64 && sd_bus_message_read(m.get(), "o", &path) > 0)
            out.push_back(path);
    return out;
}

static std::string text(const Message &m)
{
    const char *out = nullptr;
    return m && sd_bus_message_read(m.get(), "s", &out) > 0 ? out : "";
}

std::vector<Fire::Link> links(sd_bus *bus)
{
    std::vector<Fire::Link> out;
    if (!bus)
        return out;
    const std::string base = "org.freedesktop.NetworkManager";
    for (const auto &active : paths(get(bus, "/org/freedesktop/NetworkManager", base.c_str(), "ActiveConnections", "ao"))) {
        const std::string kind = base + ".Connection.Active", network = text(get(bus, active.c_str(), kind.c_str(), "Uuid", "s"));
        for (const auto &device : paths(get(bus, active.c_str(), kind.c_str(), "Devices", "ao"))) {
            // the one with the addresses: of a mobile modem it is another one
            std::string name = text(get(bus, device.c_str(), (base + ".Device").c_str(), "IpInterface", "s"));
            if (name.empty()) // it is on its way up
                name = text(get(bus, device.c_str(), (base + ".Device").c_str(), "Interface", "s"));
            const bool known = std::any_of(out.begin(), out.end(), [&](const Fire::Link &l) { return l.name == name; });
            if (Fire::nameable(name) && name != "lo" && !known)
                out.push_back({name, network});
        }
    }
    return out;
}
