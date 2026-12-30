// SPDX-License-Identifier: GPL-3.0-or-later
// The real window, with the real engine in the network of the test, or with one that says strange things.
#include "desk.h"
#include "fake.h"

#include <QApplication>
#include <QClipboard>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStandardPaths>

using namespace Fire;
using namespace Lab;

static const std::string Cable = "01234567-89ab-cdef-0123-456789abcdef";

namespace
{
QStringList warnings;
void noteDown(QtMsgType type, const QMessageLogContext &, const QString &text)
{
    if (type == QtFatalMsg)
        fprintf(stderr, "%s\n%s\n", qPrintable(warnings.join(u'\n')), qPrintable(text));
    if (type >= QtWarningMsg && !text.contains("portal"_L1) && !text.contains("propagateSizeHints"_L1) && !text.contains("locale"_L1) && !text.contains("platform plugin"_L1) && !text.contains("raise()"_L1) && !text.contains("requestActivate"_L1))
        warnings << text;
}

struct Glass { // the window, and somebody in front of it
    std::unique_ptr<Desk> desk = std::make_unique<Desk>();
    std::unique_ptr<QQmlApplicationEngine> engine = std::make_unique<QQmlApplicationEngine>();
    QQuickWindow *window = nullptr;

    Glass()
    {
        engine->setInitialProperties({{u"desk"_s, QVariant::fromValue(desk.get())}});
        engine->loadFromModule("WaldrichFirewall", "Main");
        window = qobject_cast<QQuickWindow *>(engine->rootObjects().value(0));
        if (!window || !QTest::qWaitForWindowExposed(window))
            qFatal("no window");
        window->requestActivate();
        desk->setWatched(true); // offscreen nobody sees it
        if (!QTest::qWaitFor([&] { return desk->now()[u"known"_s].toBool(); }, 10'000))
            qFatal("it asks forever");
        QTest::qWait(300);
    }
    ~Glass()
    {
        engine.reset();
        desk.reset();
    }
    template<typename Match> static QQuickItem *find(QQuickItem *in, const Match &match)
    {
        if (!in->isVisible())
            return nullptr;
        if (match(in))
            return in;
        const auto children = in->childItems();
        for (QQuickItem *child : children)
            if (QQuickItem *found = find(child, match))
                return found;
        return nullptr;
    }
    template<typename Match> QQuickItem *find(const Match &match) const { return find(window->contentItem(), match); }
    QQuickItem *button(const QString &text) const
    {
        QQuickItem *last = nullptr; // what is on top
        find([&](QQuickItem *item) {
            const QMetaObject *meta = item->metaObject();
            const bool clicks = meta->indexOfSignal("clicked()") >= 0 || meta->indexOfSignal("toggled(bool)") >= 0 || meta->indexOfMethod("choose()") >= 0;
            if (item->isEnabled() && clicks && (item->property("text").toString() == text || item->property("label").toString() == text || item->property("modelData").toMap().value(u"name"_s) == text))
                last = item;
            return false;
        });
        return last;
    }
    void hit(const QQuickItem *item) const { QTest::mouseClick(window, Qt::LeftButton, {}, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint()); }
    bool click(const QString &text, int most = 3000) const
    {
        QQuickItem *item = nullptr;
        if (!QTest::qWaitFor([&] { return (item = button(text)); }, most))
            return false;
        QTest::qWait(350); // until it stands still
        if ((item = button(text)))
            hit(item);
        return item;
    }
    bool pickInMenu(const QString &text) const // the choices of a menu aren't buttons
    {
        QTest::qWait(250);
        const auto within = [](const QQuickItem *i) {
            for (; i; i = i->parentItem())
                if (i->property("menu").isValid() && i->property("items").isValid())
                    return true;
            return false;
        };
        const auto *item = find([&](QQuickItem *item) { return item->inherits("QQuickText") && item->property("text").toString() == text && within(item); });
        if (item)
            hit(item);
        QTest::qWait(250);
        return item;
    }
    bool says(const QString &text, int most = 4000) const
    {
        return QTest::qWaitFor([&] { return find([&](QQuickItem *item) { return item->property("text").toString().contains(text); }) != nullptr; }, most);
    }
    QString rich() const // nothing that a stranger wrote is read as a page
    {
        const auto *item = find([&](QQuickItem *item) { return item->property("textFormat").isValid() && item->property("textFormat").toInt() != Qt::PlainText && item->inherits("QQuickText"); });
        return item ? item->property("text").toString() + u'!' : QString();
    }
    QString title() const
    {
        const auto *item = find([](QQuickItem *item) { return item->objectName() == "title"_L1; });
        return item ? item->property("text").toString() : QString();
    }
    void key(Qt::Key key, Qt::KeyboardModifiers with = {}) const
    {
        QTest::keyClick(window, key, with);
        QTest::qWait(60);
    }
    void type(const QString &text) const
    {
        for (const QChar c : text)
            QTest::keyClick(window, c.toLatin1());
        QTest::qWait(60);
    }
    void go(const QString &page) const
    {
        QMetaObject::invokeMethod(window, "come", QVariant(page));
        QTest::qWait(300);
    }
    bool asking() const { return window->property("sheetOpen").toBool(); }
    QVariantMap door(int port) const
    {
        for (int i = 0; i < desk->programs()->count(); ++i)
            if (desk->programs()->at(i)[u"port"_s] == port)
                return desk->programs()->at(i);
        return {};
    }
};
}

class TestWindow : public QObject
{
    Q_OBJECT
    Bench b;
    Fake fake;

