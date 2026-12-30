// SPDX-License-Identifier: GPL-3.0-or-later
// The service that tells the desktop how the firewall is, and who was kept out. It has no right that its person doesn't have.
#include "keeper.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QLocale>
#include <QTranslator>
#include <sys/stat.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

int main(int argc, char *argv[])
{
    if (geteuid() == 0) {
        fputs("waldrich-firewalld doesn't run as root.\n", stderr);
        return 1;
    }
    umask(0077);
    QCoreApplication app(argc, argv);
    app.setApplicationName(u"waldrich-firewalld"_s);
    app.setApplicationVersion(QStringLiteral(APP_VERSION));
    QTranslator plurals, translator;
    if (plurals.load(u":/i18n/waldrich-firewall_en.qm"_s))
        app.installTranslator(&plurals);
    if (translator.load(QLocale(), u"waldrich-firewall"_s, u"_"_s, u":/i18n"_s))
        app.installTranslator(&translator);
    QCommandLineParser parser;
    parser.setApplicationDescription(u"Tells the desktop whether the firewall works and who it kept out, for Waldrich Firewall"_s);
    parser.addHelpOption();
    parser.addVersionOption();
    parser.process(app);

    Keeper keeper;
    if (!keeper.claim()) {
        qWarning("There is no session bus, or another program has the name " APP_ID);
        return 1;
    }
    return app.exec();
}
