// SPDX-License-Identifier: GPL-3.0-or-later
#include "keeper.h"
#include "words.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QJsonDocument>
#include <algorithm>

using namespace Qt::StringLiterals;

static const QString Bell = u"org.freedesktop.Notifications"_s, BellPath = u"/org/freedesktop/Notifications"_s;
static constexpr int MostWaiting = 256;

Keeper::Keeper(QObject *parent)
    : Keeper(Pace{}, parent)
{
}

Keeper::Keeper(const Pace &pace, QObject *parent)
    : QObject(parent)
    , m_pace(pace)
{
    m_gather.setSingleShot(true);
    m_look.setInterval(pace.look);
    m_look.setTimerType(Qt::CoarseTimer);
    connect(&m_gather, &QTimer::timeout, this, &Keeper::tell);
    connect(&m_look, &QTimer::timeout, this, [this] { m_client.fetch(); });
    connect(&m_client, &Client::changed, this, &Keeper::heard);
    connect(&m_client, &Client::blocked, this, &Keeper::knock);
    auto *engine = new QDBusServiceWatcher(QStringLiteral(APP_ID) + u".Engine"_s, QDBusConnection::systemBus(), QDBusServiceWatcher::WatchForUnregistration, this);
    connect(engine, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
        if (std::exchange(m_watching, false)) // it doesn't leave by itself while somebody watches
            QTimer::singleShot(1000, &m_client, [this] { m_client.fetch(); });
    });
}

bool Keeper::claim()
{
    auto bus = QDBusConnection::sessionBus();
    bus.connect(Bell, BellPath, Bell, u"ActionInvoked"_s, this, SLOT(pressed(uint, QString)));
    bus.connect(Bell, BellPath, Bell, u"NotificationClosed"_s, this, SLOT(closed(uint, uint)));
    if (!bus.registerObject(u"/Firewall"_s, this, QDBusConnection::ExportScriptableContents) || !bus.registerService(QStringLiteral(APP_ID)))
        return false;
    m_client.fetch();
    return true;
}

// ---- What the engine says

void Keeper::heard()
{
    const QJsonObject &state = m_client.state();
    const bool on = m_client.on();
    if (on && !m_look.isActive())
        m_look.start();
    else if (!on)
        m_look.stop();

    if (on && (m_client.trial() ? m_client.force() : m_client.confirmed()).notices && m_client.set() && !m_watching) {
        m_watching = true;
        m_client.watch([this](const QString &word) { m_watching = word == "done"_L1; });
    }
    if (m_trying && !m_client.trial()) { // the time was over: who keeps it or takes it back says so before
        m_trying = false;
        hide(Trial);
        notice(Trouble, tr("The change of the firewall went back"), tr("Nobody confirmed it in time. Everything is as it was before."), {u"default"_s, tr("Open")}, 1, -1);
    }
    // it protects, or it says so
    const QString trouble = on && !m_client.works() ? state["trouble"_L1].toString(u"unknown"_s) : QString();
    if (trouble != m_trouble) {
        m_trouble = trouble;
        if (!trouble.isEmpty())
            notice(Trouble, tr("The firewall isn't protecting"), Words::trouble(trouble), {u"default"_s, tr("Open")}, 2, 0);
        else
            hide(Trouble);
    }
    const QString said = State();
    QJsonObject still = QJsonDocument::fromJson(said.toUtf8()).object();
    still.remove("trial"_L1); // it counts
    const QString now = QString::fromUtf8(QJsonDocument(still).toJson(QJsonDocument::Compact)) + QString::number(m_client.until() / 1000);
    if (now != std::exchange(m_last, now))
        Q_EMIT Changed();
}

