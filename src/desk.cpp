// SPDX-License-Identifier: GPL-3.0-or-later
#include "desk.h"
#include "text.h"
#include "words.h"

#include <QClipboard>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QtConcurrentRun>
#include <algorithm>

using namespace Qt::StringLiterals;

// What the person chose, without what the engine counts
static std::string plain(Fire::Config config)
{
    config.on = false;
    config.revision = 0;
    config.owner = -1;
    return config.json();
}

Desk::Desk(QObject *parent)
    : QObject(parent)
{
    connect(&m_client, &Client::changed, this, &Desk::heard);
    m_poll.setInterval(5000); // somebody else may take the rules away
    connect(&m_poll, &QTimer::timeout, this, [this] { m_client.fetch(); });
    m_look.setInterval(3000);
    connect(&m_look, &QTimer::timeout, this, &Desk::look);
    m_second.setInterval(200);
    connect(&m_second, &QTimer::timeout, this, &Desk::counted);
    heard();
}

Desk::~Desk() = default;

void Desk::setWatched(bool watched)
{
    if (watched == m_watched)
        return;
    m_watched = watched;
    if (watched) {
        refresh();
        m_poll.start();
        m_look.start();
    } else {
        m_poll.stop();
        m_look.stop();
    }
    Q_EMIT changed();
}

void Desk::refresh()
{
    m_client.fetch();
    look();
}

void Desk::setPage(const QString &page)
{
    if (page == m_page)
        return;
    m_page = page;
    m_words.clear();
    list();
    Q_EMIT changed();
}

void Desk::setWords(const QString &words)
{
    if (words == m_words)
        return;
    m_words = words.left(100);
    list();
    Q_EMIT changed();
}

// ---- The firewall as it is

void Desk::heard()
{
    const QJsonObject &state = m_client.state();
    const bool details = state["details"_L1].toBool(), set = state["set"_L1].toBool();
    if (!m_dirty && !m_busy)
        m_draft = m_client.trial() ? m_client.force() : m_client.confirmed();
    m_dirty = m_dirty && plain(m_draft) != plain(m_client.confirmed());
    QStringList others;
    for (const auto &one : state["others"_L1].toArray())
        others << Text::name(one.toString().toUtf8(), 60);
    const bool answers = !state.isEmpty();
    m_now = {{u"known"_s, m_client.known()}, {u"installed"_s, m_client.installed()}, {u"answers"_s, answers}, {u"set"_s, set}, {u"on"_s, m_client.on()}, {u"works"_s, m_client.works()},
        {u"trouble"_s, state["trouble"_L1].toString()}, {u"said"_s, m_client.installed() && !answers ? Words::trouble({}) : !state["trouble"_L1].toString().isEmpty() ? Words::trouble(state["trouble"_L1].toString()) : QString()},
        {u"foreign"_s, set && !details}, {u"others"_s, others}, {u"trial"_s, m_client.trial()}, {u"mine"_s, m_client.mine()}, {u"forwarded"_s, state["forwarded"_L1].toArray().size()}};
    if (m_client.trial() && !m_second.isActive())
        m_second.start();
    else if (!m_client.trial())
        m_second.stop();
    if (m_trying && !m_client.trial()) {
        m_trying = false;
        Q_EMIT over();
    }
    show();
    Q_EMIT counted();
}

void Desk::look()
{
    if (std::exchange(m_looking, true)) {
        m_again = true;
        return;
    }
    QStringList saved;
    for (const auto &network : m_draft.networks)
        saved << QString::fromStdString(network.id);
    QtConcurrent::run([seen = m_seen, saved]() mutable { // /proc and NetworkManager may take a while
        seen.doors.look();
        for (const QString &id : saved)
            if (!seen.names.contains(id) && std::ranges::none_of(seen.doors.nets, [&](const Net &n) { return n.id == id; }))
                seen.names[id] = Doors::nameOf(id);
        for (const Net &net : std::as_const(seen.doors.nets))
            seen.names[net.id] = net.name;
        return seen;
    }).then(this, [this](const Seen &seen) {
        m_looking = false;
        m_seen = seen;
        show();
        if (std::exchange(m_again, false))
            look();
    });
}

