// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// What stands in for polkit, systemd and NetworkManager, on the bus of the test
#include "lab.h"
#include "rules.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

using namespace Qt::StringLiterals;

// NetworkManager, in a thread of its own: who asks it may wait for the answer
class Manager : public QDBusVirtualObject
{
    Q_OBJECT
public:
    QString introspect(const QString &) const override { return {}; }
    ~Manager() override
    {
        thread.quit();
        thread.wait();
    }
    void set(const QList<std::pair<QString, QString>> &all) // interface and connection
    {
        const QMutexLocker lock(&mutex);
        networks = all;
    }
    bool stand(const QString &address)
    {
        moveToThread(&thread);
        thread.start();
        bool good = false;
        QMetaObject::invokeMethod(this, [&] {
            auto bus = QDBusConnection::connectToBus(address, u"manager"_s);
            good = bus.registerVirtualObject(u"/org/freedesktop/NetworkManager"_s, this, QDBusConnection::SubPath) && bus.registerService(u"org.freedesktop.NetworkManager"_s);
        }, Qt::BlockingQueuedConnection);
        return good;
    }
    bool handleMessage(const QDBusMessage &m, const QDBusConnection &bus) override
    {
        const QMutexLocker lock(&mutex);
        const auto a = m.arguments();
        const QString path = m.path();
        if (m.member() != u"Get"_s)
            return false;
        const QString what = a.value(1).toString();
        QVariant value;
        const int i = path.section(u'/', -1).toInt();
        const auto paths = [&](const QString &kind) {
            QList<QDBusObjectPath> out;
            for (int n = 0; n < networks.size(); ++n)
                if (kind == u"Active"_s || n == i)
                    out << QDBusObjectPath(u"/org/freedesktop/NetworkManager/%1/%2"_s.arg(kind).arg(n));
            return QVariant::fromValue(out);
        };
        if (what == u"ActiveConnections"_s)
            value = paths(u"Active"_s);
        else if (what == u"Devices"_s)
            value = paths(u"Device"_s);
        else if (what == u"Uuid"_s)
            value = networks.value(i).second;
        else if (what == u"Id"_s)
            value = u"Network %1"_s.arg(i);
        else if (what == u"Type"_s)
            value = u"802-3-ethernet"_s;
        else if (what == u"IpInterface"_s)
            value = i % 2 ? QString() : networks.value(i).first; // on its way up it has none
        else if (what == u"Interface"_s)
            value = networks.value(i).first;
        return bus.send(value.isValid() ? m.createReply(QVariant::fromValue(QDBusVariant(value))) : m.createErrorReply(u"org.freedesktop.DBus.Error.InvalidArgs"_s, u"no"_s));
    }

private:
    QMutex mutex;
    QThread thread;
    QList<std::pair<QString, QString>> networks;
};

class Stand : public QDBusVirtualObject
{
    Q_OBJECT
public:
    QString introspect(const QString &) const override { return {}; }

    // polkit
    enum Answer { Yes, No, Wait } answer = Yes;
    QStringList asked;
    QList<QDBusMessage> waiting;
    void decide(bool yes)
    {
        for (const auto &m : std::exchange(waiting, {}))
            system().send(m.createReply(verdict(yes)));
    }

    // systemd
    bool noTimer = false, deadTimer = false;
    int trial = 2;
    QStringList units;
    QTimer timer;
    QString engine = QStringLiteral(ENGINE);

    Manager manager;

    static QDBusConnection system() { return QDBusConnection::connectToBus(address(), u"stand"_s); }
    static QString address() { return qEnvironmentVariable("DBUS_SESSION_BUS_ADDRESS"); }

    Stand()
    {
        timer.setSingleShot(true);
        timer.setTimerType(Qt::PreciseTimer);
        connect(&timer, &QTimer::timeout, this, [this] { run(u"back"_s); });
    }
    bool stand()
    {
        static bool stands = false;
        auto bus = system();
        return stands || (stands = bus.registerVirtualObject(u"/org/freedesktop"_s, this, QDBusConnection::SubPath) && bus.registerService(u"org.freedesktop.PolicyKit1"_s) && bus.registerService(u"org.freedesktop.systemd1"_s) && manager.stand(address()));
    }
    int run(const QString &what) // as a unit of systemd does
    {
        QProcess p;
        QEventLoop loop;
        connect(&p, &QProcess::finished, &loop, &QEventLoop::quit);
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.start(engine, {what});
        if (!p.waitForStarted())
            return -1;
        loop.exec();
        said = p.readAll();
        return p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    }
    QByteArray said;

