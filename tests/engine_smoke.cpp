// SPDX-License-Identifier: GPL-3.0-only
#include <rebuild/Document.h>
#include <QApplication>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QDebug>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) { qCritical() << "Failed:" << #x; return EXIT_FAILURE; } } while (0)
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    app.setApplicationName(QStringLiteral("RebuildStudioTest"));
    QStandardPaths::setTestModeEnabled(true);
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
    // Reordering changes the native composition, not merely the list.
    rebuild::Document layers(64,64);
    rebuild::Brush solid; solid.size=12; solid.color=Qt::red;
    CHECK(layers.stroke({QPointF(32,32)},solid));
    CHECK(layers.addLayer("Top"));
    solid.color=Qt::blue;
    CHECK(layers.stroke({QPointF(32,32)},solid));
    CHECK(layers.sampleColor(QPoint(32,32)).blue()>200);
    CHECK(layers.moveLayer(1,0));
    CHECK(layers.activeLayer()==0);
    CHECK(layers.layers()[0].name=="Top");
    CHECK(layers.sampleColor(QPoint(32,32)).red()>200);
    CHECK(layers.sampleColor(QPoint(32,32),false).blue()>200);
    CHECK(!layers.layerThumbnail(0).isNull());
    CHECK(layers.moveLayer(0,1));
    CHECK(layers.activeLayer()==1);
    CHECK(layers.sampleColor(QPoint(32,32)).blue()>200);
    CHECK(layers.removeLayer(1));
    CHECK(layers.activeLayer()==0 && layers.layers().size()==1);
    CHECK(layers.sampleColor(QPoint(32,32)).red()>200);
    CHECK(!layers.removeLayer(0));
    CHECK(!layers.moveLayer(0,2));
    CHECK(!layers.sampleColor(QPoint(-1,0)).isValid());

    // Painting is constrained by the native selection mask.
    rebuild::Document selected(64,64);
    CHECK(!selected.hasSelection());
    CHECK(selected.selectionCoverage(QPoint(0,0))==255);
    CHECK(selected.selectRectangle(QRect(-5,0,37,64)));
    CHECK(selected.selectionBounds()==QRect(0,0,32,64));
    CHECK(selected.selectionCoverage(QPoint(16,32))==255);
    CHECK(selected.selectionCoverage(QPoint(48,32))==0);
    solid.color=Qt::red;
    CHECK(selected.stroke({QPointF(8,32),QPointF(56,32)},solid));
    CHECK(selected.sampleColor(QPoint(16,32)).red()>200);
    CHECK(selected.sampleColor(QPoint(48,32)).alpha()==0);
    CHECK(selected.invertSelection());
    CHECK(selected.selectionCoverage(QPoint(16,32))==0);
    CHECK(selected.selectionCoverage(QPoint(48,32))==255);
    solid.color=Qt::blue;
    CHECK(selected.stroke({QPointF(8,32),QPointF(56,32)},solid));
    CHECK(selected.sampleColor(QPoint(16,32)).red()>200);
    CHECK(selected.sampleColor(QPoint(48,32)).blue()>200);
    selected.selectAll();
    CHECK(selected.selectionBounds()==QRect(0,0,64,64));
    CHECK(selected.invertSelection());
    CHECK(selected.hasSelection() && selected.selectionBounds().isEmpty());
    CHECK(selected.stroke({QPointF(16,16)},solid));
    CHECK(selected.sampleColor(QPoint(16,16)).alpha()==0);
    selected.clearSelection();
    CHECK(!selected.hasSelection() && !selected.invertSelection());
    CHECK(selected.stroke({QPointF(16,16)},solid));
    CHECK(selected.sampleColor(QPoint(16,16)).blue()>200);
    // Contiguous fill stops at a painted barrier. Merged sampling can
    // read the barrier on a different layer, while writing only the active one.
    rebuild::Document fills(64,64);
    CHECK(fills.selectRectangle(QRect(30,0,4,64)));
    CHECK(fills.fill(Qt::black));
    fills.clearSelection();
    CHECK(fills.addLayer("Bucket"));
    CHECK(fills.floodFill(QPoint(4,4),Qt::red,0,true));
    CHECK(fills.sampleColor(QPoint(4,4),false).red()>200);
    CHECK(fills.sampleColor(QPoint(50,4),false).alpha()==0);
    CHECK(fills.selectRectangle(QRect(40,10,12,12)));
    CHECK(fills.fill(Qt::blue,50));
    QColor translucent=fills.sampleColor(QPoint(45,15),false);
    CHECK(translucent.blue()>200 && translucent.alpha()>100 && translucent.alpha()<150);
    CHECK(fills.sampleColor(QPoint(55,15),false).alpha()==0);
    CHECK(!fills.floodFill(QPoint(-1,0),Qt::green));
    fills.clearSelection();

    // Native inheritance clips the upper layer against lower composite alpha.
    rebuild::Document clip(64,64);
    solid.color=Qt::red;
    CHECK(clip.stroke({QPointF(15,15)},solid));
    CHECK(clip.addLayer("Clipped"));
    CHECK(clip.fill(Qt::blue));
    CHECK(clip.sampleColor(QPoint(45,45)).blue()>200);
    CHECK(clip.setLayerClipping(1,true));
    CHECK(clip.layers()[1].alphaInherited);
    CHECK(clip.sampleColor(QPoint(15,15)).blue()>200);
    CHECK(clip.sampleColor(QPoint(45,45)).alpha()==0);
    CHECK(clip.sampleColor(QPoint(45,45),false).blue()>200);
    CHECK(clip.setLayerClipping(1,false));
    CHECK(clip.sampleColor(QPoint(45,45)).blue()>200);
    CHECK(!clip.setLayerClipping(0,true));

    // Selected pixels move with their mask; unselected pixels remain.
    rebuild::Document transformed(64,64);
    CHECK(transformed.selectRectangle(QRect(8,8,8,12)));
    CHECK(transformed.fill(Qt::red));
    CHECK(transformed.selectRectangle(QRect(48,48,4,4)));
    CHECK(transformed.fill(Qt::blue));
    CHECK(transformed.selectRectangle(QRect(8,8,8,12)));
    CHECK(transformed.transformSelection(QPointF(16,16)));
    CHECK(transformed.selectionBounds()==QRect(24,24,8,12));
    CHECK(transformed.sampleColor(QPoint(10,10),false).alpha()==0);
    CHECK(transformed.sampleColor(QPoint(27,29),false).red()>200);
    CHECK(transformed.sampleColor(QPoint(49,49),false).blue()>200);
    CHECK(transformed.transformSelection(QPointF(),2,2));
    CHECK(transformed.selectionBounds().width()>=15);
    CHECK(transformed.selectionBounds().height()>=23);
    CHECK(transformed.transformSelection(QPointF(),1,1,90));
    CHECK(transformed.selectionBounds().width()>transformed.selectionBounds().height());
    CHECK(transformed.sampleColor(QPoint(28,30),false).red()>200);
    CHECK(transformed.sampleColor(QPoint(49,49),false).blue()>200);
    CHECK(!transformed.transformSelection(QPointF(),0,1));
    CHECK(transformed.setLayerAlphaLocked(0,true));
    CHECK(!transformed.transformSelection(QPointF(1,1)));
    transformed.clearSelection();
    CHECK(!transformed.transformSelection(QPointF(1,1)));
    // The filter registry must expose installed, native plugins.
    rebuild::Document effects(64,64);
    const auto catalog = effects.filters();
    QStringList ids;
    for (const auto &info : catalog) ids.append(info.id);
    for (const auto &id : {"invert","desaturate","gaussian blur","sharpen",
                           "unsharp","pixelize","posterize","threshold"})
        CHECK(ids.contains(QString::fromLatin1(id)));
    CHECK(effects.fill(Qt::red));
    const QImage original = effects.projection();
    rebuild::FilterRequest invert{"invert",0,{}};
    CHECK(effects.previewFilter(invert)==original);
    CHECK(effects.applyFilter(invert) && effects.projection()==original);
    invert.intensity=50;
    const QImage half = effects.previewFilter(invert);
    CHECK(!half.isNull());
    const auto mid = half.pixelColor(32,32);
    CHECK(mid.red()>90 && mid.red()<170 && mid.green()>90 && mid.green()<170);
    CHECK(effects.projection()==original);
    invert.intensity=100;
    CHECK(effects.selectRectangle(QRect(0,0,32,64)));
    const QImage full = effects.previewFilter(invert);
    CHECK(!full.isNull());
    CHECK(full.pixelColor(16,32).green()>200 && full.pixelColor(16,32).red()<30);
    CHECK(full.pixelColor(48,32).red()>200 && full.pixelColor(48,32).green()<30);
    CHECK(effects.projection()==original);
    CHECK(effects.applyFilter(invert));
    CHECK(effects.projection()==full);
    CHECK(!effects.applyFilter({"not-a-filter",100,{}}));
    CHECK(!effects.applyFilter({"gaussian blur",100,{{"horizRadius",-1}}}));
    CHECK(effects.previewFilter({"invert",101,{}}).isNull());
    CHECK(effects.projection()==full);
    effects.clearSelection();
    CHECK(effects.addLayer("Effect top"));
    CHECK(effects.fill(Qt::blue));
    CHECK(effects.setLayerOpacity(1,50));
    const QImage composited = effects.previewFilter(invert);
    CHECK(!composited.isNull() && composited!=effects.projection());
    CHECK(effects.applyFilter(invert));
    CHECK(effects.projection()==composited);
    CHECK(!effects.previewFilter({"gaussian blur",100,{{"horizRadius",3},{"vertRadius",3}}}).isNull());
    // Native preset discovery, pressure and persistent favorites.
    rebuild::Document nativeLight(64,64), nativeHeavy(64,64);
    CHECK(nativeLight.initializeBrushPresets());
    const auto brushes = nativeLight.brushPresets();
    CHECK(!brushes.isEmpty());
    QString nativeId;
    for (const auto &entry : brushes) {
        CHECK(!entry.id.isEmpty() && entry.engine=="paintbrush");
        if (entry.name.contains("Basic-5 Size",Qt::CaseInsensitive)) nativeId=entry.id;
    }
    CHECK(!nativeId.isEmpty());
    CHECK(nativeLight.setBrushFavorite(nativeId,true));
    CHECK(nativeHeavy.initializeBrushPresets());
    bool favoriteFound=false;
    for (const auto &entry : nativeHeavy.brushPresets(true))
        if (entry.id==nativeId) favoriteFound=entry.favorite;
    CHECK(favoriteFound);
    CHECK(nativeHeavy.setBrushFavorite(nativeId,false));
    for (const auto &entry : nativeLight.brushPresets(true)) CHECK(entry.id!=nativeId);
    CHECK(!nativeLight.setBrushFavorite("missing",true));
    const QVector<rebuild::StrokeSample> jitter{
        {QPointF(8,32),0.2,0}, {QPointF(24,45),0.5,10},
        {QPointF(40,19),0.8,20}, {QPointF(56,32),1.0,30}};
    const auto smooth=rebuild::Document::stabilizeStroke(jitter,100);
    CHECK(smooth.size()==jitter.size());
    CHECK(smooth.first().position==jitter.first().position);
    CHECK(smooth.last().position==jitter.last().position);
    CHECK(qAbs(smooth[1].position.y()-32)<13);
    CHECK(smooth[1].pressure==jitter[1].pressure && smooth[1].timeMs==jitter[1].timeMs);
    CHECK(rebuild::Document::stabilizeStroke(jitter,0)[1].position==jitter[1].position);
    rebuild::Brush nativeBrush;
    nativeBrush.color=Qt::red;
    nativeBrush.size=24;
    const QImage blank=nativeHeavy.projection();
    CHECK(nativeLight.strokePreset(nativeId,{{QPointF(32,32),0.2,0}},nativeBrush));
    CHECK(nativeHeavy.strokePreset(nativeId,{{QPointF(32,32),1.0,0}},nativeBrush));
    CHECK(nativeHeavy.projection()!=blank);
    CHECK(nativeHeavy.projection()!=nativeLight.projection());
    CHECK(!nativeHeavy.strokePreset(nativeId,{{QPointF(32,32),1.1,0}},nativeBrush));
    CHECK(nativeHeavy.addLayer("Selected brush"));
    CHECK(nativeHeavy.selectRectangle(QRect(0,0,32,64)));
    CHECK(nativeHeavy.strokePreset(nativeId,jitter,nativeBrush,50));
    CHECK(nativeHeavy.sampleColor(QPoint(48,32),false).alpha()==0);
    QTemporaryDir temp;
    CHECK(temp.isValid() && doc.exportPng(temp.filePath("result.png")));
    CHECK(QImage(temp.filePath("result.png")).size()==QSize(64,64));
    qInfo() << "Native engine smoke test passed";
    return EXIT_SUCCESS;
}