    static Config wanted(bool on = true)
    {
        Config c = Config::usual();
        c.on = on;
        c.networks = {{Cable, true}};
        return c;
    }
    void begin()
    {
        b.begin();
        b.stand.manager.set({{u"lab0"_s, QString::fromStdString(Cable)}});
    }
    void real()
    {
        begin();
        QCOMPARE(b.apply(wanted()), "trial");
        QCOMPARE(b.ask("Confirm"), "done");
    }

private Q_SLOTS:
    void initTestCase()
    {
        qInstallMessageHandler(noteDown);
        Client::program = u"/nonexistent"_s;
        if (Lab::trouble.isEmpty()) {
            door(SOCK_STREAM, 22);
            door(SOCK_STREAM, 4321);
        }
        b.stand.trial = 4;
        QVERIFY(b.stand.stand());
    }
    void init() { warnings.clear(); }
    void cleanup()
    {
        b.end();
        Fake::go();
        QTest::qWait(50);
        fake.asked.clear();
        fake.answer = u"trial"_s;
        QCOMPARE(warnings.join(u'\n'), QString());
    }

    void withoutTheEngine()
    {
        Glass g;
        QCOMPARE(g.title(), u"Nothing is protected yet"_s);
        QVERIFY(g.says(u"./install.sh --engine"_s));
        QVERIFY(g.click(u"Copy"_s));
        QCOMPARE(QGuiApplication::clipboard()->text(), u"./install.sh --engine"_s);
        QVERIFY(!g.says(u"Protecting"_s, 300) && !g.says(u"is on"_s, 100) && !g.button(u"Turn on…"_s));
        g.go(u"rules"_s);
        QVERIFY(g.says(u"KDE Connect"_s) && !g.button(u"New rule"_s));
        g.key(Qt::Key_N, Qt::ControlModifier);
        QVERIFY(!g.asking());
        g.go(u"programs"_s);
        QVERIFY(g.says(u"Nothing keeps others out now"_s));
        QCOMPARE(g.rich(), QString());
    }

    void theFirstTime()
    {
        NEEDS_NETWORK
        begin();
        Glass g;
        QCOMPARE(g.title(), u"The firewall is off"_s);
        QTRY_VERIFY(g.desk->nets().size() == 1);
        QVERIFY(g.click(u"Turn on…"_s));
        QVERIFY(g.says(u"Where are you?"_s) && g.says(u"Network 0"_s));
        QVERIFY(b.stand.asked.isEmpty());
        QVERIFY(g.click(u"Turn on…"_s));
        QVERIFY(g.says(u"Nobody in the network will reach these any more"_s)); // 22 and 4321
        QVERIFY(b.stand.asked.isEmpty());
        g.key(Qt::Key_Return); // Enter alone isn't a yes
        QTest::qWait(300);
        QVERIFY(!g.asking() && b.stand.asked.isEmpty());
        QVERIFY(g.click(u"Turn on…"_s)); // now in the bar, or on the page
        QVERIFY(g.click(u"Try it for 20 seconds"_s));
        QTRY_VERIFY(g.desk->now()[u"mine"_s].toBool());
        QCOMPARE(b.stand.asked.join(u' '), QStringLiteral(APP_ID ".on"));
        QCOMPARE(tcp(Home, 22), 's');
        QVERIFY(g.says(u"Does everything still work?"_s));
        const int left = g.desk->left();
        QVERIFY(left > 0 && left <= 4);
        QTRY_VERIFY(g.desk->left() < left); // it is seen to count
        QVERIFY(!QFile::exists(b.path("etc/rules.json")));
        QVERIFY(g.click(u"It works, keep it"_s, 500));
        QTRY_COMPARE(g.title(), u"The firewall is on"_s);
        QVERIFY(g.says(u"Protecting"_s));
        QTest::qWait(4300);
        QCOMPARE(tcp(Home, 22), 's');
        const Config c = b.written();
        QVERIFY(c.on && c.networks == wanted().networks && c.rules == wanted().rules);
        QVERIFY(!g.desk->dirty());

        QVERIFY(g.click(u"Turn off…"_s));
        QVERIFY(g.click(u"Turn it off"_s));
        QTRY_COMPARE(g.title(), u"The firewall is off"_s);
        QCOMPARE(tcp(Home, 22), 'o');
        QVERIFY(!g.says(u"Protecting"_s, 100));
    }

