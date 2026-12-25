// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QCoreApplication>
#include <QString>

// What the window and the service both call things
class Words
{
    Q_DECLARE_TR_FUNCTIONS(Words)

public:
    static QString service(const QString &id); // of the list of rules.cpp
    static QString known(bool udp, int port); // the service that usually has this port, or nothing
    static QString port(bool udp, int port); // "SSH (port 22)", "port 5000 (UDP)"
    static QString trouble(const QString &word); // why the firewall is on and doesn't protect
    static QString failed(const QString &word); // why a change wasn't made; nothing when that needs no words
};
