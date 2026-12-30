#include "mainwindow.h"
#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    MainWindow::configureApplication(app);

    MainWindow window(app.arguments().contains("--inmemory"));
    window.show();
    return app.exec();
}
