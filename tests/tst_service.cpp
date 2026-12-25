// SPDX-License-Identifier: GPL-3.0-or-later
// The service of the person: what it tells the desktop and the island, and what the buttons of its notices do.
#include "fake.h"
#include "keeper.h"

using namespace Fire;
using namespace Lab;

static const std::string Cable = "01234567-89ab-cdef-0123-456789abcdef";

// The notices of the desktop
class Notices : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")

public:
    struct One {
        uint id;
        QString title, text;
        QStringList actions;
        int urgency, stay;
    };
    QList<One> all;
    QList<uint> gone;
    uint last = 0;
    bool stand()
    {
        auto bus = QDBusConnection::sessionBus();
        return bus.registerObject(u"/org/freedesktop/Notifications"_s, this, QDBusConnection::ExportAllContents) && bus.registerService(u"org.freedesktop.Notifications"_s);
    }
    void press(const QString &action) { Q_EMIT ActionInvoked(all.constLast().id, action); }

public Q_SLOTS:
    uint Notify(const QString &, uint replaces, const QString &, const QString &title, const QString &text, const QStringList &actions, const QVariantMap &hints, int stay)
    {
        const uint id = replaces ? replaces : ++last;
        all << One{id, title, text, actions, hints[u"urgency"_s].toInt(), stay};
        return id;
    }
    void CloseNotification(uint id)
    {
        gone << id;
        Q_EMIT NotificationClosed(id, 3);
    }

Q_SIGNALS:
    void ActionInvoked(uint id, const QString &action);
    void NotificationClosed(uint id, uint why);
};

class Pages : public QObject // the window
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroFirewall.Window")
public:
    QStringList shown;
public Q_SLOTS:
    void Show(const QString &page) { shown << page; }
};

class TestService : public QObject
{
    Q_OBJECT
    Bench b;
    Notices notices;
    Pages pages;
    Fake fake;
    static constexpr Keeper::Pace Quick{100, 700, 60000, 300};

    static Config wanted(bool on = true)
    {
        Config c = Config::usual();
        c.on = on;
        c.networks = {{Cable, true}};
        return c;
    }
    static QJsonObject state(Keeper &k) { return QJsonDocument::fromJson(k.State().toUtf8()).object(); }
    static QByteArray call(const char *method, const QVariantList &arguments = {}) // as the island does
    {
        auto m = QDBusMessage::createMethodCall(QStringLiteral(APP_ID), u"/Firewall"_s, QStringLiteral(APP_ID), QLatin1String(method));
        m.setArguments(arguments);
        QDBusPendingCallWatcher watcher(QDBusConnection::connectToBus(Stand::address(), u"island"_s).asyncCall(m, 8000));
        QEventLoop loop;
        connect(&watcher, &QDBusPendingCallWatcher::finished, &loop, &QEventLoop::quit);
        loop.exec();
        const QDBusPendingReply<QString> reply = watcher;
        return reply.isError() ? reply.error().name().toUtf8() : reply.value().toUtf8();
    }
    void real()
    {
        b.begin();
        b.stand.manager.set({{u"lab0"_s, QString::fromStdString(Cable)}});
        QCOMPARE(b.apply(wanted()), "trial");
        QCOMPARE(b.ask("Confirm"), "done");
    }

private Q_SLOTS:
    void initTestCase()
    {
        Client::program = u"/nonexistent"_s;
        QVERIFY(notices.stand());
        if (Lab::trouble.isEmpty()) {
            door(SOCK_STREAM, 22);
            door(SOCK_STREAM, 4321);
        }
        QVERIFY(QDBusConnection::sessionBus().registerObject(u"/Window"_s, &pages, QDBusConnection::ExportAllContents) && QDBusConnection::sessionBus().registerService(QStringLiteral(APP_ID ".Window")));
    }
    void cleanup()
    {
        b.end();
        Fake::go();
        QDBusConnection::sessionBus().unregisterService(QStringLiteral(APP_ID));
        QTest::qWait(50);
        notices.all.clear();
        notices.gone.clear();
        pages.shown.clear();
        fake.asked.clear();
        fake.answer = u"trial"_s;
    }