QString Keeper::State()
{
    const QJsonObject &state = m_client.state();
    const bool wrong = m_client.on() && !m_client.works();
    QJsonObject out{{"known"_L1, m_client.known()}, {"installed"_L1, m_client.installed()}, {"answers"_L1, !state.isEmpty()}, {"set"_L1, state["set"_L1].toBool()}, {"on"_L1, m_client.on()}, {"works"_L1, m_client.works()},
        {"said"_L1, wrong ? Words::trouble(state["trouble"_L1].toString()) : QString()}, {"count"_L1, m_count}, {"blocked"_L1, m_blocked}};
    if (m_client.trial())
        out["trial"_L1] = QJsonObject{{"left"_L1, m_client.until() - now()}, {"mine"_L1, m_client.mine()}, {"on"_L1, m_client.on()}};
    return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

// ---- What is asked of it

Client::Done Keeper::answer()
{
    if (!calledFromDBus())
        return [](const QString &) {};
    setDelayedReply(true);
    return [bus = connection(), call = message()](const QString &word) { bus.send(call.createReply(word)); };
}

QString Keeper::Turn(bool on)
{
    if (m_client.trial() && !(m_client.mine() && !on))
        return u"busy"_s;
    if (!m_client.set()) // the first time it asks which networks are home; and the rules of somebody else need a password to be read
        return u"window"_s;
    Fire::Config config = m_client.confirmed();
    config.on = on;
    apply(config, answer());
    return {};
}

QString Keeper::Keep()
{
    end(true, answer());
    return {};
}

QString Keeper::Undo()
{
    end(false, answer());
    return {};
}

void Keeper::apply(const Fire::Config &config, const Client::Done &done)
{
    if (std::exchange(m_asking, true))
        return done(u"busy"_s);
    m_client.apply(config, [this, done](const QString &word) {
        m_asking = false;
        if (word == "trial"_L1) {
            m_trying = true;
            const int stay = 20000;
            notice(Trial, tr("Does everything still work?"), tr("The firewall changed on trial. Without an answer it goes back by itself at %1.").arg(QTime::currentTime().addMSecs(stay).toString(u"HH:mm:ss"_s)),
                {u"keep"_s, tr("Keep it"), u"undo"_s, tr("Go back"), u"default"_s, tr("Open")}, 2, stay);
            m_client.fetch();
        } else if (const QString text = Words::failed(word); !text.isEmpty()) {
            notice(Trouble, tr("The firewall wasn't changed"), text, {u"default"_s, tr("Open")}, 1, -1);
        }
        done(word);
    });
}

void Keeper::end(bool keep, const Client::Done &done)
{
    const auto then = [this, done](const QString &word) {
        if (word == "done"_L1) {
            m_trying = false;
            hide(Trial);
        } else if (const QString text = Words::failed(word); !text.isEmpty() && word != "over"_L1) {
            notice(Trouble, tr("The firewall wasn't changed"), text, {u"default"_s, tr("Open")}, 1, -1);
        }
        m_client.fetch();
        done(word);
    };
    keep ? m_client.confirm(then) : m_client.revert(then);
}

// ---- Who was kept out

void Keeper::knock(bool udp, int port, const QString &from, const QString &interface)
{
    // the engine is trusted, but what it tells comes from the network
    Fire::Address address;
    if (!Fire::Address::parse(from.toStdString(), address) || port < 1 || port > 65535)
        return;
    const Port one{udp, port, QString::fromStdString(address.text()), interface};
    ++m_count;
    m_blocked = {{"port"_L1, port}, {"udp"_L1, udp}, {"from"_L1, one.from}, {"service"_L1, Words::known(udp, port)}, {"at"_L1, QDateTime::currentMSecsSinceEpoch()}};
    const qint64 told = m_told.value(one);
    if ((told && now() - told < m_pace.again) || m_waiting.size() >= MostWaiting)
        return;
    m_waiting << one;
    if (!m_gather.isActive())
        m_gather.start(int(qMax<qint64>(m_pace.gather, m_noticed ? m_noticed + m_pace.apart - now() : 0)));
}

void Keeper::tell()
{
    const QList<Port> all = std::exchange(m_waiting, {}).values();
    if (all.isEmpty() || !m_client.on())
        return;
    m_noticed = now();
    m_told.removeIf([this](const auto &it) { return now() - *it >= m_pace.again; });
    for (const Port &one : all)
        m_told.insert(one, now());
    QStringList sources, ports;
    QList<int> numbers;
    for (const Port &one : all) {
        if (!sources.contains(one.from))
            sources << one.from;
        if (!numbers.contains(one.port))
            numbers << one.port;
    }
    std::ranges::sort(numbers);
    for (const int number : std::as_const(numbers).first(qMin<qsizetype>(6, numbers.size())))
        ports << QString::number(number);
    if (numbers.size() > 6)
        ports << u"…"_s;
    const QStringList open{u"default"_s, tr("Open")};
    if (numbers.size() == 1) {
        const Port &one = all.constFirst();
        const QString what = Words::port(one.udp, one.port), who = sources.size() == 1 ? one.from : tr("%n computer(s)", nullptr, int(sources.size()));
        Doors doors;
        doors.look();
        const Door *door = doors.at(one.udp, one.port);
        const QString waits = !door ? tr("No program waits there.") : door->owner.name.isEmpty() || door->owner.key.startsWith("user:"_L1) ? tr("A program of the system waits there.") : tr("%1 waits there.").arg(door->owner.name);
        m_offered = one;
        notice(Blocked, tr("Kept out: %1").arg(what), tr("%1 wanted to connect.").arg(who) + u' ' + waits, door && sources.size() == 1 ? QStringList{u"allow"_s, tr("Let it in…")} + open : open, 1, -1);
    } else {
        notice(Blocked, sources.size() == 1 ? tr("Kept out: %1").arg(sources.constFirst()) : tr("%n computer(s) were kept out", nullptr, int(sources.size())), tr("It tried %n port(s): %1", nullptr, int(numbers.size())).arg(ports.join(u", "_s)), open, 1, -1);
    }
    Q_EMIT Changed();
}

// The smallest rule that lets it in: its service or port, where the network is of the kind it came from
void Keeper::allow(const Port &one)
{
    if (!m_client.set() || !m_client.on() || m_client.trial())
        return notice(Trouble, tr("The firewall wasn't changed"), Words::failed(m_client.trial() ? u"busy"_s : u"changed"_s), {u"default"_s, tr("Open")}, 1, -1);
    Fire::Config config = m_client.confirmed();
    Fire::Address from;
    if (!Fire::Address::parse(one.from.toStdString(), from))
        return;
    bool home = config.other;
    for (const Net &net : Doors::networks())
        if (net.interface == one.interface)
            home = config.home(net.id.toStdString());
    Fire::Rule rule;
    rule.home = home;
    rule.away = !home;
    rule.from = from.local() ? Fire::Rule::Local : Fire::Rule::Only;
    if (rule.from == Fire::Rule::Only)
        rule.only = from;
    for (const auto &service : Fire::services())
        if (rule.service.empty() && std::ranges::any_of(service.spans, [&](const Fire::Span &s) { return s.udp == one.udp && one.port >= s.first && one.port <= s.last; }))
            rule.service = service.id;
    if (rule.service.empty()) {
        (one.udp ? rule.udp : rule.tcp) = true;
        rule.first = rule.last = quint16(one.port);
    }
    config.rules.push_back(rule);
    if (config.rules.size() > Fire::MostRules || !Fire::passes(config, home, one.udp, quint16(one.port), from)) // a rule of the person blocks it: that is for the window
        return open(u"rules"_s);
    apply(config, [](const QString &) {});
}

// ---- Notices

void Keeper::notice(Kind kind, const QString &title, const QString &text, const QStringList &actions, int urgency, int stay)
{
    auto call = QDBusMessage::createMethodCall(Bell, BellPath, Bell, u"Notify"_s);
    const QVariantMap hints{{u"desktop-entry"_s, QStringLiteral(APP_ID)}, {u"urgency"_s, QVariant::fromValue(uchar(urgency))}, {u"category"_s, u"network"_s}};
    call << u"Vitro Firewall"_s << m_shown[kind] << QStringLiteral(APP_ID) << title << text.toHtmlEscaped() << actions << hints << stay;
    auto *reply = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 10000), this);
    connect(reply, &QDBusPendingCallWatcher::finished, this, [this, reply, kind] {
        const QDBusPendingReply<uint> number = *reply;
        reply->deleteLater();
        if (!number.isError())
            m_shown[kind] = number.value();
        if (kind == Trial && !m_trying) // it ended meanwhile
            hide(kind);
    });
}

