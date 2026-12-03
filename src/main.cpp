// uta — listen to a Japanese song one line at a time.

#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QUrl>

#include "backend.h"
#include "theme.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("uta");
    app.setApplicationVersion("0.1.0");
    app.setOrganizationName("uta");

    // The window matches uta.desktop, so the compositor's app_id, the launcher
    // entry, and the installed icon all point at the same thing.
    app.setDesktopFileName("uta");
    app.setWindowIcon(QIcon::fromTheme("uta"));

    // Installed before the window loads, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes under it.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    Backend backend;
    if (argc > 1)
        backend.openPath(QString::fromLocal8Bit(argv[1]));

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    return app.exec();
}
