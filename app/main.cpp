// SPDX-License-Identifier: GPL-3.0-only
#include "EditorWindow.h"
#include <QApplication>
#include <QMessageBox>
#include <exception>
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    app.setApplicationName(QStringLiteral("RebuildStudio"));
    app.setOrganizationName(QStringLiteral("RebuildStudio"));
    try {
        EditorWindow window;
        window.show();
        return app.exec();
    } catch (const std::exception &e) {
        QMessageBox::critical(nullptr,QStringLiteral("Rebuild Studio"),QString::fromUtf8(e.what()));
        return 1;
    }
}
