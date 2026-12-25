// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rules.h"

// Somebody who wanted to come in and wasn't let.
struct Knock {
    bool udp = false;
    uint16_t port = 0;
    Fire::Address from;
    int link = 0; // number of the interface
};
bool readPacket(const uint8_t *packet, size_t size, Knock &out); // the beginning of one of IP
std::vector<Knock> readLog(const uint8_t *data, size_t size); // messages of the kernel

// Hears what the rule "log group" says. The kernel keeps nothing of it, nor writes it down.
class Log
{
public:
    Log();
    ~Log();
    Log(const Log &) = delete;
    int fd() const { return m_fd; } // -1 when it can't
    std::vector<Knock> take();

private:
    int m_fd = -1;
};