    void withoutTheEngine()
    {
        Keeper k(Quick);
        QVERIFY(k.claim());
        QTRY_VERIFY(state(k)[u"known"_s].toBool());
        QVERIFY(!state(k)[u"installed"_s].toBool() && !state(k)[u"on"_s].toBool() && !state(k)[u"works"_s].toBool());
        QCOMPARE(call("Turn", {true}), "window");
        QCOMPARE(call("Keep"), "engine");
        Keeper second(Quick);
        QVERIFY(!second.claim());
    }

    void switches()
    {
        NEEDS_NETWORK
        b.begin();
        b.stand.manager.set({{u"lab0"_s, QString::fromStdString(Cable)}});
        Keeper k(Quick);
        QVERIFY(k.claim());
        QTRY_VERIFY(state(k)[u"installed"_s].toBool());
        QCOMPARE(call("Turn", {true}), "window"); // which networks are home was never asked
        QVERIFY(b.stand.asked.isEmpty());
        QCOMPARE(b.apply(wanted()), "trial");
        QTRY_VERIFY(state(k).contains(u"trial"_s));
        QVERIFY(!state(k)[u"trial"_s][u"mine"_s].toBool());
        QCOMPARE(call("Turn", {false}), "busy"); // the trial is of the window
        QCOMPARE(call("Keep"), "denied");
        QCOMPARE(b.ask("Confirm"), "done");
        QTRY_VERIFY(state(k)[u"works"_s].toBool() && !state(k).contains(u"trial"_s));
        QCOMPARE(tcp(Home, 22), 's');
        QCOMPARE(call("Turn", {false}), "done");
        QCOMPARE(tcp(Home, 22), 'o');
        QTRY_VERIFY(!state(k)[u"on"_s].toBool());
        QVERIFY(notices.all.isEmpty());

        // on again: a trial, with a notice to answer
        QCOMPARE(call("Turn", {true}), "trial");
        QTRY_COMPARE(notices.all.size(), 1);
        QCOMPARE(notices.all[0].urgency, 2);
        QVERIFY(notices.all[0].actions.contains(u"keep"_s) && notices.all[0].actions.contains(u"undo"_s));
        QTRY_VERIFY(state(k)[u"trial"_s][u"mine"_s].toBool());
        notices.press(u"keep"_s);
        QTRY_VERIFY(!state(k).contains(u"trial"_s));
        QTest::qWait(2300);
        QCOMPARE(tcp(Home, 22), 's');
        QCOMPARE(notices.gone, QList<uint>{notices.all[0].id});
        QCOMPARE(notices.all.size(), 1);

        // taken back
        QCOMPARE(call("Turn", {false}), "done");
        QTRY_VERIFY(!state(k)[u"on"_s].toBool());
        QCOMPARE(call("Turn", {true}), "trial");
        QTRY_COMPARE(notices.all.size(), 2);
        notices.press(u"undo"_s);
        QTRY_COMPARE(tcp(Home, 22), 'o');
        QTest::qWait(2300);
        QCOMPARE(notices.all.size(), 2);

        // nobody answers
        QTRY_VERIFY(!state(k).contains(u"trial"_s));
        QCOMPARE(call("Turn", {true}), "trial");
        QCOMPARE(tcp(Home, 22), 's');
        QTRY_COMPARE_WITH_TIMEOUT(notices.all.size(), 4, 6000);
        QVERIFY(notices.all[3].title.contains(u"went back"_s));
        QCOMPARE(tcp(Home, 22), 'o');

        b.stand.answer = Stand::No;
        QCOMPARE(call("Turn", {true}), "denied");
        QTest::qWait(100);
        QCOMPARE(notices.all.size(), 4); // whoever says no knows it
    }

    void saysWhenItDoesNotProtect()
    {
        NEEDS_NETWORK
        real();
        Keeper k(Quick);
        QVERIFY(k.claim());
        QTRY_VERIFY(state(k)[u"works"_s].toBool());
        QVERIFY(Nft::run(noTable())); // somebody takes the rules away
        QTRY_COMPARE(notices.all.size(), 1);
        QCOMPARE(notices.all[0].urgency, 2);
        QVERIFY(!state(k)[u"works"_s].toBool() && !state(k)[u"said"_s].toString().isEmpty());
        QTest::qWait(1000);
        QCOMPARE(notices.all.size(), 1); // once
        notices.press(u"default"_s);
        QTRY_COMPARE(pages.shown, QStringList{u"firewall"_s});
        QCOMPARE(b.stand.run(u"load"_s), 0);
        QTRY_VERIFY(state(k)[u"works"_s].toBool());
        QTRY_VERIFY(!notices.gone.isEmpty());
    }

