#include "mainwindow.h"

#include "version.h"

#include <QApplication>
#include <QIcon>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("IP 切换器"));
    QApplication::setApplicationVersion(
        QLatin1String(IPSWITCHER_VERSION_STR));
    QApplication::setOrganizationName(QStringLiteral("LocalTools"));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/assets/app-icon.png")));

    MainWindow window;
    window.show();
    return app.exec();
}
