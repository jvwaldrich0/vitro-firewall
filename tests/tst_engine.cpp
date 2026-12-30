// SPDX-License-Identifier: GPL-3.0-or-later
// The engine itself, in the network of the test: who may ask what, trials and how they end, and files that aren't right.
#include "knock.h"
#include "stand.h"

#include <csignal>
#include <sys/file.h>

using namespace Fire;
using namespace Lab;

static const std::string Cable = "01234567-89ab-cdef-0123-456789abcdef";
static const QString One = u"one"_s, Two = u"two"_s;

class TestEngine : public QObject
{
    Q_OBJECT
    Bench b;

    Config wanted(int64_t revision = 0, int port = 0) const
    {
        Config c = Config::usual();
        c.on = true;
        c.revision = revision;
        c.networks = {{Cable, true}};
        if (port) {
            Rule r;
            r.tcp = true;
            r.first = r.last = uint16_t(port);
            c.rules.push_back(r);
        }
        return c;
    }
    static bool there() { return !Nft::ours().empty(); }

private Q_SLOTS:
    void initTestCase()
    {
        NEEDS_NETWORK
        door(SOCK_STREAM, 22);
        door(SOCK_STREAM, 80);
    }
    void init()
    {
        b.begin();
        b.stand.manager.set({{u"lab0"_s, QString::fromStdString(Cable)}});
    }
    void cleanupTestCase() { b.end(); }

    void untouched() // before anybody turned it on
    {
        const auto s = b.state();
        QCOMPARE(s[u"on"_s].toBool(), false);
        QCOMPARE(s[u"works"_s].toBool(), false);
        QCOMPARE(s[u"set"_s].toBool(), false);
        QVERIFY(!s.contains(u"config"_s));
        QVERIFY(!there());
        QCOMPARE(b.stand.run(u"load"_s), 0); // the computer starts
        QVERIFY(!there());
        QCOMPARE(b.stand.run(u"network"_s), 0);
        QVERIFY(!there());
        QVERIFY(b.stand.asked.isEmpty()); // looking asks for no password
    }

    void confirmed()
    {
        QCOMPARE(tcp(Home, 22), 'o');
        QCOMPARE(b.apply(wanted()), "trial");
        QCOMPARE(b.stand.asked, QStringList{QStringLiteral(APP_ID ".on")});
        QCOMPARE(tcp(Home, 22), 's');
        const auto s = b.state();
        QVERIFY(s[u"on"_s].toBool() && s[u"works"_s].toBool());
        const double left = s[u"trial"_s][u"left"_s].toDouble();
        QVERIFY(left > 500 && left <= 2000);
        QVERIFY(s[u"trial"_s][u"mine"_s].toBool());
        QVERIFY(!QFile::exists(b.path("etc/rules.json"))); // nothing is kept yet
        QCOMPARE(b.ask("Confirm"), "done");
        QVERIFY(!b.stand.timer.isActive());
        QVERIFY(b.stand.units.contains(u"StartUnit waldrich-firewall.service"_s));
        QTest::qWait(2300);
        QCOMPARE(tcp(Home, 22), 's');
        QCOMPARE(b.written().revision, 1);
        QCOMPARE(b.written().owner, int64_t(geteuid()));
        QCOMPARE(QFile::permissions(b.path("etc/rules.json")) & (QFile::ReadGroup | QFile::ReadOther | QFile::WriteGroup | QFile::WriteOther), QFile::Permissions());
        // the next start of the computer
        QVERIFY(Nft::run(noTable()));
        QCOMPARE(b.state()[u"trouble"_s].toString(), u"gone"_s);
        QCOMPARE(b.stand.run(u"load"_s), 0);
        QCOMPARE(tcp(Home, 22), 's');
        QCOMPARE(b.state()[u"trouble"_s].toString(), QString());
    }

    void goesBack() // to nothing, and to what was there
    {
        QCOMPARE(b.apply(wanted()), "trial");
        QTRY_VERIFY_WITH_TIMEOUT(!there(), 4000);
        QCOMPARE(b.state()[u"on"_s].toBool(), false);
        QCOMPARE(b.ask("Confirm"), "over");
        QCOMPARE(b.apply(wanted()), "trial");
        QCOMPARE(b.ask("Confirm"), "done");
        QCOMPARE(b.apply(wanted(1, 80)), "trial");
        QCOMPARE(tcp(Home, 80), 'o');
        QCOMPARE(b.stand.asked.constLast(), QStringLiteral(APP_ID ".change"));
        QTRY_VERIFY_WITH_TIMEOUT(!QFile::exists(b.path("run/trial")), 4000);
        QCOMPARE(tcp(Home, 80), 's');
        QVERIFY(there());
        QCOMPARE(b.written().revision, 1);
    }