    bool handleMessage(const QDBusMessage &m, const QDBusConnection &bus) override
    {
        const auto a = m.arguments();
        const QString name = m.member();
        if (name == u"CheckAuthorization"_s) {
            asked << a.value(1).toString();
            if (answer == Wait) {
                m.setDelayedReply(true);
                waiting << m;
                return true;
            }
            return bus.send(m.createReply(verdict(answer == Yes)));
        }
        if (name.endsWith(u"Unit"_s)) {
            const QString unit = a.value(0).toString();
            if (name != u"GetUnit"_s)
                units << name + u' ' + unit;
            if (unit == u"waldrich-firewall-back.timer"_s) {
                if (noTimer && name == u"RestartUnit"_s)
                    return bus.send(m.createErrorReply(u"org.freedesktop.systemd1.NoSuchUnit"_s, u"no"_s));
                if (name == u"RestartUnit"_s && !deadTimer)
                    timer.start(trial * 1000);
                else if (name == u"StopUnit"_s)
                    timer.stop();
            }
            return bus.send(m.createReply(QVariant::fromValue(QDBusObjectPath(u"/org/freedesktop/systemd1/unit/x"_s))));
        }
        if (name == u"Get"_s) {
            const QString what = a.value(1).toString();
            QVariant value;
            if (what == u"ActiveState"_s)
                value = timer.isActive() ? u"active"_s : u"inactive"_s;
            return bus.send(value.isValid() ? m.createReply(QVariant::fromValue(QDBusVariant(value))) : m.createErrorReply(u"org.freedesktop.DBus.Error.InvalidArgs"_s, u"no"_s));
        }
        return false;
    }

private:
    static QVariant verdict(bool yes)
    {
        QDBusArgument out;
        out.beginStructure();
        out << yes << false;
        out.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QString>());
        out.endMap();
        out.endStructure();
        return QVariant::fromValue(out);
    }
};

// The engine, and who asks it
class Bench : public QObject
{
    Q_OBJECT
public:
    QTemporaryDir folder;
    Stand stand;
    QProcess engine;

    QString path(const char *name) const { return folder.path() + u'/' + QLatin1String(name); }
    void begin(int idle = 60)
    {
        for (const char *name : {"etc", "run"}) {
            QDir(path(name)).removeRecursively();
            QVERIFY(QDir().mkdir(path(name)));
            QVERIFY(QFile::setPermissions(path(name), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        }
        qputenv("LAB", folder.path().toUtf8());
        qputenv("LAB_BUS", Stand::address().toUtf8());
        qputenv("LAB_TRIAL", QByteArray::number(stand.trial));
        qputenv("LAB_IDLE", QByteArray::number(idle));
        qputenv("LAB_OUTSIDE", QByteArray::number(qulonglong(Lab::outside)));
        QVERIFY(Lab::network() != Lab::outside);
        QVERIFY(Nft::run(Fire::noTable()));
        QVERIFY(stand.stand());
        stand.asked.clear();
        stand.units.clear();
        stand.answer = Stand::Yes;
        stand.noTimer = stand.deadTimer = false;
        stand.timer.stop();
        start();
    }
    void start()
    {
        end();
        engine.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        engine.start(QStringLiteral(ENGINE), {u"serve"_s});
        QVERIFY(engine.waitForStarted());
        QTRY_VERIFY(ask("State", {false}).contains("works"));
    }
    void end()
    {
        if (engine.state() != QProcess::NotRunning) {
            engine.kill();
            engine.waitForFinished();
        }
    }
    static QDBusConnection client(const QString &name) { return QDBusConnection::connectToBus(Stand::address(), name); }
    static QDBusMessage message(const char *method, const QVariantList &arguments = {})
    {
        const QString name = QStringLiteral(APP_ID) + u".Engine"_s;
        auto m = QDBusMessage::createMethodCall(name, u"/Engine"_s, name, QLatin1String(method));
        m.setArguments(arguments);
        return m;
    }
    static QByteArray ask(const char *method, const QVariantList &arguments = {}, const QString &who = u"one"_s)
    {
        QDBusPendingCallWatcher watcher(client(who).asyncCall(message(method, arguments), 8000));
        QEventLoop loop;
        connect(&watcher, &QDBusPendingCallWatcher::finished, &loop, &QEventLoop::quit);
        loop.exec();
        const QDBusPendingReply<QString> reply = watcher;
        return reply.isError() ? reply.error().name().toUtf8() : reply.value().toUtf8();
    }
    static QJsonObject state(const QString &who = u"one"_s) { return QJsonDocument::fromJson(ask("State", {false}, who)).object(); }
    static QByteArray apply(const Fire::Config &c, const QString &who = u"one"_s) { return ask("Apply", {QString::fromStdString(c.json())}, who); }
    Fire::Config written() const
    {
        QFile file(path("etc/rules.json"));
        Fire::Config c;
        c.revision = -1;
        if (file.open(QIODevice::ReadOnly))
            Fire::Config::parse(file.readAll().toStdString(), c);
        return c;
    }
};
