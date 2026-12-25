// SPDX-License-Identifier: GPL-3.0-or-later
#include "desk.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QGuiApplication>
#include <QIcon>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickImageProvider>
#include <QTranslator>
#include <unistd.h>

using namespace Qt::StringLiterals;

class Icons : public QQuickImageProvider
{
public:
    Icons()
        : QQuickImageProvider(Pixmap)
    {
    }
    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &wanted) override
    {
        const QSize side = wanted.isValid() ? wanted : QSize(32, 32);
        const QPixmap pixmap = (id.startsWith(u'/') ? QIcon(id) : QIcon::fromTheme(id, QIcon::fromTheme(u"application-x-executable"_s))).pixmap(side, 1);
        *size = pixmap.size();
        return pixmap;
    }
};

// There is one window. The service, the island and a second start ask it to show itself.
class Door : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroNetwork.Window")

public:
    using QObject::QObject;

public Q_SLOTS:
    Q_SCRIPTABLE void Show(const QString &page) { Q_EMIT asked(page); } // "traffic", "ports", "devices", "quality", or nothing

Q_SIGNALS:
    void asked(const QString &page);
};

int main(int argc, char *argv[])
{
    if (geteuid() == 0) {
        fputs("Vitro Network doesn't run as root, and doesn't need to.\n", stderr);
        return 1;
    }
    QGuiApplication app(argc, argv);
    app.setOrganizationName(u"vitro-network"_s);
    app.setApplicationName(u"vitro-network"_s);
    app.setApplicationVersion(QStringLiteral(APP_VERSION));
    app.setDesktopFileName(QStringLiteral(APP_ID));
    app.setApplicationDisplayName(u"Vitro Network"_s);
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral(APP_ID), QIcon(u":/icon.svg"_s)));

    QTranslator plurals, translator;
    if (plurals.load(u":/i18n/vitro-network_en.qm"_s)) // "1 connection", "2 connections"
        app.installTranslator(&plurals);
    if (translator.load(QLocale(), u"vitro-network"_s, u"_"_s, u":/i18n"_s))
        app.installTranslator(&translator);

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption which(u"page"_s, u"The page to open: traffic, ports, devices or quality. None of them asks anything of the network by itself"_s, u"page"_s);
    parser.addOption(which);
    parser.process(app);

    Door door;
    const QString name = QStringLiteral(APP_ID) + u".Window"_s;
    auto bus = QDBusConnection::sessionBus();
    bus.registerObject(u"/Window"_s, &door, QDBusConnection::ExportScriptableContents);
    if (bus.isConnected() && !bus.registerService(name)) {
        bus.call(QDBusMessage::createMethodCall(name, u"/Window"_s, name, u"Show"_s) << parser.value(which));
        return 0;
    }
    Desk desk;
    QQmlApplicationEngine engine;
    engine.addImageProvider(u"icon"_s, new Icons);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.setInitialProperties({{u"desk"_s, QVariant::fromValue(&desk)}});
    engine.loadFromModule("VitroNetwork", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    const auto come = [&](const QString &page) { QMetaObject::invokeMethod(engine.rootObjects().constFirst(), "come", QVariant(page)); };
    QObject::connect(&door, &Door::asked, &app, come);
    if (parser.isSet(which))
        come(parser.value(which));
    return app.exec();
}

#include "main.moc"
