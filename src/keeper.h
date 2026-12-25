// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "client.h"
#include "doors.h"

#include <QDBusContext>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>

// Tells the desktop when the firewall doesn't work, and who it kept out. The island asks it over D-Bus.
class Keeper : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroFirewall")

public:
    struct Pace { // milliseconds
        int gather = 2000; // from the first one kept out to the notice
        int apart = 30000; // between two notices
        int again = 600000; // before the same one is told again
        int look = 600000; // whether it still works
    };
    explicit Keeper(QObject *parent = nullptr);
    explicit Keeper(const Pace &pace, QObject *parent = nullptr);
    bool claim(); // the name on the bus: there is one of it

public Q_SLOTS:
    Q_SCRIPTABLE QString State(); // in JSON
    // They answer with "trial", "done", "window" (it has to be turned on there the first time), or what is in the way
    Q_SCRIPTABLE QString Turn(bool on);
    Q_SCRIPTABLE QString Keep(); // what is on trial and was begun here
    Q_SCRIPTABLE QString Undo();

Q_SIGNALS:
    Q_SCRIPTABLE void Changed();

private Q_SLOTS:
    void pressed(uint notice, const QString &action);
    void closed(uint notice, uint why);

private:
    struct Port {
        bool udp;
        int port;
        QString from, interface;
        bool operator==(const Port &) const = default;
        friend size_t qHash(const Port &p, size_t seed = 0) { return qHashMulti(seed, p.udp, p.port, p.from); }
    };
    enum Kind { Trial, Trouble, Blocked, Kinds };
    Client::Done answer(); // to the call that is being handled, later
    void heard();
    void knock(bool udp, int port, const QString &from, const QString &interface);
    void tell(); // who was kept out
    void allow(const Port &port);
    void apply(const Fire::Config &config, const Client::Done &done);
    void end(bool keep, const Client::Done &done);
    void notice(Kind kind, const QString &title, const QString &text, const QStringList &actions, int urgency, int stay);
    void hide(Kind kind);
    void open(const QString &page);
    static qint64 now() { return Client::now(); }

    Pace m_pace;
    Client m_client;
    uint m_shown[Kinds] = {}; // the notices that are on the screen
    bool m_watching = false, m_asking = false, m_trying = false;
    QString m_trouble, m_last;
    QSet<Port> m_waiting;
    QHash<Port, qint64> m_told;
    Port m_offered{}; // what "Allow" of the notice is about
    QJsonObject m_blocked; // the last one, for the island
    int m_count = 0;
    qint64 m_noticed = 0;
    QTimer m_gather, m_look;
};