    void goesBackWithoutEngine() // it is killed, or hangs with the lock in its hand
    {
        QCOMPARE(b.apply(wanted()), "trial");
        b.end();
        QVERIFY(there());
        QTRY_VERIFY_WITH_TIMEOUT(!there(), 4000);
        b.start();
        QCOMPARE(b.apply(wanted()), "trial");
        QVERIFY(kill(pid_t(b.engine.processId()), SIGSTOP) == 0);
        const int lock = open(b.path("run/lock").toUtf8().constData(), O_RDWR | O_CLOEXEC);
        QCOMPARE(flock(lock, LOCK_EX | LOCK_NB), 0);
        QTRY_VERIFY_WITH_TIMEOUT(!there(), 9000);
        close(lock);
        QVERIFY(kill(pid_t(b.engine.processId()), SIGCONT) == 0);
        QCOMPARE(b.ask("Confirm"), "over");
    }

    void engineComesBack() // it dies in the trial, and another one takes the confirmation
    {
        QCOMPARE(b.apply(wanted()), "trial");
        b.start();
        QVERIFY(b.state()[u"trial"_s][u"mine"_s].toBool());
        QCOMPARE(b.ask("Confirm"), "done");
        QCOMPARE(b.written().revision, 1);
    }

    void restartInTrial() // /run is empty after it, and so is the kernel
    {
        QCOMPARE(b.apply(wanted()), "trial");
        QCOMPARE(b.ask("Confirm"), "done");
        QCOMPARE(b.apply(wanted(1, 80)), "trial");
        b.end();
        b.stand.timer.stop();
        QVERIFY(Nft::run(noTable()));
        QVERIFY(QDir(b.path("run")).removeRecursively() && QDir().mkdir(b.path("run")));
        QCOMPARE(b.stand.run(u"load"_s), 0);
        QCOMPARE(tcp(Home, 80), 's');
        QCOMPARE(tcp(Home, 1716), 'r');
    }

    void noWayBack() // without somebody who ends the trial, there is none
    {
        b.stand.noTimer = true;
        QCOMPARE(b.apply(wanted()), "timer");
        QVERIFY(!there());
        b.stand.noTimer = false;
        b.stand.deadTimer = true;
        QCOMPARE(b.apply(wanted()), "timer");
        QVERIFY(!there());
        QVERIFY(!QFile::exists(b.path("run/trial")));
    }

    void tooLate() // the time is over, though the timer didn't come yet: as after the computer slept
    {
        QCOMPARE(b.apply(wanted()), "trial");
        b.stand.timer.stop();
        QTest::qWait(b.stand.trial * 1000 + 100);
        QCOMPARE(b.ask("Confirm"), "over");
        QVERIFY(!b.state().contains("trial"_L1));
        QCOMPARE(b.stand.run(u"back"_s), 0);
        QVERIFY(!there());
    }

    void byHand()
    {
        QCOMPARE(b.apply(wanted()), "trial");
        QCOMPARE(b.ask("Revert", {}, Two), "denied");
        QCOMPARE(b.ask("Revert"), "done");
        QVERIFY(!there());
        QCOMPARE(b.ask("Revert"), "over");
        QVERIFY(!b.stand.timer.isActive());
    }

    void off()
    {
        QCOMPARE(b.apply(wanted()), "trial");
        QCOMPARE(b.ask("Confirm"), "done");
        Config c = wanted(1);
        c.on = false;
        b.stand.answer = Stand::No;
        QCOMPARE(b.apply(c), "denied");
        QVERIFY(there());
        b.stand.answer = Stand::Yes;
        QCOMPARE(b.apply(c), "done");
        QCOMPARE(b.stand.asked.constLast(), QStringLiteral(APP_ID ".off"));
        QVERIFY(!there());
        QCOMPARE(b.written().on, false);
        QCOMPARE(b.stand.run(u"load"_s), 0);
        QVERIFY(!there());
        c.revision = 2;
        c.rules.clear();
        QCOMPARE(b.apply(c), "done"); // changed while it is off: nothing to try
        QCOMPARE(b.stand.asked.constLast(), QStringLiteral(APP_ID ".change"));
        QVERIFY(!there());
    }