    void nobodyAnswers()
    {
        NEEDS_NETWORK
        real();
        Glass g;
        QTRY_COMPARE(g.title(), u"The firewall is on"_s);
        g.go(u"rules"_s);
        g.key(Qt::Key_N, Qt::ControlModifier);
        QVERIFY(g.says(u"New rule"_s));
        QTest::qWait(300);
        g.key(Qt::Key_Return);
        QVERIFY(g.says(u"A port is a number"_s));
        g.type(u"4320-4330"_s);
        g.key(Qt::Key_Return);
        QTRY_VERIFY(!g.asking());
        QVERIFY(g.desk->dirty() && g.says(u"ports 4320 to 4330"_s));
        QCOMPARE(tcp(Home, 4321), 's'); // not yet
        g.key(Qt::Key_S, Qt::ControlModifier);
        QTRY_VERIFY(g.desk->now()[u"mine"_s].toBool());
        QCOMPARE(tcp(Home, 4321), 'o');
        QVERIFY(g.says(u"so it went back"_s, 7000));
        QCOMPARE(tcp(Home, 4321), 's');
        QVERIFY(g.desk->dirty()); // what was wanted is still there
        QCOMPARE(b.written().rules.size(), 3);
        g.key(Qt::Key_S, Qt::ControlModifier);
        QTRY_VERIFY(g.desk->now()[u"mine"_s].toBool());
        QTest::qWait(400);
        g.key(Qt::Key_Return); // the keyboard is on "Go back"
        QTRY_COMPARE(tcp(Home, 4321), 's');
        QTRY_VERIFY(!g.desk->now()[u"trial"_s].toBool());
        QVERIFY(g.desk->dirty());
        QVERIFY(g.click(u"Discard"_s));
        QVERIFY(!g.desk->dirty());
        QCOMPARE(g.desk->rules()->count(), 3);
        b.stand.answer = Stand::No; // the password is wrong, or was closed
        g.desk->remove(0);
        QTest::qWait(300);
        g.desk->apply(true);
        QTRY_VERIFY(!g.desk->busy());
        QVERIFY(g.desk->dirty());
    }

    void editor()
    {
        QVERIFY(fake.come());
        fake.say(Fake::on(wanted()));
        Glass g;
        g.go(u"rules"_s);
        QVERIFY(g.click(u"New rule"_s));
        QTest::qWait(300);
        QVERIFY(g.click(u"UDP"_s) && g.click(u"TCP"_s));
        QVERIFY(g.click(u"One address"_s) && g.click(u"Public"_s) && g.click(u"Keep out"_s));
        g.type(u"10.0.0.300"_s);
        QVERIFY(g.click(u"Add"_s));
        QVERIFY(g.says(u"A port is a number"_s));
        g.type(u"70000"_s);
        QVERIFY(g.click(u"Add"_s));
        QVERIFY(g.says(u"A port is a number"_s) && g.asking());
        g.key(Qt::Key_A, Qt::ControlModifier);
        g.type(u"53"_s);
        QVERIFY(g.click(u"Add"_s));
        QVERIFY(g.says(u"That isn't an address"_s));
        g.key(Qt::Key_A, Qt::ControlModifier);
        g.type(u"10.0.0.0/8"_s);
        QVERIFY(g.click(u"Home"_s) && g.click(u"Public"_s) && g.click(u"Add"_s)); // neither
        QVERIFY(g.says(u"at least one kind"_s));
        QVERIFY(g.click(u"Public"_s) && g.click(u"Add"_s));
        QTRY_VERIFY(!g.asking());
        // a service, from the list
        QVERIFY(g.click(u"New rule"_s) && g.click(u"A known service…"_s));
        QTest::qWait(200);
        g.type(u"ssh"_s);
        g.key(Qt::Key_Return);
        QVERIFY(g.says(u"22 TCP"_s) && g.click(u"From this computer"_s) && g.click(u"Anywhere"_s) && g.click(u"Add"_s));
        QTRY_VERIFY(!g.asking());
        g.desk->apply(true);
        QTRY_COMPARE(fake.wanted.rules.size(), 5);
        Rule rule;
        rule.allow = rule.home = false;
        rule.away = rule.udp = true;
        rule.first = rule.last = 53;
        rule.from = Rule::Only;
        QVERIFY(Address::parse("10.0.0.0/8", rule.only));
        QVERIFY(fake.wanted.rules[3] == rule);
        rule = {};
        rule.out = true;
        rule.service = "ssh";
        rule.from = Rule::Anywhere;
        QVERIFY(fake.wanted.rules[4] == rule);
        QCOMPARE(g.rich(), QString());
    }