void Desk::show()
{
    m_nets.clear();
    for (const Net &net : std::as_const(m_seen.doors.nets))
        m_nets << QVariantMap{{u"id"_s, net.id}, {u"name"_s, net.name}, {u"interface"_s, net.interface}, {u"wifi"_s, net.wifi}, {u"open"_s, net.open}, {u"tunnel"_s, net.tunnel}, {u"here"_s, true}, {u"home"_s, m_draft.home(net.id.toStdString())},
            {u"chosen"_s, std::ranges::any_of(m_draft.networks, [&](const Fire::Network &n) { return n.id == net.id.toStdString(); })}};
    for (const auto &network : m_draft.networks) {
        const QString id = QString::fromStdString(network.id);
        if (std::ranges::none_of(m_seen.doors.nets, [&](const Net &n) { return n.id == id; }))
            m_nets << QVariantMap{{u"id"_s, id}, {u"name"_s, m_seen.names.value(id)}, {u"interface"_s, QString()}, {u"wifi"_s, false}, {u"open"_s, false}, {u"tunnel"_s, false}, {u"here"_s, false}, {u"home"_s, network.home}, {u"chosen"_s, true}};
    }
    list();
    Q_EMIT changed();
}

void Desk::list()
{
    const auto &nets = m_seen.doors.nets;
    // the rules of the draft
    QVariantList rules;
    for (int i = 0; i < int(m_draft.rules.size()); ++i) {
        const Fire::Rule &rule = m_draft.rules[size_t(i)];
        const bool known = !rule.service.empty();
        const QString ports = rule.first == rule.last ? QString::number(rule.first) : u"%1-%2"_s.arg(rule.first).arg(rule.last);
        QStringList spans;
        for (const auto &span : rule.spans())
            spans << (span.first == span.last ? QString::number(span.first) : u"%1–%2"_s.arg(span.first).arg(span.last)) + (span.udp ? u" UDP"_s : u" TCP"_s);
        const QString name = known ? Words::service(QString::fromStdString(rule.service)) : rule.first == rule.last ? Words::port(!rule.tcp, rule.first) : tr("ports %1 to %2").arg(rule.first).arg(rule.last);
        const bool waits = !rule.out && std::ranges::any_of(m_seen.doors.doors, [&](const Door &d) { return d.where == Door::Outside && !d.temporary && rule.about(d.udp, quint16(d.port)); });
        rules << QVariantMap{{u"index"_s, i}, {u"name"_s, name}, {u"spans"_s, spans.join(u", "_s)}, {u"service"_s, QString::fromStdString(rule.service)}, {u"ports"_s, known ? QString() : ports}, {u"tcp"_s, rule.tcp}, {u"udp"_s, rule.udp}, {u"out"_s, rule.out}, {u"allow"_s, rule.allow}, {u"home"_s, rule.home}, {u"away"_s, rule.away},
            {u"from"_s, rule.from == Fire::Rule::Anywhere ? u"any"_s : rule.from == Fire::Rule::Local ? u"local"_s : u"only"_s}, {u"address"_s, rule.from == Fire::Rule::Only ? QString::fromStdString(rule.only.text()) : QString()}, {u"waits"_s, waits}};
    }
    m_rules.set(rules);

    // what waits, with the rules that are in force
    const bool on = m_client.on(), told = m_client.state()["details"_L1].toBool() || !m_client.state()["set"_L1].toBool(), broken = on && m_client.state()["trouble"_L1].toString() != "quiet"_L1 && !m_client.works();
    const Fire::Config &force = m_client.force();
    QVariantList lines;
    int open = 0, kept = 0;
    const auto forwarded = m_client.state()["forwarded"_L1].toArray();
    static const QStringList order{u"unknown"_s, u"open"_s, u"docker"_s, u"kept"_s, u"inside"_s, u"self"_s, u"temporary"_s};
    for (const Door &door : std::as_const(m_seen.doors.doors)) {
        const bool docker = std::ranges::any_of(forwarded, [&](const auto &one) { return one["udp"_L1].toBool() == door.udp && one["first"_L1].toInt() <= door.port && one["last"_L1].toInt() >= door.port; });
        const auto reach = m_seen.doors.reach(door, force);
        QString group = door.where == Door::Self ? u"self"_s : door.where == Door::Inside ? u"inside"_s : door.temporary ? u"temporary"_s : docker ? u"docker"_s : on && !told ? u"unknown"_s : !on || broken || reach != Fire::Nobody ? u"open"_s : u"kept"_s;
        open += group == "open"_L1 || group == "docker"_L1;
        kept += group == "kept"_L1;
        const QString who = !on || broken || docker || reach == Fire::Everybody ? u"all"_s : reach == Fire::LocalOnes ? u"local"_s : reach == Fire::Some ? u"some"_s : u"none"_s;
        const QString service = Words::known(door.udp, door.port);
        if (!m_words.trimmed().isEmpty()) {
            const QString words = m_words.trimmed();
            if (QString::number(door.port) != words && !door.owner.name.contains(words, Qt::CaseInsensitive) && !service.contains(words, Qt::CaseInsensitive) && !door.owner.process.contains(words, Qt::CaseInsensitive))
                continue;
        }
        lines << QVariantMap{{u"key"_s, u"%1/%2/%3"_s.arg(door.udp).arg(door.port).arg(door.owner.key)}, {u"port"_s, door.port}, {u"udp"_s, door.udp}, {u"service"_s, service}, {u"program"_s, door.owner.key}, {u"name"_s, door.owner.name}, {u"icon"_s, door.owner.icon}, {u"process"_s, door.owner.process}, {u"pid"_s, door.owner.pid}, {u"group"_s, group}, {u"who"_s, who}};
    }
    std::ranges::sort(lines, [](const QVariant &a, const QVariant &b) {
        const auto rank = [](const QVariant &v) { const auto m = v.toMap(); return std::tuple(order.indexOf(m[u"group"_s].toString()), m[u"port"_s].toInt(), m[u"udp"_s].toBool(), m[u"program"_s].toString()); };
        return rank(a) < rank(b);
    });
    m_programs.set(lines);
    m_found = {{u"open"_s, open}, {u"kept"_s, kept}, {u"nets"_s, nets.size()}};
}

