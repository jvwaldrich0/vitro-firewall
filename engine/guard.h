// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rules.h"

#include <functional>
#include <optional>

struct Places { // the same in every installation; only the tests have others
    std::string etc = "/etc/waldrich-firewall", run = "/run/waldrich-firewall";
    int trial = 20; // seconds, and the same in waldrich-firewall-back.timer
    int idle = 15;
};

// What is in force, and what was confirmed.
// /etc/waldrich-firewall/rules.json is what the person confirmed: it is what counts after a trial, a crash and a restart.
// A trial is only in /run, which a restart empties. Whoever ends one, however late, loads what /etc says.
class Guard
{
public:
    using Links = std::function<std::vector<Fire::Link>()>;
    Guard(Places places, Links links) : m_places(std::move(places)), m_links(std::move(links)) {}

    class Lock // one at a time. It isn't waited for longer than a moment: a program that hangs must not keep a trial alive
    {
    public:
        explicit Lock(const Guard &guard, int seconds = 3);
        ~Lock();
        Lock(const Lock &) = delete;

    private:
        int m_fd;
    };

    enum Written { Nothing, Good, Wrong };
    Written confirmed(Fire::Config &out) const; // Wrong: it is there, but it can't be trusted
    bool confirm(const Fire::Config &config) const;

    struct Trial {
        Fire::Config config;
        std::string sender; // the connection to the bus that began it
        int64_t user = -1, until = 0; // milliseconds of the clock that goes on in sleep
        int64_t left() const;
    };
    std::optional<Trial> trial() const; // the one that runs
    bool begin(const Trial &trial) const;
    void forget() const;
    bool begun() const; // there is one, maybe over but not put back

    bool load(const Fire::Config &config, std::string *trouble = nullptr) const; // or takes the table away when it is off
    bool restore(std::string *trouble = nullptr) const; // what was confirmed. False: not that, see "trouble"
    void network() const; // the interfaces have changed

    enum Force { Absent, Ours, Altered };
    Force force() const;
    bool quiet() const; // loaded without the notices, because the kernel couldn't

private:
    bool write(const std::string &folder, const char *name, const std::string &text) const;
    static Written read(const std::string &path, std::string &out);
    Places m_places;
    Links m_links;
};

int64_t awake(); // milliseconds since the start of the computer, sleep too