    void password()
    {
        b.stand.answer = Stand::No;
        QCOMPARE(b.apply(wanted()), "denied");
        QVERIFY(!there() && !QFile::exists(b.path("run/trial")));
        // nobody is asked for one because of something that isn't right
        b.stand.asked.clear();
        for (const QString &text : {QString(), u"{}"_s, u"flush ruleset"_s, QString(200000, u' ')})
            QCOMPARE(b.ask("Apply", {text}), "wrong");
        QVERIFY(b.stand.asked.isEmpty());
        QVERIFY(b.ask("Apply", {5}).contains("Error"));
        QVERIFY(b.ask("Apply").contains("Error"));
    }

    void whileTyping() // the password takes a while, and the world goes on
    {
        b.stand.answer = Stand::Wait;
        QDBusPendingCallWatcher first(b.client(One).asyncCall(b.message("Apply", {QString::fromStdString(wanted().json())}), 9000));
        QTRY_COMPARE(b.stand.waiting.size(), 1);
        QVERIFY(b.state(Two).contains(u"works"_s)); // others are still answered
        QCOMPARE(b.apply(wanted()), "busy"); // the same window asks twice
        b.stand.answer = Stand::Yes;
        QCOMPARE(b.apply(wanted(0, 80), Two), "trial"); // somebody else was faster
        b.stand.decide(true);
        QTRY_VERIFY(first.isFinished());
        QCOMPARE(QDBusPendingReply<QString>(first).value(), u"busy"_s);
        QCOMPARE(tcp(Home, 80), 'o');
        QCOMPARE(b.ask("Confirm"), "denied"); // of the other one
        QCOMPARE(b.ask("Confirm", {}, Two), "done");
        b.stand.asked.clear();
        QCOMPARE(b.apply(wanted()), "changed"); // made from what isn't there any more
        QVERIFY(b.stand.asked.isEmpty()); // no password for that
        // somebody turns it off at the console while the password is typed
        b.stand.answer = Stand::Wait;
        QDBusPendingCallWatcher second(b.client(One).asyncCall(b.message("Apply", {QString::fromStdString(wanted(1).json())}), 9000));
        QTRY_COMPARE(b.stand.waiting.size(), 1);
        QCOMPARE(b.stand.run(u"off"_s), 0);
        b.stand.decide(true);
        QTRY_VERIFY(second.isFinished());
        QCOMPARE(QDBusPendingReply<QString>(second).value(), u"changed"_s);
        QVERIFY(!there());
        b.stand.answer = Stand::Yes;
        QCOMPARE(b.apply(wanted(2)), "trial");
    }

