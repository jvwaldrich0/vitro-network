// SPDX-License-Identifier: GPL-3.0-or-later
// The service that says when a new device is in a network of the person.
#include "watch.h"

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
        fputs("vitro-networkd doesn't run as root.\n", stderr);
        return 1;
    }
    umask(0077);
    QCoreApplication app(argc, argv);
    app.setApplicationName(u"vitro-networkd"_s);
    app.setApplicationVersion(QStringLiteral(APP_VERSION));
    QTranslator plurals, translator;
    if (plurals.load(u":/i18n/vitro-network_en.qm"_s)) // "1 device", "2 devices"
        app.installTranslator(&plurals);
    if (translator.load(QLocale(), u"vitro-network"_s, u"_"_s, u":/i18n"_s))
        app.installTranslator(&translator);
    QCommandLineParser parser;
    parser.setApplicationDescription(u"Tells when a new device is in your network, for Vitro Network. It sends nothing to the network."_s);
    parser.addHelpOption();
    parser.addVersionOption();
    parser.process(app);

    Watch watch;
    if (!watch.claim()) {
        qWarning("There is no session bus, or another program has the name " APP_ID);
        return 1;
    }
    QObject::connect(&watch, &Watch::idle, &app, &QCoreApplication::quit, Qt::QueuedConnection);
    return watch.start() ? app.exec() : 1;
}