    void keptOut()
    {
        Config c = wanted();
        QVERIFY(fake.come());
        fake.say(Fake::on(c));
        Keeper k(Quick);
        QVERIFY(k.claim());
        QTRY_VERIFY(state(k)[u"works"_s].toBool());
        QTest::qWait(100);
        QVERIFY(fake.asked.isEmpty()); // not wanted: the kernel isn't listened to
        c.notices = true;
        fake.say(Fake::on(c));
        QTRY_COMPARE(fake.asked, QStringList{u"Watch"_s});
        prctl(PR_SET_NAME, "<b>x"); // a program calls itself what it likes
        Q_EMIT fake.Blocked(false, 22, u"192.168.88.1"_s, u"lab0"_s);
        QTRY_COMPARE(notices.all.size(), 1);
        prctl(PR_SET_NAME, "tst_service");
        QVERIFY2(notices.all[0].text.contains(u"&lt;b&gt;x"_s), qPrintable(notices.all[0].text));
        QVERIFY(notices.all[0].title.contains(u"SSH"_s) && notices.all[0].title.contains(u"22"_s) && notices.all[0].text.contains(u"192.168.88.1"_s));
        const auto blocked = state(k)[u"blocked"_s].toObject();
        QCOMPARE(blocked[u"port"_s].toInt(), 22);
        QCOMPARE(blocked[u"from"_s].toString(), u"192.168.88.1"_s);
        // a scan
        for (int i = 1; i < 2000; ++i)
            Q_EMIT fake.Blocked(false, ushort(i), u"203.0.113.50"_s, u"lab0"_s);
        QTest::qWait(400);
        QCOMPARE(notices.all.size(), 1); // not yet: the first one was a moment ago
        QTRY_COMPARE(notices.all.size(), 2);
        QVERIFY(notices.all[1].title.contains(u"203.0.113.50"_s) && notices.all[1].text.contains(u"256"_s) && notices.all[1].text.size() < 120);
        QCOMPARE(notices.all[1].id, notices.all[0].id); // in the place of the first
        QVERIFY(!notices.all[1].actions.contains(u"allow"_s));
        // the same once more isn't told
        for (int i = 0; i < 50; ++i)
            Q_EMIT fake.Blocked(false, 22, u"192.168.88.1"_s, u"lab0"_s);
        QTest::qWait(1100);
        QCOMPARE(notices.all.size(), 2);
        // what no computer sends
        for (const auto &[port, from] : {std::pair(22, u"<img src=http://x/>"_s), std::pair(22, u"192.168.88.1; rm"_s), std::pair(0, u"192.168.88.2"_s), std::pair(22, QString())})
            Q_EMIT fake.Blocked(false, ushort(port), from, u"lab0"_s);
        QTest::qWait(1100);
        QCOMPARE(notices.all.size(), 2);
        QCOMPARE(state(k)[u"count"_s].toInt(), 1 + 1999 + 50);
    }