// ---- The draft

QVariantMap Desk::draft() const
{
    return {{u"other"_s, m_draft.other}, {u"homeOpen"_s, m_draft.homeOpen}, {u"awayOpen"_s, m_draft.awayOpen}, {u"outOpen"_s, m_draft.outOpen}, {u"inside"_s, m_draft.inside}, {u"notices"_s, m_draft.notices}};
}

void Desk::edited()
{
    m_dirty = plain(m_draft) != plain(m_client.confirmed());
    show();
}

void Desk::discard()
{
    m_draft = m_client.confirmed();
    edited();
}

void Desk::choose(const QString &name, bool on)
{
    bool *const one = name == "other"_L1 ? &m_draft.other : name == "homeOpen"_L1 ? &m_draft.homeOpen : name == "awayOpen"_L1 ? &m_draft.awayOpen : name == "outOpen"_L1 ? &m_draft.outOpen : name == "inside"_L1 ? &m_draft.inside : name == "notices"_L1 ? &m_draft.notices : nullptr;
    if (!one)
        return;
    *one = on;
    edited();
}

void Desk::setNetwork(const QString &id, bool home)
{
    const std::string key = id.toStdString();
    const auto it = std::ranges::find(m_draft.networks, key, &Fire::Network::id);
    if (it != m_draft.networks.end())
        it->home = home;
    else if (m_draft.networks.size() < Fire::MostNetworks)
        m_draft.networks.push_back({key, home});
    edited();
}

QVariantMap Desk::blank(bool udp, int port) const
{
    QString service;
    for (const auto &one : Fire::services())
        if (service.isEmpty() && std::ranges::any_of(one.spans, [&](const Fire::Span &s) { return s.udp == udp && port >= s.first && port <= s.last; }))
            service = QString::fromLatin1(one.id);
    bool home = m_seen.doors.nets.isEmpty(), away = false;
    for (const Net &net : m_seen.doors.nets)
        (m_draft.home(net.id.toStdString()) ? home : away) = true;
    return {{u"index"_s, -1}, {u"service"_s, service}, {u"ports"_s, port && service.isEmpty() ? QString::number(port) : QString()}, {u"tcp"_s, !udp}, {u"udp"_s, udp}, {u"out"_s, false}, {u"allow"_s, true}, {u"home"_s, home}, {u"away"_s, away && !home}, {u"from"_s, u"local"_s}, {u"address"_s, QString()}};
}

QVariantList Desk::services() const
{
    QVariantList out;
    for (const auto &service : Fire::services()) {
        QStringList spans;
        for (const auto &span : service.spans)
            spans << (span.first == span.last ? QString::number(span.first) : u"%1–%2"_s.arg(span.first).arg(span.last)) + (span.udp ? u" UDP"_s : u" TCP"_s);
        out << QVariantMap{{u"id"_s, QString::fromLatin1(service.id)}, {u"name"_s, Words::service(QString::fromLatin1(service.id))}, {u"spans"_s, spans.join(u", "_s)}};
    }
    std::ranges::sort(out, [](const QVariant &a, const QVariant &b) { return a.toMap()[u"name"_s].toString().localeAwareCompare(b.toMap()[u"name"_s].toString()) < 0; });
    return out;
}

