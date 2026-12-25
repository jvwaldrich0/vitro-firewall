// SPDX-License-Identifier: GPL-3.0-or-later
#include "desk.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QApplication>
#include <QIcon>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QTranslator>
#include <unistd.h>

using namespace Qt::StringLiterals;

// There is one window. The service, the island and a second start ask it to show itself.
class Entrance : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroFirewall.Window")

public:
    using QObject::QObject;

public Q_SLOTS:
    Q_SCRIPTABLE void Show(const QString &page) { Q_EMIT asked(page); } // "firewall", "rules", "programs", "options", or nothing

Q_SIGNALS:
    void asked(const QString &page);
};

int main(int argc, char *argv[])
{
    if (geteuid() == 0) {
        fputs("Vitro Firewall doesn't run as root. A small part of it does, and asks for the password itself.\n", stderr);
        return 1;
    }
    QApplication app(argc, argv);
    app.setOrganizationName(u"vitro-firewall"_s);
    app.setApplicationName(u"vitro-firewall"_s);
    app.setApplicationVersion(QStringLiteral(APP_VERSION));
    app.setDesktopFileName(QStringLiteral(APP_ID));
    app.setApplicationDisplayName(u"Vitro Firewall"_s);
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral(APP_ID), QIcon(u":/icon.svg"_s)));

    QTranslator plurals, translator;
    if (plurals.load(u":/i18n/vitro-firewall_en.qm"_s)) // "1 rule", "2 rules"
        app.installTranslator(&plurals);
    if (translator.load(QLocale(), u"vitro-firewall"_s, u"_"_s, u":/i18n"_s))
        app.installTranslator(&translator);

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption which(u"page"_s, u"The page to open: firewall, rules, programs or options. None of them changes anything by itself"_s, u"page"_s);
    parser.addOption(which);
    parser.process(app);

    Entrance door;
    const QString name = QStringLiteral(APP_ID) + u".Window"_s;
    auto bus = QDBusConnection::sessionBus();
    bus.registerObject(u"/Window"_s, &door, QDBusConnection::ExportScriptableContents);
    if (bus.isConnected() && !bus.registerService(name)) {
        bus.call(QDBusMessage::createMethodCall(name, u"/Window"_s, name, u"Show"_s) << parser.value(which));
        return 0;
    }
    Desk desk;
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.setInitialProperties({{u"desk"_s, QVariant::fromValue(&desk)}});
    engine.loadFromModule("VitroFirewall", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    const auto come = [&](const QString &page) { QMetaObject::invokeMethod(engine.rootObjects().constFirst(), "come", QVariant(page)); };
    QObject::connect(&door, &Entrance::asked, &app, come);
    if (parser.isSet(which))
        come(parser.value(which));
    return app.exec();
}

#include "main.moc"