    void letIn()
    {
        NEEDS_NETWORK
        b.begin(); // for NetworkManager
        b.end();
        b.stand.manager.set({{u"lab0"_s, QString::fromStdString(Cable)}});
        Config c = wanted();
        c.notices = true;
        QVERIFY(fake.come());
        fake.say(Fake::on(c));
        const auto once = [&](int port, const QString &from) {
            fake.asked.clear();
            notices.all.clear();
            fake.state.remove(u"trial"_s);
            Keeper k(Quick);
            QVERIFY(k.claim());
            QTRY_VERIFY(fake.asked.contains(u"Watch"_s));
            Q_EMIT fake.Blocked(false, ushort(port), from, u"lab0"_s);
            QTRY_COMPARE_WITH_TIMEOUT(notices.all.size(), 1, 8000);
            QVERIFY(notices.all[0].actions.contains(u"allow"_s));
            notices.press(u"allow"_s);
            QTRY_VERIFY(fake.asked.contains(u"Apply"_s) || !pages.shown.isEmpty());
            QTest::qWait(100);
            QDBusConnection::sessionBus().unregisterService(QStringLiteral(APP_ID));
        };
        once(22, u"192.168.88.1"_s);
        Rule rule;
        rule.service = "ssh";
        QCOMPARE(fake.wanted.rules.size(), c.rules.size() + 1);
        QVERIFY(fake.wanted.rules.back() == rule); // at home, from the local network
        QCOMPARE(fake.wanted.revision, c.revision);
        QVERIFY(notices.all.constLast().actions.contains(u"keep"_s)); // on trial

        once(4321, u"203.0.113.50"_s);
        rule = {};
        rule.tcp = true;
        rule.first = rule.last = 4321;
        rule.from = Rule::Only;
        QVERIFY(Address::parse("203.0.113.50", rule.only));
        QVERIFY(fake.wanted.rules.back() == rule); // from the internet only this one

        c.networks[0].home = false;
        fake.say(Fake::on(c));
        once(22, u"192.168.88.1"_s);
        QVERIFY(!fake.wanted.rules.back().home && fake.wanted.rules.back().away);

        Rule block;
        block.allow = false;
        block.service = "ssh";
        block.home = block.away = true;
        block.from = Rule::Anywhere;
        c.rules.push_back(block);
        fake.say(Fake::on(c));
        once(22, u"192.168.88.1"_s);
        QCOMPARE(pages.shown, QStringList{u"rules"_s}); // the person blocked it: nothing is asked
        QVERIFY(!fake.asked.contains(u"Apply"_s));

        // the firewall changed between the notice and its button
        c.rules.pop_back();
        QJsonObject trial = Fake::on(c), off = Fake::on(c);
        trial[u"trial"_s] = QJsonObject{{u"left"_s, 20000}, {u"mine"_s, false}, {u"config"_s, trial[u"config"_s]}};
        off[u"on"_s] = off[u"works"_s] = false;
        for (const QJsonObject &now : {trial, off}) {
            notices.all.clear();
            fake.say(Fake::on(c));
            Keeper k(Quick);
            QVERIFY(k.claim());
            QTRY_VERIFY(state(k)[u"works"_s].toBool());
            Q_EMIT fake.Blocked(false, 22, u"192.168.88.1"_s, u"lab0"_s);
            QTRY_COMPARE_WITH_TIMEOUT(notices.all.size(), 1, 8000);
            fake.say(now);
            QTRY_VERIFY(state(k).contains(u"trial"_s) || !state(k)[u"on"_s].toBool());
            fake.asked.clear();
            notices.press(u"allow"_s);
            QTRY_COMPARE(notices.all.size(), 2);
            QVERIFY(notices.all[1].title.contains(u"wasn't changed"_s));
            QVERIFY(!fake.asked.contains(u"Apply"_s));
            QDBusConnection::sessionBus().unregisterService(QStringLiteral(APP_ID));
        }
    }

    void strangeEngine() // what it says is read as if a stranger wrote it
    {
        QVERIFY(fake.come());
        Keeper k(Quick);
        QVERIFY(k.claim());
        for (const char *text : {"[]", "{}", R"({"on":"yes","works":7,"set":[],"trial":3})", R"({"details":true,"set":true,"on":true,"works":false,"trouble":"<b>x</b>","config":{"rules":7}})", R"({"trial":{"left":1e300,"mine":true}})"}) {
            fake.say(QJsonDocument::fromJson(text).object());
            QTest::qWait(60);
            QVERIFY(!state(k)[u"works"_s].toBool());
        }
        for (const auto &one : std::as_const(notices.all))
            QVERIFY(!one.text.contains(u"<b>"_s));
    }
};

int main(int argc, char **argv)
{
    Lab::enter();
    Lab::second();
    qputenv("DBUS_SYSTEM_BUS_ADDRESS", qgetenv("DBUS_SESSION_BUS_ADDRESS")); // the real one is never asked
    QCoreApplication app(argc, argv);
    TestService test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_service.moc"
