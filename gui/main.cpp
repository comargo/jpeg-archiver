#include "maindialog.h"
#include <jpeg_archiver_version.h>
#include <QApplication>
#include <QIcon>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    QApplication::setOrganizationName("Cyril Margorin");
    QApplication::setOrganizationDomain("tower.pp.ru");
    QApplication::setApplicationName("jpeg-archiver");
    QApplication::setApplicationDisplayName(QApplication::tr("JPEG Archiver"));
    QApplication::setApplicationVersion(QStringLiteral(JPEG_ARCHIVER_VERSION));
    // The desktop file is ru.pp.tower.jpeg-archiver.desktop (Wayland app id).
    QGuiApplication::setDesktopFileName(QStringLiteral("ru.pp.tower.jpeg-archiver"));
    QIcon icon;
    for (const int size : {16, 24, 32, 48, 64, 128, 256})
        icon.addFile(QStringLiteral(":/app-icons/%1.png").arg(size), QSize(size, size));
    QApplication::setWindowIcon(icon);
    MainDialog w;
    w.show();

    return a.exec();
}
