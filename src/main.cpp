#include "mainwindow.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("Hertzlocker"));
    QCoreApplication::setApplicationName(QStringLiteral("Hertzlocker"));
    MainWindow window;
    window.show();
    return application.exec();
}