QString Desk::save(int index, const QVariantMap &map)
{
    Fire::Rule rule;
    rule.out = map[u"out"_s].toBool();
    rule.allow = map[u"allow"_s].toBool();
    rule.home = map[u"home"_s].toBool();
    rule.away = map[u"away"_s].toBool();
    rule.service = map[u"service"_s].toString().toStdString();
    if (!rule.home && !rule.away)
        return u"networks"_s;
    if (rule.service.empty()) {
        static const QRegularExpression form(u"^\\s*([0-9]{1,5})\\s*(?:[-–:]\\s*([0-9]{1,5})\\s*)?$"_s);
        const auto match = form.match(map[u"ports"_s].toString());
        const int first = match.captured(1).toInt(), last = match.captured(2).isEmpty() ? first : match.captured(2).toInt();
        rule.tcp = map[u"tcp"_s].toBool();
        rule.udp = map[u"udp"_s].toBool();
        if (!match.hasMatch() || first < 1 || last < first || last > 65535 || (!rule.tcp && !rule.udp))
            return u"ports"_s;
        rule.first = quint16(first);
        rule.last = quint16(last);
    }
    const QString from = map[u"from"_s].toString();
    rule.from = from == "any"_L1 ? Fire::Rule::Anywhere : from == "local"_L1 ? Fire::Rule::Local : Fire::Rule::Only;
    if (rule.from == Fire::Rule::Only && !Fire::Address::parse(map[u"address"_s].toString().trimmed().toStdString(), rule.only))
        return u"address"_s;
    Fire::Config next = m_draft;
    if (index >= 0 && index < int(next.rules.size()))
        next.rules[size_t(index)] = rule;
    else if (std::ranges::find(next.rules, rule) == next.rules.end())
        next.rules.push_back(rule);
    Fire::Config read;
    if (!Fire::Config::parse(next.json(), read)) // the engine would say the same
        return next.rules.size() > Fire::MostRules ? u"many"_s : u"ports"_s;
    m_draft = next;
    edited();
    return {};
}

void Desk::remove(int index)
{
    if (index < 0 || index >= int(m_draft.rules.size()))
        return;
    m_draft.rules.erase(m_draft.rules.begin() + index);
    edited();
}

static bool only(const Fire::Rule &rule, bool udp, int port) // about this port and nothing else
{
    const auto spans = rule.spans();
    return !rule.out && spans.size() == 1 && spans[0].udp == udp && spans[0].first == port && spans[0].last == port;
}

bool Desk::open(bool udp, int port)
{
    const auto reached = [&] {
        const Door *door = m_seen.doors.at(udp, port);
        return door && m_seen.doors.reach(*door, m_draft) != Fire::Nobody;
    };
    if (std::erase_if(m_draft.rules, [&](const Fire::Rule &rule) { return !rule.allow && only(rule, udp, port); }))
        edited();
    return reached();
}

void Desk::shut(bool udp, int port)
{
    std::erase_if(m_draft.rules, [&](const Fire::Rule &rule) { return rule.allow && only(rule, udp, port); });
    const auto still = [&](bool home) { return Fire::reach(m_draft, home, udp, quint16(port)) != Fire::Nobody; };
    if (still(true) || still(false)) { // another rule lets it in, with other ports
        Fire::Rule rule;
        rule.allow = false;
        rule.home = rule.away = true;
        rule.from = Fire::Rule::Anywhere;
        (udp ? rule.udp : rule.tcp) = true;
        rule.first = rule.last = quint16(port);
        if (m_draft.rules.size() < Fire::MostRules)
            m_draft.rules.push_back(rule);
    }
    edited();
}

// ---- With the engine