    void hostileRules_data()
    {
        QTest::addColumn<QVariantMap>("change");
        QTest::addColumn<QString>("wrong");
        const auto row = [](const char *name, const QVariantMap &change, const char *wrong) { QTest::newRow(name) << change << QString::fromLatin1(wrong); };
        row("words", {{u"ports"_s, u"22; flush ruleset"_s}}, "ports");
        row("zero", {{u"ports"_s, u"0"_s}}, "ports");
        row("backwards", {{u"ports"_s, u"90-80"_s}}, "ports");
        row("long", {{u"ports"_s, QString(100000, u'1')}}, "ports");
        row("other digits", {{u"ports"_s, u"\u0662\u0662"_s}}, "ports");
        row("no protocol", {{u"tcp"_s, false}}, "ports");
        row("service", {{u"service"_s, u"ssh\" accept"_s}}, "ports");
        row("address", {{u"from"_s, u"only"_s}, {u"address"_s, u"1.2.3.4 accept"_s}}, "address");
        row("everybody", {{u"from"_s, u"only"_s}, {u"address"_s, u"0.0.0.0/0"_s}}, "address");
        row("nowhere", {{u"home"_s, false}}, "networks");
        row("good", {}, "");
    }
    void hostileRules()
    {
        QFETCH(QVariantMap, change);
        QFETCH(QString, wrong);
        Desk desk;
        QVariantMap rule = desk.blank(false, 7777);
        rule.insert(change);
        QCOMPARE(desk.save(-1, rule), wrong);
        QCOMPARE(desk.rules()->count(), wrong.isEmpty() ? 4 : 3);
    }

    void programs() // what the page says is what happens
    {
        NEEDS_NETWORK
        real();
        Glass g;
        g.go(u"programs"_s);
        QTRY_COMPARE(g.door(22)[u"group"_s].toString(), u"kept"_s);
        QCOMPARE(tcp(Home, 22), 's');
        QVERIFY(g.says(u"Kept out by the firewall"_s));
        // let in, by its menu
        QTRY_COMPARE_WITH_TIMEOUT(g.door(4321)[u"group"_s].toString(), u"kept"_s, 4000);
        const auto *row = g.find([](QQuickItem *item) { return item->property("text").toString() == u"4321"_s; });
        QVERIFY(row);
        g.hit(row);
        QVERIFY(g.pickInMenu(u"Let it in…"_s));
        QVERIFY(g.says(u"Port or range"_s) && g.click(u"Add"_s));
        QTRY_VERIFY(g.desk->dirty());
        g.desk->apply(true);
        QTRY_VERIFY(g.desk->now()[u"mine"_s].toBool());
        g.desk->keep();
        QTRY_COMPARE(g.door(4321)[u"group"_s].toString(), u"open"_s);
        QCOMPARE(g.door(4321)[u"who"_s].toString(), u"local"_s);
        QCOMPARE(tcp(Home, 4321), 'o');
        QCOMPARE(tcp(Away, 4321), 's');
        // and out again: the rule that was only about it goes
        g.desk->shut(false, 4321);
        QCOMPARE(g.desk->rules()->count(), 3);
        // one that another rule lets in with others gets a rule of its own
        g.desk->shut(false, 1716);
        QCOMPARE(g.desk->rules()->count(), 4);
        QVERIFY(!g.desk->rules()->at(3)[u"allow"_s].toBool());
        g.desk->open(false, 1716);
        QCOMPARE(g.desk->rules()->count(), 3);
        // the rules are taken away: it is all open, whatever the rules say
        QVERIFY(Nft::run(noTable()));
        QTRY_COMPARE_WITH_TIMEOUT(g.door(22)[u"group"_s].toString(), u"open"_s, 8000);
        g.go(u"firewall"_s);
        QTRY_COMPARE(g.title(), u"The firewall isn't protecting"_s);
        QVERIFY(g.says(u"Not protecting"_s));
    }

