#include "mainwindow.h"
#include "theme.h"

#include <QApplication>
#include <QSettings>

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("Hertzlocker"));
    QCoreApplication::setApplicationName(QStringLiteral("Hertzlocker"));
    QSettings settings;
    ThemeController themeController(application, settings);
    MainWindow window(themeController);
    window.show();
    return application.exec();
}