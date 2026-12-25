// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// An engine that says whatever a test wants, also what the real one never would
#include "rules.h"
#include "stand.h"

#include <QDBusContext>
#include <QJsonArray>

class Fake : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroFirewall.Engine")

public:
    QJsonObject state;
    QString answer = u"trial"_s;
    QStringList asked;
    Fire::Config wanted;
    bool slow = false; // a password is being typed
    QDBusMessage typing;

    static QDBusConnection bus() { return QDBusConnection::connectToBus(Stand::address(), u"fake"_s); }
    bool come()
    {
        return bus().registerObject(u"/Engine"_s, this, QDBusConnection::ExportAllContents) && bus().registerService(QStringLiteral(APP_ID) + u".Engine"_s);
    }
    static void go() { QDBusConnection::disconnectFromBus(u"fake"_s); }
    static QJsonObject on(const Fire::Config &config, const QString &trouble = {})
    {
        return {{u"details"_s, true}, {u"set"_s, true}, {u"on"_s, config.on}, {u"works"_s, config.on && trouble.isEmpty()}, {u"trouble"_s, trouble}, {u"others"_s, QJsonArray()}, {u"forwarded"_s, QJsonArray()}, {u"config"_s, QJsonDocument::fromJson(QByteArray::fromStdString(config.json())).object()}};
    }
    void say(const QJsonObject &next)
    {
        state = next;
        Q_EMIT Changed();
    }

public Q_SLOTS:
    QString State(bool ask)
    {
        if (ask)
            asked << u"State"_s;
        if (ask && slow) {
            setDelayedReply(true);
            typing = message();
            return {};
        }
        return QString::fromUtf8(QJsonDocument(state).toJson());
    }
    QString Apply(const QString &text)
    {
        asked << u"Apply"_s;
        if (!Fire::Config::parse(text.toStdString(), wanted))
            return u"wrong"_s;
        if (answer == u"trial"_s)
            state[u"trial"_s] = QJsonObject{{u"left"_s, 20000}, {u"mine"_s, true}, {u"config"_s, QJsonDocument::fromJson(text.toUtf8()).object()}};
        return answer;
    }
    QString Confirm() { return asked << u"Confirm"_s, u"done"_s; }
    QString Revert() { return asked << u"Revert"_s, u"done"_s; }
    QString Watch() { return asked << u"Watch"_s, u"done"_s; }

Q_SIGNALS:
    void Changed();
    void Blocked(bool udp, ushort port, const QString &from, const QString &interface);
};