    void warns()
    {
        NEEDS_NETWORK
        real();
        QCOMPARE(wish('t', Home, Here, 22), 's');
        QVERIFY(Nft::run(noTable()));
        QCOMPARE(tcp(Home, 22), 'o'); // somebody works by SSH, from now on
        b.end();
        QVERIFY(fake.come());
        fake.say(Fake::on(wanted(false)));
        Glass g;
        const auto risks = [&](const char *word) { return g.desk->risks(true).join(u'|').contains(QLatin1String(word)); };
        QTRY_VERIFY(risks("by SSH now"));
        QVERIFY(risks("192.168.88.1"));
        QVERIFY(!risks("KDE Connect"));
        const int phone = door(SOCK_STREAM, 1716);
        QTRY_VERIFY_WITH_TIMEOUT(!g.door(1716).isEmpty(), 5000);
        QVERIFY(!risks("KDE Connect")); // it is let in
        g.desk->remove(0);
        QVERIFY(risks("KDE Connect"));
        g.desk->discard();
        g.desk->setNetwork(QString::fromStdString(Cable), false); // public
        QVERIFY(risks("KDE Connect"));
        g.desk->discard();
        QVERIFY(!risks("the browser"));
        g.desk->choose(u"outOpen"_s, false);
        QVERIFY(risks("the browser"));
        QVERIFY(g.desk->risks(false).isEmpty());
        g.desk->discard();
        fake.say(Fake::on(wanted(true))); // the present rules keep SSH out already: nothing changes for who is in
        QTRY_VERIFY(g.desk->now()[u"on"_s].toBool());
        QVERIFY(!risks("SSH"));
        waiting.removeOne(phone);
        close(phone);
    }

    void others()
    {
        QVERIFY(fake.come());
        QJsonObject s = Fake::on(wanted());
        s[u"others"_s] = QJsonArray{u"ufw <b>x</b>"_s};
        s[u"forwarded"_s] = QJsonArray{QJsonObject{{u"udp"_s, false}, {u"first"_s, 22}, {u"last"_s, 22}}, QJsonObject{{u"udp"_s, false}, {u"first"_s, 0}, {u"last"_s, 0}}};
        fake.say(s);
        Glass g;
        QVERIFY(g.says(u"Another firewall works here too"_s) && g.says(u"ufw <b>x</b> also decides"_s));
        QVERIFY(g.says(u"Ports of containers don't go through these rules"_s));
        QCOMPARE(g.rich(), QString());
        if (Lab::trouble.isEmpty())
            QTRY_COMPARE(g.door(22)[u"group"_s].toString(), u"docker"_s);
        // another user confirmed them
        fake.say({{u"details"_s, false}, {u"set"_s, true}, {u"on"_s, true}, {u"works"_s, true}});
        QVERIFY(g.says(u"The rules are of another user"_s));
        QVERIFY(!g.button(u"Turn off…"_s) && !g.window->property("editable").toBool());
        if (Lab::trouble.isEmpty())
            QTRY_COMPARE(g.door(22)[u"group"_s].toString(), u"unknown"_s);
        QTest::qWait(100);
        fake.state = Fake::on(wanted());
        QVERIFY(g.click(u"Show them…"_s));
        QVERIFY(QTest::qWaitFor([&] { return fake.asked.contains(u"State"_s); }));
        QTRY_VERIFY(g.window->property("editable").toBool());
        fake.state = {{u"details"_s, false}, {u"set"_s, true}, {u"on"_s, true}, {u"works"_s, true}};
        g.desk->refresh(); // without the password it isn't told again, and stays
        QTest::qWait(300);
        QVERIFY(g.window->property("editable").toBool());
        fake.say(fake.state); // they changed
        QTRY_VERIFY(!g.window->property("editable").toBool());
        // the window looks again while the password is typed
        fake.slow = true;
        for (const bool right : {false, true}) {
            fake.typing = {};
            QVERIFY(g.click(u"Show them…"_s));
            QTRY_COMPARE(fake.typing.type(), QDBusMessage::MethodCallMessage);
            g.desk->refresh();
            QTest::qWait(300);
            Fake::bus().send(right ? fake.typing.createReply(QString::fromUtf8(QJsonDocument(Fake::on(wanted())).toJson())) : fake.typing.createErrorReply(QDBusError::NoReply, u"late"_s));
            QTest::qWait(300);
            QCOMPARE(g.window->property("editable").toBool(), right);
            QVERIFY(g.desk->now()[u"answers"_s].toBool());
        }
        fake.slow = false;
        // what isn't true isn't said
        for (const char *trouble : {"file", "gone", "altered", "left", "<img src=x>"}) {
            fake.say(Fake::on(wanted(), QString::fromLatin1(trouble)));
            QTRY_COMPARE(g.title(), u"The firewall isn't protecting"_s);
            QVERIFY(!g.says(u"Protecting"_s, 50));
        }
        fake.say({});
        QTRY_VERIFY(g.title() != u"The firewall is on"_s && !g.says(u"Protecting"_s, 50));
    }

