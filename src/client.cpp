// SPDX-License-Identifier: GPL-3.0-or-later
#include "client.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QJsonDocument>
#include <algorithm>
#include <time.h>

using namespace Qt::StringLiterals;

static const QString Name = QStringLiteral(APP_ID) + u".Engine"_s, Path = u"/Engine"_s;

qint64 Client::now()
{
    timespec now{};
    clock_gettime(CLOCK_BOOTTIME, &now);
    return qint64(now.tv_sec) * 1000 + now.tv_nsec / 1000000;
}

Client::Client(QObject *parent)
    : QObject(parent)
{
    auto bus = QDBusConnection::systemBus();
    bus.connect(Name, Path, Name, u"Changed"_s, this, SLOT(renew()));
    bus.connect(Name, Path, Name, u"Blocked"_s, this, SLOT(hear(bool, ushort, QString, QString)));
    m_over.setSingleShot(true);
    connect(&m_over, &QTimer::timeout, this, [this] { fetch(); }); // who ends a trial doesn't tell
}

void Client::call(const char *method, const QVariantList &arguments, int wait, const Done &done)
{
    auto message = QDBusMessage::createMethodCall(Name, Path, Name, QLatin1String(method));
    message.setArguments(arguments);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message, wait), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, done] {
        watcher->deleteLater();
        const QDBusPendingReply<QString> reply = *watcher;
        done(reply.isError() ? u"engine"_s : reply.value());
    });
}

void Client::fetch(bool ask)
{
    auto message = QDBusMessage::createMethodCall(Name, Path, Name, u"State"_s);
    message << ask;
    const int round = ++m_round;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message, ask ? 600000 : 20000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, round, ask] {
        watcher->deleteLater();
        const QDBusPendingReply<QString> reply = *watcher;
        if (round != m_round && (!ask || reply.isError())) // a later question is on its way. A password takes longer than that
            return;
        m_known = true;
        m_installed = !reply.isError() || QFile::exists(program);
        if (ask)
            m_lent = true;
        take(reply.isError() ? QJsonObject() : QJsonDocument::fromJson(reply.value().toUtf8()).object());
    });
}

void Client::take(const QJsonObject &state)
{
    if (m_lent && !state["details"_L1].toBool() && m_state["details"_L1].toBool() && std::ranges::all_of(std::initializer_list<QLatin1StringView>{"set"_L1, "on"_L1, "works"_L1}, [&](auto name) { return state[name] == m_state[name]; })) {
        Q_EMIT changed();
        return;
    }
    m_lent = m_lent && state["details"_L1].toBool();
    m_state = state;
    Fire::Config config;
    m_confirmed = state.contains("config"_L1) && Fire::Config::parse(QJsonDocument(state["config"_L1].toObject()).toJson(QJsonDocument::Compact).toStdString(), config);
    m_config = m_confirmed ? config : Fire::Config::usual();
    const QJsonObject trial = state["trial"_L1].toObject();
    const qint64 left = trial["left"_L1].toInteger();
    m_force = m_config;
    if (trial.contains("config"_L1) && Fire::Config::parse(QJsonDocument(trial["config"_L1].toObject()).toJson(QJsonDocument::Compact).toStdString(), config))
        m_force = config;
    m_until = left > 0 ? now() + left : 0;
    m_mine = trial["mine"_L1].toBool();
    if (left > 0)
        m_over.start(int(qMin<qint64>(left, 60000)) + 700);
    else
        m_over.stop();
    Q_EMIT changed();
}

void Client::apply(Fire::Config config, const Done &done)
{
    config.revision = m_config.revision;
    // a person types a password meanwhile. If it takes longer than this, the trial is still seen in the state
    call("Apply", {QString::fromStdString(config.json())}, 600000, [this, done](const QString &word) {
        if (word != "trial"_L1) // that one says so itself
            fetch();
        done(word);
    });
}
