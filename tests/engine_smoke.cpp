// SPDX-License-Identifier: GPL-3.0-only
#include <rebuild/Document.h>
#include <QApplication>
#include <QTemporaryDir>
#include <QDebug>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) { qCritical() << "Failed:" << #x; return EXIT_FAILURE; } } while (0)
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    app.setApplicationName(QStringLiteral("RebuildStudioTest"));
    rebuild::Document doc(64,64);
    CHECK(doc.layers().size()==1);
    CHECK(doc.projection().size()==QSize(64,64));
    CHECK(doc.projection().pixelColor(32,32).alpha()==0);
    rebuild::Brush brush; brush.color=Qt::red; brush.size=12;
    CHECK(doc.stroke({QPointF(12,32),QPointF(52,32)},brush));
    CHECK(doc.projection().pixelColor(32,32).red()>200);
    CHECK(doc.projection().pixelColor(32,32).alpha()>200);
    CHECK(doc.addLayer("Blue"));
    CHECK(doc.renameLayer(1, "Renamed"));
    CHECK(doc.layers()[1].name == "Renamed");
    CHECK(!doc.renameLayer(1, "  "));
    CHECK(!doc.renameLayer(-1, "Invalid"));
    brush.color=Qt::blue;
    CHECK(doc.stroke({QPointF(32,32)},brush));
    CHECK(doc.projection().pixelColor(32,32).blue()>200);
    CHECK(doc.setLayerVisible(1,false));
    CHECK(doc.projection().pixelColor(32,32).red()>200);
    CHECK(doc.setLayerVisible(1,true));
    CHECK(doc.setLayerOpacity(1,50));
    auto mixed=doc.projection().pixelColor(32,32);
    CHECK(mixed.red()>50 && mixed.blue()>50);
    CHECK(doc.setLayerOpacity(1,100));
    CHECK(doc.setLayerAlphaLocked(1,true));
    CHECK(doc.stroke({QPointF(5,5)},brush));
    CHECK(doc.projection().pixelColor(5,5).alpha()==0);
    CHECK(doc.setLayerAlphaLocked(1,false));
    brush.eraser=true;
    CHECK(doc.stroke({QPointF(32,32)},brush));
    CHECK(doc.projection().pixelColor(32,32).red()>200);
    CHECK(!doc.selectLayer(-1));
    QTemporaryDir temp;
    CHECK(temp.isValid() && doc.exportPng(temp.filePath("result.png")));
    CHECK(QImage(temp.filePath("result.png")).size()==QSize(64,64));
    qInfo() << "Native engine smoke test passed";
    return EXIT_SUCCESS;
}