    void files()
    {
        QVERIFY(fake.come());
        fake.say(Fake::on(wanted()));
        Glass g;
        QTemporaryDir folder;
        const QString path = folder.path() + u"/rules.json"_s;
        g.desk->choose(u"notices"_s, true);
        g.desk->remove(2);
        QVERIFY(g.desk->exportTo(QUrl::fromLocalFile(path)));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadWrite));
        const QByteArray text = file.readAll();
        QVERIFY(!text.contains(Cable.c_str())); // which networks somebody has isn't for others
        g.desk->discard();
        QVERIFY(!g.desk->dirty());
        QVERIFY(g.desk->importFrom(QUrl::fromLocalFile(path)));
        QVERIFY(g.desk->dirty() && g.desk->rules()->count() == 2 && g.desk->draft()[u"notices"_s].toBool());
        QVERIFY(g.desk->nets().constFirst().toMap()[u"home"_s].toBool());
        for (const QByteArray &bad : {QByteArray(), QByteArray("{}"), text + "x", QByteArray(text).replace("\"any\"", "7").replace("local", "loc"), QByteArray(200000, ' ') + text}) {
            file.resize(0);
            file.seek(0);
            file.write(bad);
            file.flush();
            QVERIFY(!g.desk->importFrom(QUrl::fromLocalFile(path)));
            QCOMPARE(g.desk->rules()->count(), 2);
        }
        QVERIFY(!g.desk->exportTo(QUrl::fromLocalFile(u"/proc/nowhere/x.json"_s)));
    }

    void narrow() // nothing sticks out, on no page
    {
        QVERIFY(fake.come());
        QJsonObject s = Fake::on(wanted());
        s[u"others"_s] = QJsonArray{u"firewalld"_s};
        fake.say(s);
        Glass g;
        for (const int width : {380, 700, 1080}) {
            g.window->resize(width, 640);
            for (const QString &page : {u"firewall"_s, u"rules"_s, u"programs"_s, u"options"_s}) {
                g.go(page);
                const auto *out = g.find([&](QQuickItem *item) {
                    if (!item->inherits("QQuickText") || item->width() <= 0 || item->opacity() == 0)
                        return false;
                    const auto box = item->mapRectToScene(QRectF(0, 0, qMin(item->width(), item->property("contentWidth").toDouble()), 1));
                    return box.left() < -1 || box.right() > width + 1;
                });
                QVERIFY2(!out, qPrintable(u"%1 at %2: %3"_s.arg(page).arg(width).arg(out ? out->property("text").toString() : QString())));
            }
            g.key(Qt::Key_N, Qt::ControlModifier);
            QTest::qWait(350);
            QVERIFY(g.asking());
            g.key(Qt::Key_Escape);
            QTRY_VERIFY(!g.asking());
        }
    }
};

int main(int argc, char **argv)
{
    Lab::enter();
    Lab::second();
    qputenv("DBUS_SYSTEM_BUS_ADDRESS", qgetenv("DBUS_SESSION_BUS_ADDRESS")); // the real one is never asked
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    QStandardPaths::setTestModeEnabled(true);
    QApplication app(argc, argv);
    TestWindow test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_window.moc"
