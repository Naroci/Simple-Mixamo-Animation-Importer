#include "window.h"
#include <QApplication>
#include <QLocale>
#include <QSurfaceFormat>
int main(int argc, char **argv) {
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    QSurfaceFormat::setDefaultFormat(format);
    QApplication app(argc, argv);
    QApplication::setApplicationName("SimpleAnimImport");
    QApplication::setOrganizationName("SimpleAnimImport");
    QLocale::setDefault(QLocale::c());
    QApplication::setStyle("Fusion");
    Window window;
    window.show();
    if (argc > 1)
        QTimer::singleShot(0, &window,
                           [&window, path = QString::fromLocal8Bit(argv[1])] { window.openModel(path); });
    return app.exec();
}
