#include "mainwindow.h"
#include <QApplication>
#include <QFile>
#include <QIcon>
#include <QStyleFactory>
#include <QStyleHints>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setStyle(QStyleFactory::create("Fusion"));
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    app.styleHints()->setColorScheme(Qt::ColorScheme::Light);
#endif
    app.setWindowIcon(QIcon(":/logo.png"));
    QFile style(":/style.qss");
    if (style.open(QIODevice::ReadOnly))
        app.setStyleSheet(QString::fromUtf8(style.readAll()));

    MainWindow window(app.arguments().contains("--inmemory"));
    window.show();
    return app.exec();
}
