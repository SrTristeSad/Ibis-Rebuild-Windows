// SPDX-License-Identifier: GPL-3.0-only
#include "EditorWindow.h"
#include <QApplication>
#include <QMessageBox>
#include <QTimer>
#include <exception>
int legacyMain(int argc,char **argv) {
    QApplication app(argc,argv);
    app.setApplicationName(QStringLiteral("RebuildStudio"));
    app.setOrganizationName(QStringLiteral("RebuildStudio"));
    const bool verifyInstall=app.arguments().contains(QStringLiteral("--verify-install"));
    try {
        EditorWindow window;
        window.show();
        if(verifyInstall)QTimer::singleShot(0,&app,&QCoreApplication::quit);
        return app.exec();
    } catch (const std::exception &e) {
        if(verifyInstall)return 1;
        QMessageBox::critical(nullptr,QStringLiteral("Rebuild Studio"),QString::fromUtf8(e.what()));
        return 1;
    }
}
