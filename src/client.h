// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "rules.h"

#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <functional>

// Speaks to the engine, on the system bus. It isn't installed, it can't be asked, or it says what is in force: only the engine knows.
class Client : public QObject
{
    Q_OBJECT

public:
    explicit Client(QObject *parent = nullptr);
    static inline QString program = QStringLiteral(ENGINE_DIR "/waldrich-firewall-engine"); // another one only in a test
    using Done = std::function<void(const QString &)>; // "trial", "done", or what is in the way

    bool known() const { return m_known; } // it was asked, and answered or isn't there
    bool installed() const { return m_installed; }
    const QJsonObject &state() const { return m_state; }
    bool works() const { return m_state[QLatin1String("works")].toBool(); }
    bool on() const { return m_state[QLatin1String("on")].toBool(); }
    bool set() const { return m_confirmed; }
    const Fire::Config &confirmed() const { return m_config; } // or what one begins with
    const Fire::Config &force() const { return m_force; } // the one on trial, or the confirmed one
    bool trial() const { return m_until > now(); }
    bool mine() const { return trial() && m_mine; }
    qint64 until() const { return m_until; }
    static qint64 now(); // milliseconds, the clock that goes on in sleep

    void fetch(bool ask = false); // ask: with the password of an administrator, when the rules are of somebody else
    void apply(Fire::Config config, const Done &done);
    void confirm(const Done &done) { call("Confirm", {}, 20000, done); }
    void revert(const Done &done) { call("Revert", {}, 20000, done); }
    void watch(const Done &done) { call("Watch", {}, 20000, done); }

Q_SIGNALS:
    void changed();
    void blocked(bool udp, int port, const QString &from, const QString &interface);

private Q_SLOTS:
    void hear(bool udp, ushort port, const QString &from, const QString &interface) { Q_EMIT blocked(udp, port, from, interface); }
    void renew() // somebody changed the rules: what was lent isn't true any more
    {
        m_lent = false;
        fetch();
    }

private:
    void call(const char *method, const QVariantList &arguments, int wait, const Done &done);
    void take(const QJsonObject &state);

    QJsonObject m_state;
    Fire::Config m_config = Fire::Config::usual(), m_force = m_config;
    bool m_lent = false; // the details came with a password; without it they aren't told again
    QTimer m_over;
    qint64 m_until = 0;
    bool m_known = false, m_installed = false, m_confirmed = false, m_mine = false;
    int m_round = 0;
};