QStringList Desk::risks(bool on) const
{
    QStringList out;
    if (!on)
        return out;
    Fire::Config before = m_client.confirmed();
    const bool open = !m_client.on(); // nothing is kept out yet
    const Doors &doors = m_seen.doors;
    const auto was = [&](const Door &door) { return open || doors.reach(door, before) != Fire::Nobody; };
    QStringList cut, closing;
    bool ssh = false;
    for (const Use &use : doors.uses) {
        Fire::Address from;
        if (!Fire::Address::parse(use.from.text().toStdString(), from) || Fire::passes(m_draft, doors.home(use.link, m_draft), false, quint16(use.port), from))
            continue;
        if (!open && !Fire::passes(before, doors.home(use.link, before), false, quint16(use.port), from))
            continue; // it is so already, and it goes on
        const Door *door = doors.at(false, use.port);
        const QString line = tr("%1 from %2").arg(Words::port(false, use.port), use.from.text());
        ssh = ssh || use.port == 22 || (door && door->owner.process.startsWith("sshd"_L1));
        if (!cut.contains(line))
            cut << line;
    }
    if (!cut.isEmpty())
        out << (ssh ? tr("Somebody works on this computer by SSH now. That connection may end, and no new one can be made:") : tr("Connected now. These may end, and can't be made again:")) + u'\n' + cut.first(qMin<qsizetype>(6, cut.size())).join(u'\n');
    bool phone = false;
    for (const Door &door : doors.doors) {
        if (door.where != Door::Outside || door.temporary || !was(door) || doors.reach(door, m_draft) != Fire::Nobody)
            continue;
        if (door.port >= 1714 && door.port <= 1764)
            phone = true;
        else
            closing << (door.owner.name.isEmpty() || door.owner.key.startsWith("user:"_L1) ? Words::port(door.udp, door.port) : u"%1 (%2)"_s.arg(door.owner.name, Words::port(door.udp, door.port)));
    }
    if (phone)
        out << tr("KDE Connect and Waldrich Connect: your devices won't find this computer in the network you are in now. Say that it is a home network, or let KDE Connect in, if you use them.");
    closing.removeDuplicates();
    if (!closing.isEmpty()) {
        const auto shown = closing.first(qMin<qsizetype>(8, closing.size()));
        out << tr("Nobody in the network will reach these any more:") + u'\n' + shown.join(u'\n') + (closing.size() > shown.size() ? u'\n' + tr("and %n more", nullptr, int(closing.size() - shown.size())) : QString());
    }
    if (!m_draft.outOpen && (open || before.outOpen))
        out << tr("Programs of this computer only get to what a rule lets out. Without rules for the web, the browser, the updates and the mail stop.");
    if (!m_draft.inside && (open || before.inside) && std::ranges::any_of(Kernel::links(), [](const auto &link) { return Fire::inner(link.name.toStdString()); }))
        out << tr("Containers and virtual machines won't reach the programs of this computer. Among themselves and to the internet nothing changes.");
    if (open && !m_now[u"others"_s].toStringList().isEmpty())
        out << tr("Another firewall works here too (%1). What one of them keeps out stays out, whatever the other lets in.").arg(m_now[u"others"_s].toStringList().join(u", "_s));
    return out;
}

void Desk::answered(const QString &word, const QString &good)
{
    m_busy = false;
    if (word == "trial"_L1) {
        m_trying = true;
        Q_EMIT tried();
    } else if (word == "done"_L1) {
        m_dirty = false;
        if (!good.isEmpty())
            Q_EMIT said(good, true);
    } else if (const QString text = Words::failed(word); !text.isEmpty()) {
        Q_EMIT said(text, false);
    }
    m_client.fetch();
    Q_EMIT changed();
}

void Desk::apply(bool on)
{
    if (std::exchange(m_busy, true))
        return;
    Fire::Config next = m_draft;
    next.on = on;
    m_client.apply(next, [this](const QString &word) { answered(word, tr("The rules are kept. They count when the firewall is on.")); });
    Q_EMIT changed();
}

void Desk::turnOff()
{
    if (std::exchange(m_busy, true))
        return;
    Fire::Config next = m_client.confirmed();
    next.on = false;
    m_client.apply(next, [this](const QString &word) { answered(word, tr("The firewall is off")); });
    Q_EMIT changed();
}

void Desk::keep()
{
    m_client.confirm([this](const QString &word) {
        if (word == "done"_L1)
            m_trying = false;
        answered(word, tr("Kept. It starts with the computer."));
    });
}

void Desk::undo()
{
    m_client.revert([this](const QString &word) {
        if (word == "done"_L1)
            m_trying = false;
        const bool draft = m_dirty; // what was wanted is still there to correct
        answered(word, tr("Everything is as it was before"));
        m_dirty = draft;
        Q_EMIT changed();
    });
}

// ---- Files

bool Desk::exportTo(const QUrl &url) const
{
    QSaveFile file(url.toLocalFile());
    Fire::Config config = m_draft;
    config.on = false;
    config.revision = 0;
    config.owner = -1;
    config.networks.clear(); // they are of this computer
    const QByteArray text = QByteArray::fromStdString(config.json()) + '\n';
    return file.open(QIODevice::WriteOnly) && file.write(text) == text.size() && file.commit();
}

bool Desk::importFrom(const QUrl &url)
{
    QFile file(url.toLocalFile());
    Fire::Config config;
    if (!file.open(QIODevice::ReadOnly) || !Fire::Config::parse(file.read(qint64(Fire::MostText) + 1).toStdString(), config))
        return false;
    config.networks = m_draft.networks;
    m_draft = config;
    edited();
    return true;
}

void Desk::copy(const QString &text) const { QGuiApplication::clipboard()->setText(text); }
