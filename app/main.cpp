#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QDir>
#include <QStandardPaths>
#include <QDebug>

#include "app_paths.h"
#include "bank_controller.h"

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("WouldyMods"));
    QCoreApplication::setApplicationName(QStringLiteral("FmodBankTools"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.0.1"));

    // 所有读写位于 Documents 目录（Info.plist 已开启文件共享）。
    QString root = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (root.isEmpty())
        root = QDir::homePath() + QStringLiteral("/Documents");

    AppPaths paths(root);
    QString layoutError;
    if (!paths.ensureLayout(&layoutError))
        qWarning() << "[FmodBankTools] ensureLayout failed:" << layoutError;

    BankController controller(paths);

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("backend"), &controller);
    engine.loadFromModule(QStringLiteral("FmodBankTools"), QStringLiteral("Main"));
    if (engine.rootObjects().isEmpty())
        return -1;

    return app.exec();
}
