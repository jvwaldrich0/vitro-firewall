// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "kernel.h"
#include "programs.h"
#include "rules.h"

// What waits on this computer for somebody to connect, in which networks it is, and who is connected now
struct Net {
    int link = 0;
    QString interface, id, name; // of the connection of NetworkManager; without it there are none
    bool wifi = false, open = false, tunnel = false; // open: without a password
    bool operator==(const Net &) const = default;
};
struct Door {
    enum Where { Self, Inside, Outside };
    bool udp = false;
    int port = 0;
    Owner owner;
    Where where = Self;
    bool temporary = false; // UDP that waits for an answer to what it sent
    QList<int> links; // only through these interfaces; none is all of them
};
struct Use {
    int port = 0, link = 0;
    Ip from;
};

class Doors
{
public:
    void look(); // reads it all; nothing is sent to the network
    static QList<Net> networks();
    static QString nameOf(const QString &id); // of a connection that isn't in use

    QList<Net> nets;
    QList<Door> doors;
    QList<Use> uses; // connections that others began
    bool listens(bool udp, int port) const;
    const Door *at(bool udp, int port) const;
    Fire::Reach reach(const Door &door, const Fire::Config &config) const; // in the networks of now
    bool home(int link, const Fire::Config &config) const;

private:
    Programs m_programs;
};