void Keeper::hide(Kind kind)
{
    if (const uint shown = std::exchange(m_shown[kind], 0)) {
        auto call = QDBusMessage::createMethodCall(Bell, BellPath, Bell, u"CloseNotification"_s);
        QDBusConnection::sessionBus().asyncCall(call << shown);
    }
}

void Keeper::closed(uint shown, uint)
{
    for (uint &one : m_shown)
        if (one == shown)
            one = 0;
}

void Keeper::pressed(uint shown, const QString &action)
{
    const int kind = int(std::ranges::find(m_shown, shown) - m_shown);
    if (!shown || kind == Kinds)
        return;
    if (kind == Trial && action == "keep"_L1)
        end(true, [](const QString &) {});
    else if (kind == Trial && action == "undo"_L1)
        end(false, [](const QString &) {});
    else if (kind == Blocked && action == "allow"_L1)
        allow(m_offered);
    else
        open(kind == Blocked ? u"programs"_s : u"firewall"_s);
}

void Keeper::open(const QString &page)
{
    const QString window = QStringLiteral(APP_ID) + u".Window"_s;
    auto call = QDBusMessage::createMethodCall(window, u"/Window"_s, window, u"Show"_s);
    QDBusConnection::sessionBus().asyncCall(call << page, 30000);
}