    void ofAnother() // another user confirmed the rules
    {
        Config c = wanted(3);
        c.owner = int64_t(geteuid()) + 1;
        QFile file(b.path("etc/rules.json"));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner));
        file.write(QByteArray::fromStdString(c.json()));
        file.close();
        QCOMPARE(b.stand.run(u"load"_s), 0);
        const auto nothing = [](const QJsonObject &s) { return s[u"on"_s].toBool() && s[u"works"_s].toBool() && !s[u"details"_s].toBool() && !s.contains(u"config"_s) && !s.contains(u"trouble"_s) && !s.contains(u"others"_s); };
        const auto ask = [] { return QJsonDocument::fromJson(Bench::ask("State", {true})).object(); };
        QVERIFY(nothing(b.state()));
        QVERIFY(b.stand.asked.isEmpty());
        QCOMPARE(b.ask("Watch"), "denied");
        b.stand.answer = Stand::No;
        QVERIFY(nothing(ask()));
        b.stand.answer = Stand::Yes;
        QVERIFY(ask().contains(u"config"_s));
        QCOMPARE(b.stand.asked, (QStringList{QStringLiteral(APP_ID ".read"), QStringLiteral(APP_ID ".read")}));
        QVERIFY(nothing(b.state())); // that was for once
    }

    void whoIsGone() // the window is closed while the password is asked
    {
        b.stand.answer = Stand::Wait;
        b.client(u"three"_s).asyncCall(b.message("Apply", {QString::fromStdString(wanted().json())}));
        QTRY_COMPARE(b.stand.waiting.size(), 1);
        QDBusConnection::disconnectFromBus(u"three"_s);
        QTest::qWait(100);
        b.stand.decide(true);
        QTest::qWait(300);
        QVERIFY(!there());
        QVERIFY(b.state().contains(u"on"_s));
    }

    void trialOfSomebodyGone() // nobody else can keep it
    {
        QCOMPARE(b.apply(wanted(), u"four"_s), "trial");
        QDBusConnection::disconnectFromBus(u"four"_s);
        QCOMPARE(b.ask("Confirm"), "denied");
        QTRY_VERIFY_WITH_TIMEOUT(!there(), 4000);
    }

    void files_data()
    {
        QTest::addColumn<int>("what");
        for (int i = 0; const char *name : {"garbage", "empty", "cut", "very large", "writable by others", "a link", "a folder", "a pipe", "folder writable by others"})
            QTest::newRow(name) << i++;
    }
    void files() // the computer starts with a file that can't be trusted
    {
        QFETCH(int, what);
        const QByteArray path = b.path("etc/rules.json").toUtf8(), good = QByteArray::fromStdString(wanted(3, 22).json());
        const auto write = [&](const QByteArray &where, const QByteArray &text) {
            QFile file(QString::fromUtf8(where));
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(text) == text.size());
            file.close();
            file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
        };
        write(path, good);
        QCOMPARE(b.stand.run(u"load"_s), 0);
        QCOMPARE(tcp(Home, 22), 'o'); // so far it is right
        QVERIFY(Nft::run(noTable()));
        switch (what) {
        case 0: write(path, "{ \"version\": 1, "); break;
        case 1: write(path, ""); break;
        case 2: write(path, good.first(good.size() - 40)); break;
        case 3: write(path, good + QByteArray(300000, ' ')); break;
        case 4: chmod(path.constData(), 0622); break;
        case 5: write(path + ".x", good), unlink(path.constData()); QVERIFY(symlink((path + ".x").constData(), path.constData()) == 0); break;
        case 6: unlink(path.constData()), mkdir(path.constData(), 0700); break;
        case 7: unlink(path.constData()); QVERIFY(mkfifo(path.constData(), 0600) == 0); break;
        case 8: chmod(b.path("etc").toUtf8().constData(), 0777); break;
        }
        QCOMPARE(b.stand.run(u"load"_s), 3); // the unit fails, so that it is seen
        QVERIFY2(b.stand.said.contains("can't be read"), b.stand.said.constData());
        QCOMPARE(tcp(Home, 22), 's'); // closed
        QCOMPARE(wish('l', Home, Home, 0, 0, 7004 + what), 'o'); // and not cut off
        const int fd = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_storage to;
        const socklen_t size = place(to, Home, 7004 + what);
        QCOMPARE(::connect(fd, reinterpret_cast<sockaddr *>(&to), size), 0);
        close(fd);
        const auto s = b.state();
        QCOMPARE(s[u"works"_s].toBool(), false); // it is never said to be all right
        QCOMPARE(s[u"on"_s].toBool(), true);
    }

    void altered() // somebody else changes our table
    {
        QCOMPARE(b.apply(wanted()), "trial");
        QCOMPARE(b.ask("Confirm"), "done");
        QVERIFY(Nft::run("insert rule inet waldrich_firewall input accept"));
        QCOMPARE(b.state()[u"trouble"_s].toString(), u"altered"_s);
        QCOMPARE(b.state()[u"works"_s].toBool(), false);
        QCOMPARE(b.stand.run(u"load"_s), 0);
        QCOMPARE(b.state()[u"works"_s].toBool(), true);
        QVERIFY(Nft::run("flush ruleset")); // as "systemctl restart nftables" does
        QCOMPARE(b.state()[u"trouble"_s].toString(), u"gone"_s);
        QCOMPARE(b.state()[u"works"_s].toBool(), false);
        QCOMPARE(b.stand.run(u"network"_s), 0); // it isn't turned on again behind somebody's back
        QVERIFY(!there());
    }

    void networks() // NetworkManager brings another one
    {
        QCOMPARE(b.apply(wanted(0, 22)), "trial");
        QCOMPARE(b.ask("Confirm"), "done");
        QCOMPARE(tcp(Home, 22), 'o');
        b.stand.manager.set({{u"other0"_s, QString::fromStdString(Cable)}, {u"lab0"_s, u"99999999-89ab-cdef-0123-456789abcdef"_s}});
        QCOMPARE(b.stand.run(u"network"_s), 0);
        QCOMPARE(tcp(Home, 22), 's');
        QVERIFY(b.state()[u"works"_s].toBool());
        b.stand.manager.set({{u"x"_s, u""_s}, {u"lab0"_s, QString::fromStdString(Cable)}}); // the second is on its way up
        QCOMPARE(b.stand.run(u"network"_s), 0);
        QCOMPARE(tcp(Home, 22), 'o');
        QCOMPARE(b.apply(wanted(1, 80)), "trial"); // in a trial it is the trial that goes on
        QCOMPARE(b.stand.run(u"network"_s), 0);
        QCOMPARE(tcp(Home, 80), 'o');
        QCOMPARE(b.ask("Revert"), "done");
        QCOMPARE(tcp(Home, 22), 'o');
    }

    void byConsole()
    {
        QCOMPARE(b.apply(wanted()), "trial");
        QCOMPARE(b.ask("Confirm"), "done");
        QCOMPARE(b.stand.run(u"status"_s), 0);
        QVERIFY(b.stand.said.startsWith("on: "));
        QCOMPARE(b.stand.run(u"unload"_s), 0); // systemctl stop
        QVERIFY(!there());
        QCOMPARE(b.written().on, true);
        QCOMPARE(b.stand.run(u"back"_s), 0); // a timer that comes late
        QVERIFY(!there());
        QCOMPARE(b.stand.run(u"status"_s), 1);
        QCOMPARE(b.stand.run(u"load"_s), 0);
        QVERIFY(there());
        QCOMPARE(b.stand.run(u"off"_s), 0); // for good
        QVERIFY(!there());
        QCOMPARE(b.written().on, false);
        QCOMPARE(b.written().rules.size(), wanted().rules.size());
        QCOMPARE(b.stand.run(u"sing"_s), 2);
    }

    void full() // it can't be written: it isn't kept, and it goes back
    {
        QCOMPARE(b.apply(wanted()), "trial");
        QVERIFY(chmod(b.path("etc").toUtf8().constData(), 0500) == 0);
        QCOMPARE(b.ask("Confirm"), geteuid() == 0 ? "done" : "write");
        QVERIFY(chmod(b.path("etc").toUtf8().constData(), 0700) == 0);
        if (geteuid() != 0)
            QTRY_VERIFY_WITH_TIMEOUT(!there(), 4000);
    }

    void rests() // nobody asks: it ends, and whoever asks later starts it again
    {
        b.end();
        b.begin(1);
        QTRY_COMPARE_WITH_TIMEOUT(b.engine.state(), QProcess::NotRunning, 4000);
        QCOMPARE(b.engine.exitCode(), 0);
    }

    void watching()
    {
        QCOMPARE(b.ask("Watch"), "denied"); // nobody confirmed anything
        QCOMPARE(b.apply(wanted()), "trial");
        QCOMPARE(b.ask("Confirm"), "done");
        QCOMPARE(b.ask("Watch"), "off");
        NEEDS_MODULE("nft_log")
        NEEDS_MODULE("nft_limit")
        NEEDS_MODULE("nfnetlink_log")
        Config c = wanted(1);
        c.notices = true;
        QCOMPARE(b.apply(c), "trial");
        QCOMPARE(b.ask("Confirm"), "done");
        QCOMPARE(b.ask("Watch"), "done");
        QList<QVariantList> heard;
        const QString name = QStringLiteral(APP_ID) + u".Engine"_s;
        m_heard = &heard;
        QVERIFY(b.client(One).connect(name, u"/Engine"_s, name, u"Blocked"_s, this, SLOT(blocked(QDBusMessage))));
        const QString me = b.client(One).baseService();
        auto lie = QDBusMessage::createSignal(u"/org/freedesktop/DBus"_s, u"org.freedesktop.DBus"_s, u"NameOwnerChanged"_s);
        QVERIFY(b.client(Two).send(lie << me << me << QString())); // only the bus knows who left
        QTest::qWait(100);
        tcp(Home, 22);
        QTRY_VERIFY(!heard.isEmpty());
        QCOMPARE(heard[0], (QVariantList{false, QVariant::fromValue(quint16(22)), u"192.168.88.1"_s, u"lab0"_s}));
        QDBusConnection::disconnectFromBus(One);
        QTest::qWait(200);
        QVERIFY(b.state(Two).contains(u"works"_s));
        QVERIFY(Log().fd() >= 0); // it let go of the kernel
        m_heard = nullptr;
    }

public Q_SLOTS:
    void blocked(const QDBusMessage &m)
    {
        if (m_heard) // it is also run as a test
            m_heard->append(m.arguments());
    }

private:
    QList<QVariantList> *m_heard = nullptr;
};

int main(int argc, char **argv)
{
    Lab::enter();
    Lab::second();
    QCoreApplication app(argc, argv);
    TestEngine test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_engine.moc"
