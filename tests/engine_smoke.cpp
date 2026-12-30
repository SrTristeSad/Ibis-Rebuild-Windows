// SPDX-License-Identifier: GPL-3.0-only
#include <rebuild/Document.h>
#include <rebuild/CanvasGeometry.h>
#include <rebuild/LayerPixels.h>
#include <rebuild/SelectionMasks.h>
#include <rebuild/ScreenTone.h>
#include <rebuild/PanelMask.h>
#include <rebuild/TextFlow.h>
#include <QApplication>
#include <QLineF>
#include <QTemporaryDir>
#include <QSet>
#include <QFile>
#include <QDataStream>
#include <QStandardPaths>
#include <QDebug>
#include <cstdlib>
#include <cstdio>
#include <exception>
#include <cstring>
#include <vector>
#include <algorithm>
#include <QDir>
#include <QByteArray>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); std::fflush(stderr); return EXIT_FAILURE; } } while (0)

using rebuild::GuideType;
static int test_text_flow(){
    using rebuild::TextFlow;
    QFont font;
    font.setPixelSize(24);
    const QString word="Janela";
    const int width=qCeil(QFontMetricsF(font).horizontalAdvance(word))+3;
    const QString paragraph=word+" "+word;
    const QString source=paragraph+"\n\n"+word+"\n";
    const auto free=TextFlow::wrap(source,font,0,0);
    CHECK(free.lines.join('\n')==source);
    const auto flow=TextFlow::wrap(source,font,0,width);
    CHECK(flow.lines.size()==5&&flow.lines.at(0)==word&&flow.lines.at(1)==word);
    CHECK(flow.lines.at(2).isEmpty()&&flow.lines.at(3)==word&&flow.lines.at(4).isEmpty());
    CHECK(flow.centerOffset(width,0)<0&&flow.centerOffset(width,1)==0&&flow.centerOffset(width,2)>0);
    const QString accent=QStringLiteral("a\u0301");
    const auto narrow=TextFlow::wrap(accent+accent,font,1,1);
    CHECK(narrow.lines.size()==2&&narrow.lines.first()==accent&&narrow.lines.last()==accent);
    const QString joined=word.repeated(6);
    const auto longWord=TextFlow::wrap(joined,font,0,width);
    CHECK(longWord.lines.size()>1&&longWord.lines.join(QString())==joined);
    CHECK(TextFlow::wrap(paragraph,font,0,width*4).lines.size()==1);
    return EXIT_SUCCESS;
}

static int test_vertical_flow(){
    using rebuild::TextFlow;
    const QString word="ABC";
    const QString original="ABC DEF\r\n\r\nGHI\n";
    const auto flow=TextFlow::vertical(original,20,0,80);
    CHECK(flow.lines.join('\n')=="ABC\nDEF\n\nGHI\n");
    CHECK(flow.advance==60&&flow.centerOffset(80,0)==-10&&
          flow.centerOffset(80,1)==0&&flow.centerOffset(80,2)==10);
    CHECK(TextFlow::vertical(word,20,0,60).lines.size()==1);
    CHECK(TextFlow::vertical(word,20,1,60).lines.join('\n')=="AB\nC");
    CHECK(TextFlow::vertical(word,20,-2,56).lines.size()==1);
    CHECK(TextFlow::vertical("ABC DEF",20,0,0).lines.join('\n')=="ABC DEF");
    const QString a=QStringLiteral("a\u0301"),b=QStringLiteral("\U0001F600");
    const auto narrow=TextFlow::vertical(a+b+a,24,0,1);
    CHECK(narrow.lines.size()==3&&narrow.lines.first()==a&&narrow.lines.at(1)==b&&narrow.lines.last()==a);
    const auto longWord=TextFlow::vertical(word.repeated(100),12,0,84);
    CHECK(longWord.lines.size()==43&&longWord.lines.join(QString())==word.repeated(100));
    return EXIT_SUCCESS;
}

static int test_span_flow(){
    using namespace rebuild;
    const QString text=QStringLiteral("AB   CDEFG\n\n\U0001F600YZ");
    const QVector<TextSpan> spans{{1,8,700,1,Qt::red},{12,3,400,0,Qt::blue}};
    const auto test=[&](const TextFlow &flow){
        const auto projected=flow.projected(spans);
        TextSettings t;t.content=flow.lines.join('\n');t.spans=projected;
        if(!t.validTypography())return false;
        QString red,blue;
        for(const auto &s:projected){
            auto value=t.content.mid(s.start,s.length);
            if(s.color==QColor(Qt::red)&&s.weight==700&&s.italic==1)red+=value;
            if(s.color==QColor(Qt::blue)&&s.weight==400&&s.italic==0)blue+=value;
        }
        return red.remove(' ')=="BCDEF"&&blue==QStringLiteral("\U0001F600Y");
    };
    QFont font;font.setPixelSize(24);
    CHECK(test(TextFlow::wrap(text,font,0,32,spans)));
    CHECK(test(TextFlow::vertical(text,20,0,40)));
    CHECK(test(TextFlow::wrap(text,font,0,800,spans)));
    CHECK(TextFlow::slice(spans,8,1).first().length==1);
    CHECK(TextFlow::slice(spans,9,3).isEmpty());
    return EXIT_SUCCESS;
}

static int test_extended_spans(){
    using namespace rebuild;
    TextSettings base;base.content="A WIDE B";base.fontSize=24;base.fontFamily="Arial";
    base.position={30,90};base.color=Qt::black;
    Document doc(460,180);CHECK(doc.addTextLayer("Title",base));
    const auto plain=doc.projection();
    TextSpan s;s.start=2;s.length=4;s.fontFamily="Times New Roman";
    auto styled=base;styled.spans.append(s);
    const auto serif=doc.previewTextObject(1,0,styled);
    CHECK(!serif.isNull()&&serif!=plain);
    styled.spans[0].fontSize=54;
    const auto large=doc.previewTextObject(1,0,styled);
    CHECK(!large.isNull()&&large!=serif);
    styled.spans[0].outlineWidth=3;styled.spans[0].outlineColor=QColor(Qt::red);
    CHECK(doc.setTextLayer(1,styled));
    const auto edged=doc.projection();CHECK(edged!=large);
    int red=0;
    for(int y=0;y<edged.height();++y)for(int x=0;x<edged.width();++x){
        const auto c=edged.pixelColor(x,y);
        if(c.alpha()>128&&c.red()>150&&c.green()<70&&c.blue()<70)++red;
    }
    CHECK(red>20);
    auto off=styled;off.spans[0].outlineWidth=0;
    CHECK(doc.previewTextObject(1,0,off)==large);
    CHECK(doc.undo()&&doc.projection()==plain&&doc.redo()&&doc.projection()==edged);
    auto bad=styled;bad.spans[0].fontSize=513;CHECK(!doc.setTextLayer(1,bad));
    bad=styled;bad.spans[0].outlineWidth=65;CHECK(!doc.setTextLayer(1,bad));
    bad=styled;bad.spans[0].fontFamily="   ";CHECK(!doc.setTextLayer(1,bad));
    QTemporaryDir dir;CHECK(dir.isValid());
    const auto name=dir.filePath("selection.rebuild");CHECK(doc.saveProject(name));
    auto loaded=Document::openProject(name);
    CHECK(loaded&&loaded->textLayer(1)&&loaded->textLayer(1)->spans==styled.spans&&loaded->projection()==edged);
    QFile file(name);CHECK(file.open(QIODevice::ReadOnly));auto bytes=file.readAll();file.close();
    CHECK(bytes.size()>12&&bytes[11]==9);
    bytes[11]=8;QFile wrong(dir.filePath("old.rebuild"));CHECK(wrong.open(QIODevice::WriteOnly));
    CHECK(wrong.write(bytes)==bytes.size());wrong.close();CHECK(!Document::openProject(wrong.fileName()));
    const auto flow=TextFlow::vertical(styled.content,24,0,72,styled.spans,24);
    const auto runs=flow.projected(styled.spans);
    CHECK(runs.size()==4);
    QString joined;
    for(const auto &run:runs){
        CHECK(run.sameStyle(styled.spans.first()));
        joined+=flow.lines.join('\n').mid(run.start,run.length);
    }
    CHECK(joined=="WIDE");
    return EXIT_SUCCESS;
}

static int test_panel_mask(){
    rebuild::PanelMask mask;
    CHECK(mask.empty()&&!mask.add(QPolygonF{}));
    QPolygonF a,b;
    a<<QPointF(-32,-18)<<QPointF(4,-18)<<QPointF(4,18)<<QPointF(-32,18);
    b<<QPointF(-4,18)<<QPointF(32,18)<<QPointF(14,-18)<<QPointF(-4,-18);
    CHECK(mask.add(a)&&mask.add(b));
    const QSize size(80,50);
    const auto alpha=mask.coverage(size,size);
    CHECK(!alpha.isNull()&&alpha.format()==QImage::Format_Alpha8);
    rebuild::Document doc(80,50);
    CHECK(doc.setSelectionMask(alpha));
    CHECK(doc.selectionCoverage(QPoint(40,25))==255);
    CHECK(doc.selectionCoverage(QPoint(16,25))==255);
    CHECK(doc.selectionCoverage(QPoint(66,10))==0);
    CHECK(doc.selectionCoverage(QPoint(66,40))==255);
    QImage clipped(40,25,QImage::Format_ARGB32_Premultiplied);
    clipped.fill(Qt::transparent);
    {QPainter p(&clipped);p.translate(20,12.5);p.scale(.5,.5);
        p.setClipRect(QRectF(-40,-25,44,50));mask.intersect(p);
        p.fillRect(QRectF(-40,-25,80,50),Qt::red);}
    CHECK(clipped.pixelColor(16,12)==QColor(Qt::red));
    CHECK(!qAlpha(clipped.pixel(30,12))&&!qAlpha(clipped.pixel(0,0)));
    return EXIT_SUCCESS;
}

static int test_screen_tone(){
    using Tone=rebuild::ScreenTone;
    QImage source(160,160,QImage::Format_ARGB32_Premultiplied);source.fill(Qt::red);
    Tone tone;tone.spacing=16;tone.angle=0;tone.density=40;
    std::vector<QImage> shapes;
    for(int pattern=Tone::Dots;pattern<=Tone::Cross;++pattern){
        tone.pattern=pattern;
        const auto full=tone.render(source,source.size());
        CHECK(!full.isNull()&&std::find(shapes.begin(),shapes.end(),full)==shapes.end());
        shapes.push_back(full);
        qint64 total=0;
        for(int y=0;y<160;++y)for(int x=0;x<160;++x)total+=qAlpha(full.pixel(x,y));
        CHECK(std::abs(total/(160.*160*255)-.4)<.03);
        const QRect region(37,29,21,15);
        CHECK(full.copy(region)==tone.render(source.copy(region),region.size(),region.topLeft()));
    }
    tone.density=100;tone.originalColor=true;
    CHECK(tone.render(source,source.size())==source);
    source.setPixelColor(23,42,QColor(40,70,130,91));source.setPixelColor(12,1,Qt::transparent);
    tone.density=0;tone.whitePaper=true;
    const auto paper=tone.render(source,source.size());
    CHECK(paper.pixelColor(23,42)==QColor(255,255,255,91)&&!qAlpha(paper.pixel(12,1)));
    tone.whitePaper=false;tone.originalColor=false;tone.luminance=true;tone.density=100;
    source.setPixelColor(0,0,Qt::black);source.setPixelColor(1,0,Qt::white);
    const auto shaded=tone.render(source,source.size());
    CHECK(shaded.pixelColor(0,0)==QColor(Qt::black)&&shaded.pixel(1,0)==0);
    tone.luminance=false;tone.density=40;
    const auto small=tone.render(source.scaled(10,10),source.size());
    CHECK(std::abs(qAlpha(small.pixel(6,6))-102)<=1);
    tone.spacing=0;
    CHECK(tone.render(source,source.size()).isNull());
    return EXIT_SUCCESS;
}

static int test_layers() {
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
    CHECK(!doc.renameLayer(1, QString(1025, QChar('x'))));
    CHECK(!doc.addLayer(QString(1025, QChar('x'))));
    CHECK(doc.layers().size()==2);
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

    // Layer copies retain independent native pixels and metadata.
    rebuild::Document copies(64,64);
    CHECK(copies.fill(Qt::red));
    CHECK(copies.duplicateLayer(0)&&copies.layers().size()==2&&copies.activeLayer()==1);
    CHECK(copies.sampleColor({32,32},false).red()>200);
    CHECK(copies.selectRectangle(QRect(0,0,32,64)));
    CHECK(copies.clearLayerPixels(1));
    CHECK(copies.sampleColor({16,32},false).alpha()==0);
    CHECK(copies.sampleColor({48,32},false).red()>200);
    CHECK(copies.selectLayer(0)&&copies.sampleColor({16,32},false).red()>200);
    CHECK(copies.undo()&&copies.selectLayer(1)&&copies.sampleColor({16,32},false).red()>200);
    CHECK(copies.redo()&&copies.sampleColor({16,32},false).alpha()==0);
    CHECK(copies.setLayerAlphaLocked(1,true)&&!copies.clearLayerPixels(1));
    CHECK(copies.blendModes().size()>=15);
    CHECK(copies.setLayerBlend(1,"diff")&&copies.layers()[1].blend=="diff");
    CHECK(copies.undo()&&copies.layers()[1].blend=="normal");
    rebuild::TextSettings text;text.content="Layer copy";text.position={8,30};
    CHECK(copies.addTextLayer("Text",text));
    CHECK(copies.duplicateLayer(2)&&copies.textObjectCount(3)==1);
    auto edited=*copies.textLayer(3);edited.content="Changed";
    CHECK(copies.setTextLayer(3,edited));
    CHECK(copies.textLayer(2)->content==text.content);
    CHECK(copies.undo()&&copies.textLayer(3)->content==text.content);
    CHECK(copies.undo()&&copies.layers().size()==3);
    CHECK(copies.redo()&&copies.textLayer(3)->content==text.content);
    QTemporaryDir temp;
    CHECK(temp.isValid() && doc.exportPng(temp.filePath("result.png")));
    CHECK(QImage(temp.filePath("result.png")).size()==QSize(64,64));
    return EXIT_SUCCESS;
}

static int test_selection() {
    rebuild::Brush solid; solid.size=12;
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
    CHECK(selected.selectionBounds()==QRect(32,0,32,64));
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
    CHECK(selected.selectionCoverage(QPoint(0,0))==0);
    CHECK(selected.invertSelection() && selected.selectionBounds()==QRect(0,0,64,64));
    CHECK(selected.undo() && selected.selectionBounds().isEmpty());
    CHECK(selected.redo() && selected.selectionBounds()==QRect(0,0,64,64));
    CHECK(selected.invertSelection() && selected.selectionBounds().isEmpty());
    CHECK(selected.stroke({QPointF(16,16)},solid));
    CHECK(selected.sampleColor(QPoint(16,16)).alpha()==0);
    selected.clearSelection();
    CHECK(!selected.hasSelection() && !selected.invertSelection());
    CHECK(selected.stroke({QPointF(16,16)},solid));
    CHECK(selected.sampleColor(QPoint(16,16)).blue()>200);
    rebuild::Document shapes(64,64);
    CHECK(shapes.selectEllipse(QRectF(8,8,40,32)));
    CHECK(shapes.selectionCoverage(QPoint(28,24))==255);
    CHECK(shapes.selectionCoverage(QPoint(8,8))==0);
    CHECK(shapes.selectionOutline().contains(QPointF(28,24)));
    CHECK(!shapes.selectionOutline().contains(QPointF(9,9)));
    CHECK(shapes.selectPolygon({{4,4},{56,4},{4,56}}));
    CHECK(shapes.selectionCoverage(QPoint(12,12))==255);
    CHECK(shapes.selectionCoverage(QPoint(48,48))==0);
    CHECK(shapes.selectionOutline().contains(QPointF(12,12)));
    CHECK(!shapes.selectionOutline().contains(QPointF(48,48)));
    CHECK(shapes.undo() && shapes.selectionCoverage(QPoint(28,24))==255);
    CHECK(shapes.redo() && shapes.selectionCoverage(QPoint(12,12))==255);
    const int shapeHistory=shapes.historyIndex();
    CHECK(!shapes.selectPolygon({{1,1},{2,2}}));
    CHECK(!shapes.selectEllipse(QRectF(100,100,10,10)));
    CHECK(shapes.historyIndex()==shapeHistory);
    CHECK(shapes.selectEllipse(QRectF(-12,-12,32,32)));
    CHECK(shapes.selectionCoverage(QPoint(4,4))==255);
    CHECK(shapes.selectionBounds().left()==0);
    CHECK(shapes.invertSelection());
    CHECK(shapes.selectionCoverage(QPoint(4,4))==0);
    CHECK(shapes.selectionCoverage(QPoint(48,48))==255);

    using rebuild::SelectionCombine;
    rebuild::SelectionOptions settings;
    settings.antialias=false;
    rebuild::Document combinations(64,64);
    settings.combine=SelectionCombine::Subtract;
    CHECK(!combinations.selectRectangle(QRect(0,0,8,8),settings));
    CHECK(!combinations.hasSelection());
    settings.combine=SelectionCombine::Add;
    CHECK(combinations.selectRectangle(QRect(8,8,16,16),settings));
    CHECK(combinations.selectEllipse(QRectF(32,32,16,16),settings));
    CHECK(combinations.selectionCoverage(QPoint(16,16))==255);
    CHECK(combinations.selectionCoverage(QPoint(40,40))==255);
    CHECK(combinations.selectionCoverage(QPoint(28,28))==0);
    settings.combine=SelectionCombine::Subtract;
    CHECK(combinations.selectRectangle(QRect(8,8,16,16),settings));
    CHECK(combinations.selectionCoverage(QPoint(16,16))==0);
    CHECK(combinations.selectionCoverage(QPoint(40,40))==255);
    CHECK(combinations.undo() && combinations.selectionCoverage(QPoint(16,16))==255);
    CHECK(combinations.redo() && combinations.selectionCoverage(QPoint(16,16))==0);
    settings.combine=SelectionCombine::Intersect;
    CHECK(combinations.selectPolygon({{34,34},{46,34},{34,46}},settings));
    CHECK(combinations.selectionCoverage(QPoint(36,36))==255);
    CHECK(combinations.selectionCoverage(QPoint(44,44))==0);
    CHECK(combinations.selectRectangle(QRect(0,0,2,2),settings));
    CHECK(combinations.hasSelection() && combinations.selectionBounds().isEmpty());
    CHECK(combinations.undo() && combinations.selectionCoverage(QPoint(36,36))==255);

    // Feather is a native fractional mask, survives project save/load, and
    // is undoable without modifying any layer pixels.
    settings.combine=SelectionCombine::Replace;
    settings.featherPixels=4;
    const QImage blank=combinations.projection();
    CHECK(combinations.selectRectangle(QRect(16,16,24,24),settings));
    const int partial=combinations.selectionCoverage(QPoint(15,28));
    CHECK(partial>0 && partial<255);
    CHECK(combinations.selectionCoverage(QPoint(28,28))==255);
    CHECK(combinations.selectionCoverage(QPoint(4,4))==0);
    CHECK(combinations.projection()==blank);
    CHECK(combinations.featherSelection(3));
    CHECK(combinations.undo() && combinations.selectionCoverage(QPoint(15,28))==partial);
    const int edgeHistory=combinations.historyIndex();
    CHECK(!combinations.featherSelection(0) && !combinations.featherSelection(65));
    settings.featherPixels=65;
    CHECK(!combinations.selectRectangle(QRect(0,0,10,10),settings));
    CHECK(combinations.historyIndex()==edgeHistory);
    QTemporaryDir selectionTemp; CHECK(selectionTemp.isValid());
    CHECK(combinations.saveProject(selectionTemp.filePath("soft.rebuild")));
    auto softReopened=rebuild::Document::openProject(selectionTemp.filePath("soft.rebuild"));
    CHECK(softReopened && softReopened->selectionCoverage(QPoint(15,28))==partial);
    CHECK(softReopened->selectionCoverage(QPoint(28,28))==255);

    // Two disconnected regions of the same color. A native flood
    // selection selects only one, while similar colors find both.
    rebuild::Document colors(64,64);
    CHECK(colors.selectRectangle(QRect(4,4,12,12)) && colors.fill(Qt::red));
    CHECK(colors.selectRectangle(QRect(40,4,12,12)) && colors.fill(Qt::red));
    CHECK(colors.selectRectangle(QRect(24,4,12,12)) && colors.fill(Qt::blue));
    colors.clearSelection();
    settings.featherPixels=0;
    const auto painted=colors.projection();
    CHECK(colors.selectContiguous(QPoint(8,8),0,false,settings));
    CHECK(colors.selectionCoverage(QPoint(8,8))==255);
    CHECK(colors.selectionCoverage(QPoint(44,8))==0);
    CHECK(colors.selectionCoverage(QPoint(28,8))==0);
    CHECK(colors.selectSimilarColor(QPoint(8,8),0,false,settings));
    CHECK(colors.selectionCoverage(QPoint(8,8))==255);
    CHECK(colors.selectionCoverage(QPoint(44,8))==255);
    CHECK(colors.selectionCoverage(QPoint(28,8))==0);
    CHECK(colors.undo() && colors.selectionCoverage(QPoint(44,8))==0);
    CHECK(colors.redo() && colors.selectionCoverage(QPoint(44,8))==255);
    CHECK(colors.projection()==painted);
    settings.combine=SelectionCombine::Subtract;
    CHECK(colors.selectContiguous(QPoint(8,8),0,false,settings));
    CHECK(colors.selectionCoverage(QPoint(8,8))==0);
    CHECK(colors.selectionCoverage(QPoint(44,8))==255);
    settings.combine=SelectionCombine::Replace;
    CHECK(colors.selectSimilarColor(QPoint(8,8),255,false,settings));
    CHECK(colors.selectionBounds()==QRect(0,0,64,64));
    const int colorHistory=colors.historyIndex();
    CHECK(!colors.selectContiguous(QPoint(-1,0),0,false,settings));
    CHECK(!colors.selectSimilarColor(QPoint(8,8),256,false,settings));
    CHECK(colors.historyIndex()==colorHistory);
    colors.clearSelection();
    CHECK(colors.addLayer("Overlay"));
    // The active layer is blank, unlike the merged composition.
    CHECK(colors.selectSimilarColor(QPoint(8,8),0,false,settings));
    CHECK(colors.selectionBounds()==QRect(0,0,64,64));
    CHECK(colors.selectSimilarColor(QPoint(8,8),0,true,settings));
    CHECK(colors.selectionCoverage(QPoint(8,8))==255);
    CHECK(colors.selectionCoverage(QPoint(44,8))==255);
    CHECK(colors.selectionCoverage(QPoint(28,8))==0);
    CHECK(colors.selectionCoverage(QPoint(60,60))==0);
    settings.antialias=true;
    CHECK(colors.selectContiguous(QPoint(8,8),0,true,settings));
    CHECK(colors.selectionCoverage(QPoint(8,8))==255);
    CHECK(colors.selectionCoverage(QPoint(44,8))==0);

    // Imported UI coverage is exact even with padded rows and multiple strips.
    rebuild::Document imported(65,67);
    QImage mask(65,67,QImage::Format_Alpha8);mask.fill(0);
    for (int y=0;y<67;++y) {
        auto *row=mask.scanLine(y);
        std::fill_n(row,24,255);
        std::fill_n(row+24,16,128);
    }
    CHECK(imported.setSelectionMask(mask));
    CHECK(imported.hasSelection()&&imported.selectionBounds()==QRect(0,0,40,67));
    CHECK(imported.selectionCoverage({12,66})==255);
    CHECK(imported.selectionCoverage({32,65})==128);
    CHECK(imported.selectionCoverage({64,66})==0);
    const auto roundtrip=imported.selectionMask();
    CHECK(roundtrip.format()==QImage::Format_Alpha8&&roundtrip.size()==mask.size());
    for (int y=0;y<67;++y)
        CHECK(std::equal(mask.constScanLine(y),mask.constScanLine(y)+65,roundtrip.constScanLine(y)));
    // Coverage read from the native selection must also work for filters
    // that remove alpha. Exercise padding, soft edges and resized masks.
    {
        QImage base(65,67,QImage::Format_ARGB32_Premultiplied);base.fill(Qt::red);
        auto clear=base;clear.fill(Qt::transparent);
        const auto masked=rebuild::layerPixels::maskedProjection(base,clear,roundtrip);
        CHECK(!masked.isNull()&&masked.pixel(12,66)==0);
        CHECK(masked.pixel(32,65)==qRgba(127,0,0,127));
        CHECK(masked.pixel(64,66)==base.pixel(64,66));
        const auto inverse=rebuild::layerPixels::invertedCoverage(roundtrip);
        CHECK(inverse.constScanLine(65)[32]==127&&roundtrip.constScanLine(65)[32]==128);
        const auto reduced=rebuild::layerPixels::maskedProjection(base.scaled(32,32),clear.scaled(32,32),inverse);
        CHECK(!reduced.isNull()&&qAlpha(reduced.pixel(2,3))==255&&reduced.pixel(30,3)==0);
        CHECK(rebuild::layerPixels::maskedProjection(base,clear,base).isNull());
    }
    const int maskHistory=imported.historyIndex();
    CHECK(!imported.setSelectionMask(QImage(65,67,QImage::Format_RGB32)));
    CHECK(!imported.setSelectionMask(QImage(64,67,QImage::Format_Alpha8)));
    CHECK(imported.historyIndex()==maskHistory&&imported.selectionCoverage({32,65})==128);
    CHECK(imported.undo()&&!imported.hasSelection());
    CHECK(imported.redo()&&imported.selectionCoverage({32,65})==128);
    solid.color=Qt::red;
    CHECK(imported.stroke({{8,32},{56,32}},solid));
    CHECK(imported.sampleColor({16,32}).alpha()>240);
    CHECK(imported.sampleColor({32,32}).alpha()>=120&&imported.sampleColor({32,32}).alpha()<=136);
    CHECK(imported.sampleColor({48,32}).alpha()==0);
    CHECK(imported.setSelectionMask({})&&!imported.hasSelection());
    CHECK(imported.fill(Qt::red));
    const auto filled=imported.projection();
    CHECK(imported.setSelectionMask(mask));
    solid.eraser=true;
    CHECK(imported.stroke({{8,32},{56,32}},solid));
    CHECK(imported.sampleColor({16,32}).alpha()<10);
    CHECK(imported.sampleColor({32,32}).alpha()>=120&&imported.sampleColor({32,32}).alpha()<=136);
    CHECK(imported.sampleColor({48,32})==filled.pixelColor(48,32));
    rebuild::GradientSettings gradient;gradient.first=Qt::blue;gradient.last=Qt::green;
    const auto beforeGradient=imported.projection();
    CHECK(imported.paintGradient({0,12},{64,12},gradient));
    const auto afterGradient=imported.projection();
    CHECK(afterGradient.pixelColor(12,12)!=beforeGradient.pixelColor(12,12));
    CHECK(afterGradient.pixelColor(48,12)==beforeGradient.pixelColor(48,12));
    const auto filtered=imported.previewFilter({"invert",100,{}});
    CHECK(!filtered.isNull()&&imported.projection()==afterGradient);
    CHECK(filtered.pixelColor(12,12)!=afterGradient.pixelColor(12,12));
    CHECK(filtered.pixelColor(48,12)==afterGradient.pixelColor(48,12));
    CHECK(imported.applyFilter({"invert",100,{}})&&imported.projection()==filtered);
    CHECK(imported.undo()&&imported.projection()==afterGradient);
    CHECK(imported.redo()&&imported.projection()==filtered);
    mask.fill(0);CHECK(imported.setSelectionMask(mask));
    CHECK(imported.hasSelection()&&imported.selectionBounds().isEmpty());
    CHECK(imported.stroke({{56,32}},solid)&&imported.projection()==filtered);
    CHECK(imported.paintGradient({0,12},{64,12},gradient)&&imported.projection()==filtered);
    CHECK(imported.applyFilter({"invert",100,{}})&&imported.projection()==filtered);
    CHECK(imported.undo()&&imported.selectionCoverage({32,65})==128);
    CHECK(imported.redo()&&imported.hasSelection()&&imported.selectionBounds().isEmpty());
    CHECK(imported.setSelectionMask({})&&!imported.hasSelection()&&imported.selectionMask().isNull());
    CHECK(imported.stroke({{56,32}},solid)&&imported.sampleColor({56,32}).alpha()<10);
    return EXIT_SUCCESS;
}

static int test_full_resolution(){
    using rebuild::RasterResolution;
    CHECK(RasterResolution::supported({8000,8000}));
    CHECK(!RasterResolution::supported({8001,8000}));
    CHECK(!RasterResolution::supported({16385,1}));
    CHECK(!RasterResolution::supported({0,1}));
    const QSize wide(16384,16);
    const auto edge=rebuild::SelectionMasks::outline(wide,rebuild::SelectionMasks::Outline::Rectangle,
                                                    {{16383,7},{16384,8}},false);
    CHECK(edge.size()==wide&&edge.constScanLine(7)[16383]==255&&!edge.constScanLine(7)[16382]);
    rebuild::Document doc(wide.width(),wide.height());
    CHECK(doc.setSelectionMask(edge));
    CHECK(doc.paintRegion(Qt::red,100,rebuild::RegionPaintMode::Fill));
    const auto result=doc.projection();
    CHECK(result.size()==wide&&qRed(result.pixel(16383,7))==255&&!qAlpha(result.pixel(16382,7)));
    rebuild::CanvasGeometry crop(wide,{8192,16},QTransform::fromTranslate(-4096,0));
    const auto moved=crop.selection(result);
    CHECK(moved.size()==QSize(8192,16)&&qAlpha(moved.pixel(8191,7))&&!qAlpha(moved.pixel(8190,7)));
    QImage old(2048,2,QImage::Format_ARGB32_Premultiplied);
    old.fill(Qt::blue);
    const qint64 bytes=qint64(wide.width())*wide.height()*4;
    CHECK(RasterResolution::forEdit(old,wide,old.sizeInBytes(),bytes-1).isNull());
    auto expanded=RasterResolution::forEdit(old,wide,old.sizeInBytes(),bytes);
    CHECK(expanded.size()==wide&&expanded.pixelColor(16383,15)==QColor(Qt::blue));
    CHECK(old.size()==QSize(2048,2));
    return EXIT_SUCCESS;
}

static int test_selection_outlines(){
    using rebuild::SelectionMasks;
    using Shape=SelectionMasks::Outline;
    const QSize size(91,75);
    const auto box=SelectionMasks::outline(size,Shape::Rectangle,{{42,67},{-8,9}});
    CHECK(!box.isNull()&&box.size()==size);
    CHECK(box.constScanLine(9)[0]==255&&box.constScanLine(66)[41]==255);
    CHECK(!box.constScanLine(67)[21]&&!box.constScanLine(40)[42]);
    const auto oval=SelectionMasks::outline(size,Shape::Ellipse,{{16,10},{76,70}});
    CHECK(!oval.isNull()&&oval.constScanLine(40)[46]==255&&!oval.constScanLine(12)[17]);
    const auto overlap=SelectionMasks::combine(box,oval,rebuild::SelectionCombine::Intersect);
    CHECK(!overlap.isNull()&&overlap.constScanLine(40)[28]==255);
    CHECK(!overlap.constScanLine(40)[47]&&!overlap.constScanLine(10)[2]);
    const auto inverse=SelectionMasks::inverted(size,overlap);
    CHECK(!inverse.isNull()&&inverse.constScanLine(40)[47]==255&&!inverse.constScanLine(40)[28]);
    CHECK(SelectionMasks::inverted(size,inverse)==overlap);
    const auto all=SelectionMasks::inverted(size,{});
    CHECK(!all.isNull()&&all.constScanLine(0)[0]==255);
    const auto empty=SelectionMasks::inverted(size,all);
    CHECK(!empty.isNull()&&!SelectionMasks::hasCoverage(empty));
    const QVector<QPointF> points{{12,10},{80,10},{46,70}};
    const auto polygon=SelectionMasks::outline(size,Shape::Polygon,points,false);
    CHECK(!polygon.isNull()&&polygon==SelectionMasks::outline(size,Shape::Freehand,points,false));
    CHECK(polygon.constScanLine(33)[46]==255&&!polygon.constScanLine(67)[20]);
    const auto soft=SelectionMasks::outline(size,Shape::Polygon,points,true,3);
    CHECK(!soft.isNull()&&soft.constScanLine(9)[46]>0&&soft.constScanLine(9)[46]<255);
    CHECK(SelectionMasks::outline(size,Shape::Ellipse,{{10,1},{10,20}}).isNull());
    CHECK(SelectionMasks::outline(size,Shape::Polygon,{{0,0},{10,10}}).isNull());
    CHECK(SelectionMasks::outline(size,Shape::Polygon,points,true,65).isNull());
    CHECK(SelectionMasks::inverted({3,3},box).isNull());
    return EXIT_SUCCESS;
}

static int test_selection_brush(){
    using rebuild::SelectionMasks;
    QImage footprint(67,65,QImage::Format_Alpha8);
    footprint.fill(0);
    footprint.scanLine(16)[6]=255;
    footprint.scanLine(16)[7]=128;
    const auto first=SelectionMasks::paintStroke({},footprint,50,false);
    CHECK(!first.isNull()&&first.format()==QImage::Format_Alpha8);
    CHECK(qAbs(first.constScanLine(16)[6]-128)<2&&qAbs(first.constScanLine(16)[7]-64)<2);
    CHECK(!first.constScanLine(16)[8]);
    footprint.scanLine(16)[8]=255;
    const auto second=SelectionMasks::paintStroke(first,footprint,50,false);
    CHECK(!second.isNull()&&qAbs(second.constScanLine(16)[6]-191)<3);
    CHECK(qAbs(second.constScanLine(16)[8]-128)<2&&!first.constScanLine(16)[8]);
    const auto reduced=SelectionMasks::paintStroke(second,footprint,50,true);
    CHECK(!reduced.isNull()&&qAbs(reduced.constScanLine(16)[6]-96)<3);
    CHECK(SelectionMasks::paintStroke(reduced,footprint,0,true)==reduced);
    CHECK(SelectionMasks::hasCoverage(reduced));
    CHECK(SelectionMasks::paintStroke(first,footprint,101,true).isNull());
    CHECK(SelectionMasks::paintStroke(first,footprint.copy(0,0,20,20),50,true).isNull());
    footprint.fill(255);
    const auto cleared=SelectionMasks::paintStroke(reduced,footprint,100,true);
    CHECK(!cleared.isNull()&&!SelectionMasks::hasCoverage(cleared));
    rebuild::Document target(67,65);
    CHECK(target.setSelectionMask(first)&&target.fill(Qt::blue));
    CHECK(qAbs(target.sampleColor({6,16}).alpha()-128)<2&&!target.sampleColor({8,16}).alpha());
    return EXIT_SUCCESS;
}

static int test_native_gaps(){
    const QPoint seed(32,64),other(96,64);
    QImage ink(128,128,QImage::Format_ARGB32);
    ink.fill(Qt::transparent);
    for(int y=0;y<128;++y)if(y<50||y>=54)
        for(int x=58;x<61;++x)ink.setPixelColor(x,y,Qt::black);
    rebuild::Document doc(128,128);
    CHECK(doc.pastePixels(ink,{},QStringLiteral("Ink")));
    doc.clearSelection();
    CHECK(doc.selectContiguous(seed,0,false));
    CHECK(doc.selectionCoverage(other)==255);
    CHECK(doc.selectContiguous(seed,0,false,{},8));
    CHECK(doc.selectionCoverage(seed)==255&&doc.selectionCoverage(other)==0);
    CHECK(!doc.selectContiguous(seed,0,false,{},33));
    CHECK(doc.undo()&&doc.selectionCoverage(other)==255);
    CHECK(doc.redo()&&doc.selectionCoverage(other)==0);
    doc.clearSelection();
    CHECK(doc.addLayer("Color"));
    CHECK(!doc.floodFill(seed,Qt::red,0,true,100,-1));
    CHECK(doc.floodFill(seed,Qt::red,0,true,100,8));
    CHECK(doc.sampleColor(seed,false)==QColor(Qt::red));
    CHECK(!doc.sampleColor(other,false).alpha()&&!doc.sampleColor({59,64},false).alpha());
    CHECK(doc.undo()&&!doc.sampleColor(seed,false).alpha());
    CHECK(doc.redo()&&doc.sampleColor(seed,false)==QColor(Qt::red));

    using rebuild::SelectionMasks;
    for(bool alpha:{true,false}){
        const auto closed=SelectionMasks::referenceRegion(ink,seed,0,true,8,alpha,!alpha);
        const auto open=SelectionMasks::referenceRegion(ink,seed,0,true,1,alpha,!alpha);
        const auto all=SelectionMasks::referenceRegion(ink,seed,0,false,8,alpha,!alpha);
        CHECK(!closed.isNull()&&!open.isNull()&&!all.isNull());
        CHECK(closed.constScanLine(64)[32]==255&&closed.constScanLine(64)[96]==0);
        CHECK(open.constScanLine(64)[96]==255&&all.constScanLine(64)[96]==255);
        CHECK(!all.constScanLine(64)[59]);
    }
    ink.setPixelColor(33,64,QColor(0,0,0,24));
    const auto soft=SelectionMasks::referenceRegion(ink,seed,10,true,0,true,false);
    CHECK(!soft.isNull()&&soft.constScanLine(64)[33]>0&&soft.constScanLine(64)[33]<255);
    CHECK(SelectionMasks::referenceRegion(ink,{-1,0},0,true,8,true,false).isNull());
    return EXIT_SUCCESS;
}

static int test_fill() {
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

    using rebuild::RegionPaintMode;
    rebuild::Document regions(65,67);
    CHECK(regions.selectRectangle({0,0,32,67}));
    CHECK(regions.paintRegion(Qt::red,100,RegionPaintMode::Fill));
    const auto half=regions.projection();
    CHECK(half.pixelColor(16,32)==QColor(Qt::red)&&half.pixelColor(48,32).alpha()==0);
    CHECK(regions.paintRegion(Qt::white,50,RegionPaintMode::Erase));
    const int erasedAlpha=regions.sampleColor({16,32},false).alpha();
    CHECK(erasedAlpha>=120&&erasedAlpha<=136);
    CHECK(regions.undo()&&regions.projection()==half);
    regions.clearSelection();
    CHECK(regions.paintRegion(Qt::blue,100,RegionPaintMode::Behind));
    CHECK(regions.sampleColor({16,32},false)==QColor(Qt::red));
    CHECK(regions.sampleColor({48,32},false)==QColor(Qt::blue));
    CHECK(regions.undo()&&regions.projection()==half);
    CHECK(regions.setLayerAlphaLocked(0,true));
    CHECK(!regions.paintRegion(Qt::white,100,RegionPaintMode::Erase));
    CHECK(!regions.paintRegion(Qt::white,100,RegionPaintMode::Behind));
    CHECK(regions.paintRegion(Qt::green,100,RegionPaintMode::Fill));
    CHECK(regions.sampleColor({16,32},false)==QColor(Qt::green));
    CHECK(regions.sampleColor({48,32},false).alpha()==0);
    QImage chip(24,24,QImage::Format_ARGB32_Premultiplied);chip.fill(Qt::blue);
    CHECK(regions.compositePixels(chip,{24,20}));
    CHECK(regions.layers().size()==1&&regions.sampleColor({26,24},false)==QColor(Qt::blue));
    CHECK(regions.sampleColor({40,24},false).alpha()==0);
    CHECK(regions.setLayerAlphaLocked(0,false));
    CHECK(regions.selectRectangle({32,0,33,67}));
    const auto beforeComposite=regions.projection();
    CHECK(regions.compositePixels(chip,{24,20},50));
    CHECK(regions.sampleColor({26,24},false)==beforeComposite.pixelColor(26,24));
    const auto placed=regions.sampleColor({40,24},false);
    CHECK(placed.blue()>240&&placed.alpha()>=120&&placed.alpha()<=136);
    CHECK(regions.undo()&&regions.projection()==beforeComposite);
    return EXIT_SUCCESS;
}

static int test_gradient_clipboard() {
    rebuild::Document doc(96,64);
    rebuild::GradientSettings gradient;gradient.first=Qt::red;gradient.last=Qt::blue;
    const QImage blank=doc.projection();
    const auto preview=doc.previewGradient({8,32},{88,32},gradient);
    CHECK(!preview.isNull() && doc.projection()==blank && doc.historyIndex()==0);
    CHECK(preview.pixelColor(8,32).red()>200 && preview.pixelColor(88,32).blue()>200);
    CHECK(doc.paintGradient({8,32},{88,32},gradient)&&doc.projection()==preview&&doc.historyIndex()==1);
    CHECK(doc.undo()&&doc.projection()==blank);
    CHECK(doc.redo()&&doc.projection()==preview);
    CHECK(doc.addLayer("Masked gradient"));
    CHECK(doc.selectEllipse(QRectF(16,8,64,48)));
    gradient.shape=rebuild::GradientShape::Radial;gradient.reverse=true;gradient.opacity=80;
    const auto maskedPreview=doc.previewGradient({48,32},{76,32},gradient);
    CHECK(!maskedPreview.isNull() && doc.paintGradient({48,32},{76,32},gradient));
    CHECK(doc.projection()==maskedPreview);
    CHECK(doc.sampleColor({4,4},false).alpha()==0 && doc.sampleColor({48,32},false).alpha()>100);
    QPoint placement;const auto pixels=doc.copyPixels(false,&placement);
    CHECK(!pixels.isNull() && placement==doc.selectionBounds().topLeft());
    CHECK(pixels.pixelColor(0,0).alpha()==0 && pixels.pixelColor(pixels.width()/2,pixels.height()/2).alpha()>100);
    const auto originalSelection=doc.selectionBounds();const auto originalComposition=doc.projection();
    CHECK(doc.pastePixels(pixels,{0,0},"Pasted"));
    CHECK(doc.layers().size()==3 && doc.activeLayer()==2 && doc.selectionBounds()==QRect(QPoint(),pixels.size()));
    CHECK(doc.sampleColor({pixels.width()/2,pixels.height()/2},false).alpha()>100);
    CHECK(doc.undo() && doc.layers().size()==2 && doc.selectionBounds()==originalSelection && doc.projection()==originalComposition);
    CHECK(doc.redo() && doc.layers().size()==3);
    rebuild::Document moving(96,64);
    rebuild::Brush dot;dot.color=Qt::green;dot.size=12;
    CHECK(moving.stroke({{20,20}},dot)&&!moving.hasSelection());
    const auto before=moving.projection();
    const auto bounds=moving.activePixelBounds();
    CHECK(!bounds.isEmpty());
    const auto movePreview=moving.previewActivePixels({20,10});
    CHECK(!movePreview.isNull()&&moving.projection()==before&&!moving.hasSelection());
    CHECK(moving.transformActivePixels({20,10})&&moving.projection()==movePreview&&!moving.hasSelection());
    CHECK(moving.activePixelBounds().topLeft()==bounds.topLeft()+QPoint(20,10));
    CHECK(moving.undo()&&!moving.hasSelection()&&moving.projection()==before);
    CHECK(moving.redo()&&!moving.hasSelection()&&moving.projection()==movePreview);
    CHECK(!doc.paintGradient({1,1},{1,1},gradient));
    return EXIT_SUCCESS;
}

static int test_clipping() {
    rebuild::Brush solid; solid.size=12;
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

    return EXIT_SUCCESS;
}

static int test_transform() {
    // Selected pixels move with their mask; unselected pixels remain.
    rebuild::Document transformed(64,64);
    CHECK(transformed.selectRectangle(QRect(8,8,8,12)));
    CHECK(transformed.fill(Qt::red));
    CHECK(transformed.selectRectangle(QRect(48,48,4,4)));
    CHECK(transformed.fill(Qt::blue));
    CHECK(transformed.selectRectangle(QRect(8,8,8,12)));
    const auto original=transformed.projection();
    const auto originalMask=transformed.selectionBounds();
    const int originalHistory=transformed.historyIndex();
    const auto preview=transformed.previewSelectionTransform(QPointF(16,16));
    CHECK(!preview.isNull() && preview!=original);
    CHECK(transformed.projection()==original);
    CHECK(transformed.selectionBounds()==originalMask);
    CHECK(transformed.historyIndex()==originalHistory);
    CHECK(transformed.previewSelectionTransform({},0,1).isNull());
    CHECK(transformed.transformSelection(QPointF(16,16)));
    CHECK(transformed.projection()==preview);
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

    rebuild::Document flips(64,64);
    CHECK(flips.selectRectangle(QRect(10,12,6,6)) && flips.fill(Qt::red));
    CHECK(flips.selectRectangle(QRect(24,24,6,6)) && flips.fill(Qt::blue));
    CHECK(flips.selectRectangle(QRect(8,10,24,24)));
    const auto unflipped=flips.projection();
    const int flipHistory=flips.historyIndex();
    const auto hPreview=flips.previewSelectionTransform({},-1,1);
    CHECK(!hPreview.isNull() && hPreview!=unflipped);
    CHECK(flips.projection()==unflipped && flips.historyIndex()==flipHistory);
    CHECK(flips.transformSelection({},-1,1));
    CHECK(flips.projection()==hPreview);
    CHECK(flips.sampleColor(QPoint(26,14),false).red()>200);
    CHECK(flips.sampleColor(QPoint(12,26),false).blue()>200);
    CHECK(flips.transformSelection({},1,-1));
    CHECK(flips.sampleColor(QPoint(26,28),false).red()>200);
    CHECK(flips.sampleColor(QPoint(12,16),false).blue()>200);
    CHECK(flips.undo() && flips.projection()==hPreview);
    CHECK(flips.undo() && flips.projection()==unflipped);
    CHECK(flips.redo() && flips.projection()==hPreview);
    const auto beforeStretch=flips.selectionBounds();
    const auto stretchPreview=flips.previewSelectionTransform({},1.5,0.75);
    CHECK(!stretchPreview.isNull() && flips.transformSelection({},1.5,0.75));
    CHECK(flips.projection()==stretchPreview);
    CHECK(flips.selectionBounds().width()>beforeStretch.width());
    CHECK(flips.selectionBounds().height()<beforeStretch.height());

    rebuild::Document thin(32,32);
    CHECK(thin.selectRectangle(QRect(10,5,1,3)) && thin.fill(Qt::red));
    CHECK(thin.selectRectangle(QRect(10,5,1,16)));
    CHECK(thin.transformSelection({},1,-1));
    CHECK(thin.sampleColor(QPoint(10,19),false).red()>200);
    CHECK(thin.sampleColor(QPoint(10,6),false).alpha()==0);

    using Deformation=rebuild::SelectionDeformation;
    rebuild::Document nonlinear(96,96);
    CHECK(nonlinear.selectRectangle(QRect(16,16,48,48)) && nonlinear.fill(Qt::red));
    CHECK(nonlinear.selectRectangle(QRect(35,35,10,10)) && nonlinear.fill(Qt::blue));
    CHECK(nonlinear.selectRectangle(QRect(78,78,6,6)) && nonlinear.fill(Qt::green));
    CHECK(nonlinear.selectRectangle(QRect(16,16,48,48)));
    const auto base=nonlinear.projection();
    const auto baseBounds=nonlinear.selectionBounds();
    const int baseHistory=nonlinear.historyIndex();
    const auto corners=rebuild::Document::deformationPoints(QRectF(baseBounds),Deformation::Perspective);
    CHECK(corners.size()==4);
    CHECK(nonlinear.deformSelection(Deformation::Perspective,corners));
    CHECK(nonlinear.historyIndex()==baseHistory && nonlinear.projection()==base);
    auto crossed=corners;std::swap(crossed[0],crossed[1]);
    CHECK(!nonlinear.deformSelection(Deformation::Perspective,crossed));
    CHECK(nonlinear.previewSelectionDeformation(Deformation::Perspective,crossed).isNull());
    CHECK(!nonlinear.deformSelection(Deformation::Perspective,{}));
    auto perspective=corners;
    perspective[0]+=QPointF(12,4);perspective[1]+=QPointF(-8,4);
    const auto perspectivePreview=nonlinear.previewSelectionDeformation(Deformation::Perspective,perspective);
    CHECK(!perspectivePreview.isNull() && perspectivePreview!=base);
    CHECK(nonlinear.projection()==base && nonlinear.selectionBounds()==baseBounds);
    CHECK(nonlinear.historyIndex()==baseHistory);
    CHECK(nonlinear.deformSelection(Deformation::Perspective,perspective));
    CHECK(nonlinear.projection()==perspectivePreview && nonlinear.historyIndex()==baseHistory+1);
    CHECK(nonlinear.selectionCoverage(QPoint(17,17))==0);
    CHECK(nonlinear.sampleColor(QPoint(17,17),false).alpha()==0);
    CHECK(nonlinear.selectionCoverage(QPoint(40,40))>240);
    CHECK(nonlinear.sampleColor(QPoint(80,80),false).green()>120);
    CHECK(nonlinear.undo() && nonlinear.projection()==base && nonlinear.selectionBounds()==baseBounds);
    CHECK(nonlinear.redo() && nonlinear.projection()==perspectivePreview);
    CHECK(nonlinear.undo());

    auto mesh=rebuild::Document::deformationPoints(QRectF(baseBounds),Deformation::BezierMesh);
    CHECK(mesh.size()==9);
    auto collapsed=mesh;collapsed[4]=collapsed[0];
    CHECK(!nonlinear.deformSelection(Deformation::BezierMesh,collapsed));
    mesh[4]+=QPointF(9,0);mesh[7]+=QPointF(0,7);
    const auto meshPreview=nonlinear.previewSelectionDeformation(Deformation::BezierMesh,mesh);
    CHECK(!meshPreview.isNull() && meshPreview!=base);
    CHECK(nonlinear.projection()==base && nonlinear.historyIndex()==baseHistory);
    CHECK(nonlinear.deformSelection(Deformation::BezierMesh,mesh));
    CHECK(nonlinear.projection()==meshPreview && nonlinear.historyIndex()==baseHistory+1);
    CHECK(nonlinear.sampleColor(QPoint(49,40),false).blue()>180);
    CHECK(nonlinear.selectionCoverage(QPoint(49,40))>180);
    CHECK(nonlinear.sampleColor(QPoint(80,80),false).green()>120);
    CHECK(nonlinear.undo() && nonlinear.projection()==base);
    CHECK(nonlinear.redo() && nonlinear.projection()==meshPreview);
    CHECK(nonlinear.undo()&&nonlinear.projection()==base);
    QVector<QPointF> grid;
    for(int y=0;y<3;++y)for(int x=0;x<4;++x)
        grid.append(QPointF(16+16*x,16+24*y));
    grid[5]+=QPointF(3,1);
    CHECK(!nonlinear.deformMesh(grid,{3,3})&&!nonlinear.deformMesh(grid,{14,3}));
    CHECK(nonlinear.historyIndex()==baseHistory&&nonlinear.projection()==base);
    CHECK(nonlinear.deformMesh(grid,{4,3}));
    CHECK(nonlinear.historyIndex()==baseHistory+1);
    CHECK(nonlinear.undo()&&nonlinear.projection()==base);
    CHECK(nonlinear.transformRasterSelection({2,3},1.2,15,true));
    CHECK(nonlinear.projection()!=base&&nonlinear.undo()&&nonlinear.projection()==base);
    return EXIT_SUCCESS;
}

static int test_filters() {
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
    return EXIT_SUCCESS;
}

static int test_history() {
    // The native command stack groups each public edit and restores pixels,
    // layer identity, selections and tool state without replaying a brush.
    rebuild::Document history(64,64);
    const QImage historyBlank=history.projection();
    CHECK(!history.canUndo() && !history.canRedo() && history.history().isEmpty());
    CHECK(!history.undo() && !history.redo() && !history.goToHistory(-1));
    rebuild::Brush historyBrush;
    historyBrush.color=Qt::red;
    historyBrush.size=10;
    CHECK(history.stroke({{12,12},{28,12}},historyBrush));
    const QImage firstStroke=history.projection();
    CHECK(firstStroke!=historyBlank && history.historyIndex()==1);
    CHECK(history.history()[0].label=="Brush stroke" && history.history()[0].applied);
    CHECK(history.undo() && history.projection()==historyBlank);
    CHECK(history.canRedo() && !history.history()[0].applied);
    CHECK(history.redo() && history.projection()==firstStroke);
    historyBrush.eraser=true;
    CHECK(history.stroke({{20,12}},historyBrush));
    const QImage erased=history.projection();
    CHECK(erased!=firstStroke);
    CHECK(history.undo() && history.projection()==firstStroke);
    CHECK(history.redo() && history.projection()==erased);
    CHECK(history.undo());
    const int redoCount=history.history().size();
    CHECK(!history.renameLayer(99,"invalid"));
    CHECK(history.setLayerOpacity(0,100));
    CHECK(history.history().size()==redoCount && history.canRedo());
    CHECK(history.addLayer("New branch"));
    CHECK(!history.canRedo() && history.historyIndex()==2);
    CHECK(history.history().last().label=="Add layer");
    CHECK(history.fill(Qt::blue));
    const auto filled=history.projection();
    CHECK(history.setLayerOpacity(1,50));
    const auto faded=history.projection();
    CHECK(faded!=filled);
    CHECK(history.undo() && history.projection()==filled);
    CHECK(history.redo() && history.projection()==faded);
    CHECK(history.moveLayer(1,0));
    CHECK(history.layers()[0].name=="New branch");
    CHECK(history.removeLayer(0));
    CHECK(history.layers().size()==1);
    CHECK(history.undo() && history.layers().size()==2);
    CHECK(history.layers()[0].name=="New branch");
    CHECK(history.undo() && history.layers()[1].name=="New branch");
    CHECK(history.projection()==faded);
    CHECK(history.goToHistory(0) && history.projection()==historyBlank);
    CHECK(history.layers().size()==1);
    CHECK(history.goToHistory(history.history().size()));
    CHECK(history.layers().size()==1 && history.projection()==firstStroke);
    history.clearHistory();
    CHECK(!history.canUndo() && !history.canRedo() && history.projection()==firstStroke);
    CHECK(history.addLayer("Selection history"));
    CHECK(history.selectRectangle(QRect(8,8,10,10)));
    CHECK(history.fill(Qt::green));
    const QImage selectedPixels=history.projection();
    const int beforeTransform=history.historyIndex();
    CHECK(history.transformSelection(QPointF(16,16)));
    CHECK(history.historyIndex()==beforeTransform+1);
    CHECK(history.selectionBounds()==QRect(24,24,10,10));
    const QImage movedPixels=history.projection();
    CHECK(history.undo() && history.selectionBounds()==QRect(8,8,10,10));
    CHECK(history.projection()==selectedPixels);
    CHECK(history.redo() && history.selectionBounds()==QRect(24,24,10,10));
    CHECK(history.projection()==movedPixels);
    CHECK(history.invertSelection());
    CHECK(history.selectionCoverage(QPoint(1,1))==255);
    CHECK(history.undo() && history.selectionCoverage(QPoint(1,1))==0);
    CHECK(history.redo() && history.selectionCoverage(QPoint(1,1))==255);
    history.clearSelection();
    CHECK(!history.hasSelection());
    CHECK(history.undo() && history.hasSelection());
    CHECK(history.redo() && !history.hasSelection());
    const int beforePreview=history.historyIndex();
    const QImage beforeEffect=history.projection();
    const QImage effectPreview=history.previewFilter({"invert",100,{}});
    CHECK(!effectPreview.isNull() && history.historyIndex()==beforePreview);
    CHECK(history.applyFilter({"invert",100,{}}));
    CHECK(history.projection()==effectPreview);
    CHECK(history.undo() && history.projection()==beforeEffect);
    CHECK(history.redo() && history.projection()==effectPreview);
    CHECK(history.setSymmetry({{32,32},true,false}));
    CHECK(history.undo() && !history.symmetry().mirrorX);
    CHECK(history.redo() && history.symmetry().mirrorX);
    CHECK(history.setGuide({rebuild::GuideType::Infinite,{{1,1},{20,1}}}));
    CHECK(history.undo() && history.guide().type==rebuild::GuideType::None);
    CHECK(history.redo() && history.guide().type==rebuild::GuideType::Infinite);
    // The bounded native history drops the oldest commands, not the current pixels.
    history.clearHistory();
    const QImage cappedBaseline=history.projection();
    for (int i=0;i<history.historyLimit()+3;++i)
        CHECK(history.renameLayer(1,QString("Layer %1").arg(i)));
    CHECK(history.history().size()==history.historyLimit());
    CHECK(history.goToHistory(0) && history.projection()==cappedBaseline);
    CHECK(history.layers()[1].name=="Layer 2");
    CHECK(!history.goToHistory(history.historyLimit()+1));
    return EXIT_SUCCESS;
}

static int test_text() {
    // Editable native SVG text: changing properties regenerates only its layer.
    rebuild::Document typography(256,160);
    CHECK(!typography.fontFamilies().isEmpty());
    rebuild::TextSettings text;
    text.content=QStringLiteral("Texto <&>\nEdição");
    text.position=QPointF(12,40);
    text.fontSize=24;
    text.color=Qt::red;
    const auto blankText=typography.projection();
    CHECK(typography.addTextLayer("Title",text));
    CHECK(typography.activeLayer()==1 && typography.layers()[1].text);
    CHECK(!typography.layers()[0].text && !typography.textLayer(0).has_value());
    CHECK(typography.textLayer(1)->content==text.content);
    CHECK(!typography.textBounds(1).isEmpty());
    const QImage redText=typography.projection();
    CHECK(redText!=blankText);
    bool redGlyph=false;
    for (int y=0;y<redText.height();++y)
        for (int x=0;x<redText.width();++x) {
            const QColor c=redText.pixelColor(x,y);
            if (c.alpha()>128 && c.red()>200 && c.blue()<70) redGlyph=true;
        }
    CHECK(redGlyph);
    CHECK(!typography.layerThumbnail(1).isNull());
    text.content=QStringLiteral("Novo texto");
    text.color=Qt::blue;
    text.outlineColor=Qt::green;
    text.outlineWidth=2;
    text.fontWeight=700;
    text.italic=true;
    text.fontSize=30;
    text.letterSpacing=1;
    text.lineSpacing=1.5;
    text.alignment=rebuild::TextAlignment::Center;
    text.position=QPointF(130,80);
    text.rotation=12;
    text.scaleX=1.1;
    text.scaleY=0.9;
    const int textBeforeEdit=typography.historyIndex();
    CHECK(typography.setTextLayer(1,text));
    CHECK(typography.historyIndex()==textBeforeEdit+1);
    CHECK(typography.textLayer(1)->content==text.content);
    CHECK(typography.textLayer(1)->fontWeight==700);
    CHECK(typography.textLayer(1)->rotation==12);
    const QImage blueText=typography.projection();
    CHECK(blueText!=redText && blueText!=blankText);
    bool blueGlyph=false,greenOutline=false;
    for (int y=0;y<blueText.height();++y)
        for (int x=0;x<blueText.width();++x) {
            const QColor c=blueText.pixelColor(x,y);
            if (c.alpha()>128 && c.blue()>140 && c.red()<70) blueGlyph=true;
            if (c.alpha()>128 && c.green()>140 && c.blue()<100) greenOutline=true;
        }
    CHECK(blueGlyph && greenOutline);
    CHECK(typography.undo() && typography.projection()==redText);
    CHECK(typography.textLayer(1)->content==QStringLiteral("Texto <&>\nEdição"));
    CHECK(typography.redo() && typography.projection()==blueText);
    CHECK(typography.textLayer(1)->content==text.content);
    rebuild::TextSettings invalid=text;
    invalid.fontSize=0;
    CHECK(!typography.setTextLayer(1,invalid));
    CHECK(typography.projection()==blueText);
    CHECK(!typography.stroke({{10,10}},rebuild::Brush{}));
    CHECK(!typography.fill(Qt::red));
    CHECK(!typography.floodFill(QPoint(10,10),Qt::red));
    CHECK(!typography.applyFilter({"invert",100,{}}));
    CHECK(!typography.setLayerAlphaLocked(1,true));
    CHECK(typography.selectRectangle(QRect(0,0,20,20)));
    CHECK(!typography.transformSelection(QPointF(5,5)));
    typography.clearSelection();
    CHECK(typography.setLayerVisible(1,false));
    CHECK(typography.projection()==blankText);
    CHECK(typography.setLayerVisible(1,true));
    CHECK(typography.moveLayer(1,0));
    CHECK(typography.activeLayer()==0 && typography.isTextLayer(0));
    CHECK(typography.textLayer(0)->content==text.content);
    CHECK(typography.setLayerOpacity(0,50));
    CHECK(typography.projection()!=blueText);
    CHECK(typography.setLayerOpacity(0,100));
    text.content.clear();
    CHECK(typography.setTextLayer(0,text));
    CHECK(typography.isTextLayer(0) && typography.projection()==blankText);
    text.content=QStringLiteral("Editável");
    CHECK(typography.setTextLayer(0,text));
    const QImage retained=typography.projection();
    CHECK(retained!=blankText);
    CHECK(typography.rasterizeTextLayer(0));
    CHECK(!typography.isTextLayer(0) && typography.projection()==retained);
    CHECK(typography.undo() && typography.isTextLayer(0));
    CHECK(typography.textLayer(0)->content==text.content && typography.projection()==retained);
    CHECK(typography.redo() && !typography.isTextLayer(0));
    CHECK(typography.fill(Qt::red));
    CHECK(typography.addTextLayer("Remove text",text));
    CHECK(typography.removeLayer(2));
    CHECK(!typography.isTextLayer(2));
    CHECK(typography.undo() && typography.isTextLayer(2));
    CHECK(typography.textLayer(2)->content==text.content);
    CHECK(typography.redo() && !typography.isTextLayer(2));

    rebuild::Document affine(320,240);
    rebuild::TextSettings rotated;
    rotated.content="Editable";
    rotated.position={140,100};rotated.fontSize=26;rotated.rotation=28;
    CHECK(affine.addTextLayer("Affine text",rotated));
    const auto textBefore=affine.projection();
    const int affineHistory=affine.historyIndex();
    const auto affinePreview=affine.previewTextTransform(1,{12,8},1.5,0.75,15);
    CHECK(!affinePreview.isNull() && affinePreview!=textBefore);
    CHECK(affine.projection()==textBefore && affine.historyIndex()==affineHistory);
    CHECK(affine.textLayer(1)->rotation==28 && affine.textLayer(1)->shearX==0);
    CHECK(affine.transformTextLayer(1,{12,8},1.5,0.75,15));
    CHECK(affine.projection()==affinePreview);
    CHECK(affine.isTextLayer(1) && affine.textLayer(1)->content==rotated.content);
    CHECK(qAbs(affine.textLayer(1)->shearX)>0.01);
    const auto mirroredPreview=affine.previewTextTransform(1,{},-1,1);
    CHECK(!mirroredPreview.isNull() && mirroredPreview!=affinePreview);
    CHECK(affine.transformTextLayer(1,{},-1,1));
    CHECK(affine.projection()==mirroredPreview && affine.textLayer(1)->mirrorX);
    CHECK(affine.undo() && affine.projection()==affinePreview && !affine.textLayer(1)->mirrorX);
    CHECK(affine.redo() && affine.projection()==mirroredPreview && affine.textLayer(1)->mirrorX);
    CHECK(affine.transformTextLayer(1,{},1,-1) && affine.textLayer(1)->mirrorY);
    CHECK(!affine.transformTextLayer(1,{},0,1));
    CHECK(affine.previewTextTransform(0,{},1,1).isNull());
    QTemporaryDir affineDir;CHECK(affineDir.isValid());
    const auto path=affineDir.filePath("affine.rebuild");
    CHECK(affine.saveProject(path));
    QFile saved(path);CHECK(saved.open(QIODevice::ReadOnly));
    const QByteArray affineBytes=saved.readAll();saved.close();
    CHECK(affineBytes.size()>12 && affineBytes.at(11)==2);
    auto loaded=rebuild::Document::openProject(path);
    CHECK(loaded && loaded->isTextLayer(1) && loaded->projection()==affine.projection());
    CHECK(loaded->textLayer(1)->mirrorX && loaded->textLayer(1)->mirrorY);
    CHECK(qAbs(loaded->textLayer(1)->shearX-affine.textLayer(1)->shearX)<1e-9);
    auto editable=*loaded->textLayer(1);editable.content="Still editable";
    CHECK(loaded->setTextLayer(1,editable) && loaded->isTextLayer(1));
    QByteArray badVersion=affineBytes;badVersion[11]=1;
    QFile bad(affineDir.filePath("wrong-version.rebuild"));CHECK(bad.open(QIODevice::WriteOnly));
    CHECK(bad.write(badVersion)==badVersion.size());bad.close();
    CHECK(!rebuild::Document::openProject(bad.fileName()));
    return EXIT_SUCCESS;
}

static int test_vector_objects() {
    rebuild::Document doc(320,200);
    CHECK(doc.addVectorLayer("Vector") && doc.isTextLayer(1));
    CHECK(doc.textObjectCount(1)==0 && doc.selectedTextObject(1)==-1);
    rebuild::TextSettings one,two;
    one.content="First";one.position={20,50};one.fontSize=28;one.color=Qt::red;
    two.content="Second";two.position={180,125};two.fontSize=28;two.color=Qt::blue;
    CHECK(doc.addTextObject(1,one));
    const auto firstBounds=doc.textBounds(1);
    const auto firstPixels=doc.projection().copy(firstBounds.toAlignedRect());
    const auto secondPreview=doc.previewTextObject(1,-1,two);
    CHECK(!secondPreview.isNull()&&doc.textObjectCount(1)==1);
    CHECK(doc.addTextObject(1,two)&&doc.projection()==secondPreview);
    CHECK(doc.layers().size()==2 && doc.textObjectCount(1)==2);
    CHECK(doc.selectedTextObject(1)==1 && doc.textObjectAt(1,firstBounds.center())==0);
    CHECK(doc.projection().copy(firstBounds.toAlignedRect())==firstPixels);
    CHECK(doc.selectTextObject(1,0));
    one.content="Edited";CHECK(doc.setTextLayer(1,one));
    CHECK(doc.textObject(1,1)->content==two.content);
    CHECK(doc.selectTextObject(1,1));
    const auto before=doc.projection();
    const auto preview=doc.previewTextTransform(1,{12,15},1,1,0);
    CHECK(!preview.isNull()&&preview!=before&&doc.projection()==before);
    CHECK(doc.transformTextLayer(1,{12,15}) && doc.projection()==preview);
    CHECK(doc.textObject(1,0)->content==one.content);
    CHECK(doc.undo() && doc.projection()==before);
    CHECK(doc.redo() && doc.projection()==preview);
    QTemporaryDir dir;CHECK(dir.isValid());
    const auto path=dir.filePath("vector.rebuild");
    CHECK(doc.saveProject(path));
    QFile versionFile(path);CHECK(versionFile.open(QIODevice::ReadOnly));
    const auto header=versionFile.read(12);versionFile.close();
    CHECK(header.size()==12 && header.at(11)==3);
    auto loaded=rebuild::Document::openProject(path);
    CHECK(loaded&&loaded->textObjectCount(1)==2&&loaded->layers().size()==2);
    CHECK(loaded->projection()==preview);
    CHECK(loaded->textObject(1,0)->content==one.content&&loaded->textObject(1,1)->content==two.content);
    CHECK(loaded->removeTextObject(1,0)&&loaded->textObjectCount(1)==1);
    CHECK(loaded->removeTextObject(1,0)&&loaded->isTextLayer(1)&&loaded->textObjectCount(1)==0);
    CHECK(loaded->saveProject(path));auto empty=rebuild::Document::openProject(path);
    CHECK(empty&&empty->isTextLayer(1)&&empty->textObjectCount(1)==0);
    CHECK(loaded->undo()&&loaded->textObjectCount(1)==1);
    CHECK(loaded->undo()&&loaded->textObjectCount(1)==2&&loaded->projection()==preview);
    CHECK(!loaded->drawShape(rebuild::DrawingShape::Rectangle,{10,10},{60,60},rebuild::Brush{},true));
    CHECK(loaded->selectLayer(0));
    rebuild::Brush brush;brush.color=Qt::green;brush.size=4;
    auto blank=loaded->projection();
    CHECK(loaded->drawShape(rebuild::DrawingShape::Rectangle,{10,140},{65,180},brush,true));
    CHECK(loaded->sampleColor({30,160},false).green()>100 && loaded->projection()!=blank);
    CHECK(loaded->undo()&&loaded->projection()==blank);
    CHECK(loaded->drawShape(rebuild::DrawingShape::Ellipse,{10,140},{65,180},brush,false));
    CHECK(loaded->sampleColor({30,160},false).alpha()==0);
    CHECK(loaded->drawShape(rebuild::DrawingShape::Line,{80,145},{140,180},brush));
    CHECK(loaded->sampleColor({110,162},false).alpha()>0);
    return EXIT_SUCCESS;
}

static int test_vector_geometry() {
    rebuild::Document doc(240,200);
    const auto panels=rebuild::Document::comicPanels(QRectF(10,10,220,110),2,2,10,Qt::white,Qt::black,2);
    CHECK(panels.size()==4);
    CHECK(rebuild::Document::comicPanels(QRectF(0,0,20,20),2,2,30,Qt::white,Qt::black,2).isEmpty());
    CHECK(doc.addGeometryObjects(0,panels,"Comic panels"));
    CHECK(doc.layers().size()==2&&doc.activeLayer()==1&&doc.textObjectCount(1)==4);
    CHECK(doc.geometryObject(1,0)&&!doc.textObject(1,0));
    CHECK(doc.sampleColor({40,30},false)==QColor(Qt::white));
    CHECK(doc.sampleColor({120,30},false).alpha()==0);
    CHECK(doc.sampleColor({10,30},false).red()<50&&doc.sampleColor({10,30},false).alpha()>200);
    const auto original=doc.projection();
    CHECK(doc.undo()&&doc.layers().size()==1);
    CHECK(doc.redo()&&doc.projection()==original);
    CHECK(doc.selectTextObject(1,3));
    const auto panel0=*doc.geometryObject(1,0);
    const auto oldBounds=doc.textBounds(1);
    const auto preview=doc.previewTextTransform(1,{0,50},0.8,0.8,12);
    CHECK(!preview.isNull()&&doc.projection()==original);
    CHECK(doc.transformTextLayer(1,{0,50},0.8,0.8,12));
    CHECK(doc.projection()==preview&&doc.textBounds(1)!=oldBounds);
    CHECK(doc.geometryObject(1,0)->transform==panel0.transform);
    CHECK(doc.undo()&&doc.projection()==original);
    rebuild::GeometrySettings star;star.shape=rebuild::DrawingShape::Star;star.start={75,135};star.end={145,190};
    star.fill=Qt::red;star.stroke=Qt::transparent;
    CHECK(doc.addGeometryObjects(1,{star},"Unused name"));
    CHECK(doc.textObjectCount(1)==5);
    rebuild::TextSettings text;text.content="Panel";text.position={20,45};
    CHECK(doc.addTextObject(1,text)&&doc.textObjectCount(1)==6);
    auto revised=*doc.geometryObject(1,4);revised.fill=Qt::blue;
    CHECK(doc.setGeometryObject(1,4,revised));
    CHECK(doc.textObject(1,5)->content==text.content);
    const auto pixels=doc.projection();
    QTemporaryDir dir;CHECK(dir.isValid());QString error;
    const auto path=dir.filePath("mixed-vector.rebuild");CHECK(doc.saveProject(path,&error));
    auto loaded=rebuild::Document::openProject(path,&error);
    CHECK(loaded&&loaded->projection()==pixels&&loaded->textObjectCount(1)==6);
    CHECK(loaded->geometryObject(1,4)->fill==QColor(Qt::blue)&&loaded->textObject(1,5)->content==text.content);
    CHECK(loaded->removeTextObject(1,4)&&loaded->textObjectCount(1)==5);
    CHECK(loaded->undo()&&loaded->projection()==pixels);
    return EXIT_SUCCESS;
}

static int test_vector_panels() {
    rebuild::Document doc(200,160);
    const auto panel=rebuild::Document::comicPanels(QRectF(20,20,160,120),1,1,0,Qt::white,Qt::black,2);
    CHECK(panel.size()==1&&doc.addGeometryObjects(0,panel,"Quadros"));
    const auto base=doc.projection();
    CHECK(!doc.splitGeometryObject(1,0,{10,5},{190,5},10));
    const int baseline=doc.historyIndex();
    CHECK(doc.splitGeometryObject(1,0,{100,10},{100,150},10));
    CHECK(doc.textObjectCount(1)==2&&doc.historyIndex()==baseline+1);
    CHECK(doc.geometryObject(1,0)->shape==rebuild::DrawingShape::Polygon);
    CHECK(doc.sampleColor({50,80},false)==QColor(Qt::white));
    CHECK(doc.sampleColor({100,80},false).alpha()==0);
    const auto split=doc.projection();
    CHECK(doc.undo()&&doc.projection()==base&&doc.textObjectCount(1)==1);
    CHECK(doc.redo()&&doc.projection()==split&&doc.textObjectCount(1)==2);
    const auto shape=*doc.geometryObject(1,1);
    const auto vertices=rebuild::Document::geometryVertices(shape);
    CHECK(vertices.size()==4);
    const auto moved=rebuild::Document::moveGeometryVertex(shape,0,vertices.first()+QPointF(4,5));
    CHECK(moved&&moved->vertices!=shape.vertices);
    const auto preview=doc.previewGeometryObject(1,1,*moved);
    CHECK(!preview.isNull()&&doc.projection()==split);
    CHECK(doc.setGeometryObject(1,1,*moved)&&doc.projection()==preview);
    CHECK(doc.undo()&&doc.projection()==split);
    // Restrict existing native raster painting to the selected frame.
    CHECK(doc.selectGeometryInterior(1,0)&&doc.hasSelection());
    CHECK(doc.selectLayer(0)&&doc.fill(Qt::red));
    CHECK(doc.sampleColor({50,80},false).red()>200&&doc.sampleColor({150,80},false).alpha()==0);
    CHECK(doc.undo()&&doc.undo()&&!doc.hasSelection());
    const auto pixels=doc.projection();
    QTemporaryDir dir;CHECK(dir.isValid());QString error;
    const auto file=dir.filePath("custom-panels.rebuild");CHECK(doc.saveProject(file,&error));
    auto loaded=rebuild::Document::openProject(file,&error);
    CHECK(loaded&&loaded->textObjectCount(1)==2&&loaded->projection()==pixels);
    CHECK(loaded->geometryObject(1,1)->vertices==shape.vertices);
    return EXIT_SUCCESS;
}

static int test_vector_bezier() {
    rebuild::Document doc(200,160);
    rebuild::GeometrySettings curve;curve.shape=rebuild::DrawingShape::Bezier;
    curve.stroke=Qt::red;curve.strokeWidth=4;
    curve.curveNodes={{{20,80},{20,80},{55,20}},{{100,80},{70,20},{130,140}},{{180,80},{145,140},{180,80}}};
    CHECK(!rebuild::Document::geometryPath(curve).isEmpty()&&!rebuild::Document::geometryClosed(curve));
    CHECK(doc.addGeometryObjects(0,{curve},"Curvas"));
    CHECK(doc.textObjectCount(1)==1&&doc.sampleColor({100,80},false).red()>200);
    CHECK(!doc.selectGeometryInterior(1,0));
    const auto initial=doc.projection();
    const auto edit=rebuild::Document::moveGeometryTangent(curve,1,true,{140,100},true);
    CHECK(edit&&edit->curveNodes[1].outgoing==QPointF(140,100)&&edit->curveNodes[1].incoming==QPointF(60,60));
    const auto preview=doc.previewGeometryObject(1,0,*edit);
    CHECK(!preview.isNull()&&preview!=initial&&doc.projection()==initial);
    CHECK(doc.setGeometryObject(1,0,*edit)&&doc.projection()==preview);
    CHECK(doc.undo()&&doc.projection()==initial);
    const auto moved=rebuild::Document::moveGeometryVertex(curve,1,{105,85});
    CHECK(moved&&moved->curveNodes[1].anchor==QPointF(105,85)&&moved->curveNodes[1].outgoing==QPointF(135,145));
    CHECK(doc.setGeometryObject(1,0,*moved));
    rebuild::GeometrySettings closed;closed.shape=rebuild::DrawingShape::Bezier;closed.curveClosed=true;
    closed.fill=Qt::blue;closed.stroke=Qt::transparent;
    closed.curveNodes={{{25,20},{25,20},{25,20}},{{75,20},{75,20},{75,20}},{{75,60},{75,60},{75,60}},{{25,60},{25,60},{25,60}}};
    CHECK(doc.addGeometryObjects(1,{closed},"Curvas")&&doc.sampleColor({50,40},false).blue()>200);
    CHECK(doc.selectGeometryInterior(1,1)&&doc.hasSelection());doc.clearSelection();
    CHECK(doc.transformTextLayer(1,{25,0}));
    CHECK(doc.geometryObject(1,1)->curveNodes[0].anchor==QPointF(25,20));
    const auto pixels=doc.projection();
    QTemporaryDir dir;CHECK(dir.isValid());QString error;
    const auto file=dir.filePath("bezier.rebuild");CHECK(doc.saveProject(file,&error));
    auto loaded=rebuild::Document::openProject(file,&error);
    CHECK(loaded&&loaded->projection()==pixels&&loaded->textObjectCount(1)==2);
    CHECK(loaded->geometryObject(1,0)->curveNodes[1].outgoing==QPointF(135,145));
    CHECK(loaded->geometryObject(1,1)->curveClosed&&loaded->geometryObject(1,1)->transform.dx()==25);
    return EXIT_SUCCESS;
}

static int test_guides() {
    // Rulers, perspective and native symmetry are document-local.
    rebuild::Document guides(64,64);
    using rebuild::GuideType;
    CHECK(guides.symmetry().center==QPointF(32,32));
    const auto blankGuides=guides.projection();
    CHECK(guides.setGuide({GuideType::Straight,{{8,16},{48,16}}}));
    CHECK(guides.guideLines().size()==1);
    CHECK(guides.guideLines().first()==QLineF(8,16,48,16));
    const auto straight=guides.snapStroke({{2,30},{24,12},{60,30}});
    CHECK(straight.size()==3 && straight[0]==QPointF(8,16));
    CHECK(straight[1]==QPointF(24,16) && straight[2]==QPointF(48,16));
    CHECK(guides.projection()==blankGuides);
    CHECK(!guides.setGuide({GuideType::Straight,{{8,16},{8,16}}}));
    CHECK(guides.guide().type==GuideType::Straight);
    CHECK(guides.setGuide({GuideType::Infinite,{{8,16},{48,16}},false,true}));
    CHECK(guides.guideLines().isEmpty());
    CHECK(guides.snapStroke({{2,30},{60,30}}).last()==QPointF(60,16));
    CHECK(guides.setGuide({GuideType::Parallel,{{8,16},{48,16}}}));
    CHECK(guides.guideLines().size()>1);
    const auto parallel=guides.snapStroke({{12,28},{32,40},{50,10}});
    CHECK(parallel.first()==QPointF(12,28) && parallel.last()==QPointF(50,28));
    CHECK(guides.setGuide({GuideType::Perspective,{{128,32}}}));
    CHECK(!guides.guideLines().isEmpty());
    const auto onePoint=guides.snapStroke({{16,32},{24,38},{40,28}});
    CHECK(onePoint.first()==QPointF(16,32) && onePoint.last()==QPointF(40,32));
    CHECK(guides.setGuide({GuideType::Perspective,{{128,32},{16,-64},{-100,32}}}));
    const auto threePoint=guides.snapStroke({{16,32},{17,20},{40,10}});
    CHECK(qAbs(threePoint.last().x()-16)<0.001);
    CHECK(!guides.setGuide({GuideType::Perspective,{{16,32},{16,32}}}));
    CHECK(guides.setGuide({GuideType::Perspective,{{128,32},{16,-64}}}));
    CHECK(guides.projection()==blankGuides);
    CHECK(guides.setGuide({GuideType::Straight,{{8,16},{48,16}},true,false}));
    CHECK(guides.snapStroke({{16,30}}).first()==QPointF(16,30));
    CHECK(guides.setGuide({GuideType::Infinite,{{8,16},{48,16}}}));
    rebuild::Brush guideBrush;
    guideBrush.color=Qt::red;
    guideBrush.size=6;
    CHECK(guides.stroke({{12,28},{44,30}},guideBrush));
    CHECK(guides.sampleColor(QPoint(28,16),false).alpha()>200);
    CHECK(guides.sampleColor(QPoint(28,29),false).alpha()==0);
    CHECK(guides.setGuide({}));
    CHECK(guides.addLayer("Symmetry"));
    CHECK(guides.setSymmetry({{30,35},true,true,false}));
    CHECK(guides.symmetryAxes().isEmpty());
    CHECK(!guides.setSymmetry({{-1,35},true,true}));
    CHECK(guides.symmetry().center==QPointF(30,35));
    CHECK(guides.stroke({{16,16}},guideBrush));
    for (const QPoint &point:{QPoint(16,16),QPoint(44,16),QPoint(16,54),QPoint(44,54)})
        CHECK(guides.sampleColor(point,false).alpha()>200);
    CHECK(guides.setSymmetry({{30,35},true,true,true}));
    CHECK(guides.symmetryAxes().size()==2);
    CHECK(guides.addLayer("Constrained symmetry"));
    CHECK(guides.selectRectangle(QRect(0,0,30,64)));
    CHECK(guides.stroke({{16,16}},guideBrush));
    CHECK(guides.sampleColor(QPoint(16,54),false).alpha()>200);
    CHECK(guides.sampleColor(QPoint(44,54),false).alpha()==0);
    guides.clearSelection();
    CHECK(guides.setSymmetry({{30,35},false,false}));
    CHECK(guides.stroke({{20,25}},guideBrush));
    CHECK(guides.sampleColor(QPoint(40,45),false).alpha()==0);
    return EXIT_SUCCESS;
}

static int test_project() {
    // Versioned project round-trip, editable text and independent recovery.
    QTemporaryDir projectDir;
    CHECK(projectDir.isValid());
    const QString projectPath=projectDir.filePath("Artwork.rebuild");
    QString projectError;
    rebuild::Document projectDoc(192,128);
    rebuild::Brush projectBrush;
    projectBrush.color=QColor(200,10,30,180);
    projectBrush.size=12;
    CHECK(projectDoc.stroke({{12,12},{55,20}},projectBrush));
    CHECK(projectDoc.renameLayer(0,QStringLiteral("Pintura à mão")));
    CHECK(projectDoc.setLayerAlphaLocked(0,true));
    CHECK(projectDoc.addLayer("Hidden pixels"));
    CHECK(projectDoc.fill(Qt::yellow,60));
    const QColor hiddenPixel=projectDoc.sampleColor(QPoint(100,70),false);
    CHECK(projectDoc.setLayerVisible(1,false));
    CHECK(projectDoc.setLayerOpacity(1,43));
    CHECK(projectDoc.setLayerClipping(1,true));
    const auto blends=projectDoc.blendModes();
    CHECK(blends.size()>1 && projectDoc.setLayerBlend(1,blends[1]));
    rebuild::TextSettings projectText;
    projectText.content=QStringLiteral("Olá <&>\nTexto editável");
    projectText.fontSize=20;
    projectText.color=QColor(20,80,240,210);
    projectText.outlineColor=Qt::white;
    projectText.outlineWidth=1;
    projectText.fontWeight=700;
    projectText.position=QPointF(20,65);
    projectText.rotation=5;
    projectText.scaleX=1.15;
    CHECK(projectDoc.addTextLayer("Title",projectText));
    CHECK(projectDoc.setGuide({GuideType::Perspective,{{250,40},{-50,40}},false,true}));
    CHECK(projectDoc.setSymmetry({{80,60},true,false,false}));
    CHECK(projectDoc.selectRectangle(QRect(30,20,40,30)));
    CHECK(projectDoc.invertSelection());
    CHECK(projectDoc.selectLayer(2));
    const auto savedProjection=projectDoc.projection();
    const int savedHistory=projectDoc.historyIndex();
    CHECK(projectDoc.saveProject(projectPath,&projectError));
    CHECK(projectError.isEmpty() && projectDoc.historyIndex()==savedHistory);
    auto reopened=rebuild::Document::openProject(projectPath,&projectError);
    CHECK(reopened && projectError.isEmpty());
    CHECK(reopened->size()==projectDoc.size() && reopened->layers().size()==3);
    CHECK(reopened->projection()==savedProjection);
    CHECK(reopened->activeLayer()==2 && !reopened->canUndo());
    CHECK(reopened->layers()[0].name==QStringLiteral("Pintura à mão"));
    CHECK(reopened->layers()[0].alphaLocked && !reopened->layers()[1].visible);
    CHECK(reopened->layers()[1].opacity==43 && reopened->layers()[1].alphaInherited);
    CHECK(reopened->layers()[1].blend==blends[1]);
    CHECK(reopened->selectLayer(1));
    CHECK(reopened->sampleColor(QPoint(100,70),false)==hiddenPixel);
    CHECK(reopened->selectLayer(2) && reopened->isTextLayer(2));
    CHECK(reopened->textLayer(2)->content==projectText.content);
    CHECK(reopened->textLayer(2)->color==projectText.color);
    CHECK(reopened->textLayer(2)->rotation==projectText.rotation);
    CHECK(reopened->guide().handles==projectDoc.guide().handles && !reopened->guide().visible);
    CHECK(reopened->symmetry().center==QPointF(80,60) && reopened->symmetry().mirrorX);
    CHECK(reopened->hasSelection() && reopened->selectionCoverage(QPoint(40,30))==0);
    CHECK(reopened->selectionCoverage(QPoint(100,70))==255);
    projectText.content=QStringLiteral("Recovered");
    CHECK(reopened->setTextLayer(2,projectText));
    CHECK(reopened->projection()!=savedProjection);
    CHECK(reopened->undo() && reopened->projection()==savedProjection);
    CHECK(reopened->redo());
    CHECK(reopened->saveRecovery(projectPath,&projectError));
    CHECK(rebuild::Document::hasRecovery(projectPath));
    auto recovered=rebuild::Document::openRecovery(projectPath,&projectError);
    CHECK(recovered && recovered->projection()==reopened->projection());
    CHECK(recovered->textLayer(2)->content==projectText.content);
    auto originalProject=rebuild::Document::openProject(projectPath,&projectError);
    CHECK(originalProject && originalProject->projection()==savedProjection);
    // Invalid edits are rejected before changing the document. An actual I/O
    // failure must also leave the last successfully saved project intact.
    CHECK(!reopened->renameLayer(0,QString(1025,'x')));
    CHECK(reopened->layers()[0].name==QStringLiteral("Pintura à mão"));
    const auto blockedPath=projectDir.filePath("Blocked.rebuild");
    CHECK(QDir().mkdir(blockedPath));
    CHECK(!reopened->saveProject(blockedPath,&projectError) && !projectError.isEmpty());
    originalProject=rebuild::Document::openProject(projectPath,&projectError);
    CHECK(originalProject && originalProject->projection()==savedProjection);
    QFile savedFile(projectPath);
    CHECK(savedFile.open(QIODevice::ReadOnly));
    const QByteArray savedBytes=savedFile.readAll();
    savedFile.close();
    CHECK(savedBytes.size()>100 && savedBytes.at(11)==1);
    const auto invalidPath=projectDir.filePath("Invalid.rebuild");
    auto rejectFile=[&](const QByteArray &data) {
        QFile f(invalidPath);
        if (!f.open(QIODevice::WriteOnly|QIODevice::Truncate) || f.write(data)!=data.size()) return false;
        f.close();
        return !rebuild::Document::openProject(invalidPath,&projectError) && !projectError.isEmpty();
    };
    CHECK(rejectFile(savedBytes.left(savedBytes.size()-5)));
    QByteArray corrupted=savedBytes;
    corrupted[corrupted.size()-1]=char(corrupted.at(corrupted.size()-1)^1);
    CHECK(rejectFile(corrupted));
    QByteArray unknownVersion=savedBytes;
    unknownVersion[11]=127; // Deliberately unsupported future version.
    CHECK(rejectFile(unknownVersion));
    CHECK(rejectFile(savedBytes+QByteArray("extra")));
    CHECK(rebuild::Document::discardRecovery(projectPath,&projectError));
    CHECK(!rebuild::Document::hasRecovery(projectPath));
    CHECK(rebuild::Document::openProject(projectPath,&projectError)!=nullptr);
    // Active empty selection differs from no selection after reopening.
    rebuild::Document emptyMaskProject(32,32);
    emptyMaskProject.selectAll();
    CHECK(emptyMaskProject.invertSelection() && emptyMaskProject.selectionBounds().isEmpty());
    const auto emptyMaskPath=projectDir.filePath("EmptyMask.rebuild");
    CHECK(emptyMaskProject.saveProject(emptyMaskPath));
    auto emptyMaskLoaded=rebuild::Document::openProject(emptyMaskPath);
    CHECK(emptyMaskLoaded && emptyMaskLoaded->hasSelection());
    CHECK(emptyMaskLoaded->selectionBounds().isEmpty());
    CHECK(emptyMaskLoaded->selectionCoverage(QPoint(12,12))==0);
    emptyMaskProject.clearSelection();
    CHECK(emptyMaskProject.saveProject(emptyMaskPath));
    emptyMaskLoaded=rebuild::Document::openProject(emptyMaskPath);
    CHECK(emptyMaskLoaded && !emptyMaskLoaded->hasSelection());
    return EXIT_SUCCESS;
}

static int test_formats() {
    // External image codecs: lossless flat export, JPEG matte, layered PSD.
    QTemporaryDir imageDir;
    CHECK(imageDir.isValid());
    rebuild::Document formats(96,64);
    rebuild::Brush formatBrush;
    formatBrush.color=Qt::red;
    formatBrush.size=14;
    CHECK(formats.stroke({{12,12},{50,12}},formatBrush));
    const auto flat=formats.projection();
    QString ioError; QStringList ioWarnings;
    const auto pngPath=imageDir.filePath("test.png");
    CHECK(formats.exportImage(pngPath,{rebuild::ImageFormat::Png},&ioError));
    auto png=rebuild::Document::openImage(pngPath,{},&ioError);
    CHECK(png && png->projection()==flat && !png->canUndo());
    const auto webpPath=imageDir.filePath("test.webp");
    CHECK(formats.exportImage(webpPath,{rebuild::ImageFormat::WebP},&ioError));
    auto webp=rebuild::Document::openImage(webpPath,{},&ioError);
    CHECK(webp && webp->projection().size()==flat.size());
    CHECK(webp->sampleColor(QPoint(24,12)).red()>240);
    CHECK(webp->sampleColor(QPoint(90,60)).alpha()==0);
    rebuild::ImageExportOptions jpgOptions;
    jpgOptions.format=rebuild::ImageFormat::Jpeg;
    jpgOptions.quality=100;
    jpgOptions.jpegBackground=Qt::green;
    const auto jpgPath=imageDir.filePath("test.jpg");
    CHECK(formats.exportImage(jpgPath,jpgOptions,&ioError));
    auto jpg=rebuild::Document::openImage(jpgPath,{},&ioError);
    CHECK(jpg && jpg->sampleColor(QPoint(90,60)).green()>220);
    CHECK(jpg->sampleColor(QPoint(90,60)).alpha()==255);
    CHECK(formats.importImageLayer(pngPath,QPoint(8,20),&ioError));
    CHECK(formats.layers().size()==2 && formats.sampleColor(QPoint(32,32),false).red()>240);
    CHECK(formats.undo() && formats.projection()==flat);
    CHECK(formats.redo() && formats.layers().size()==2);
    CHECK(formats.renameLayer(1,QStringLiteral("Camada azul ç")));
    CHECK(formats.setLayerOpacity(1,40));
    CHECK(formats.setLayerVisible(1,false));
    CHECK(formats.setLayerAlphaLocked(1,true));
    CHECK(formats.addLayer("Empty"));
    const auto psdPath=imageDir.filePath("test.psd");
    CHECK(formats.exportImage(psdPath,{rebuild::ImageFormat::Psd},&ioError,&ioWarnings));
    auto psd=rebuild::Document::openImage(psdPath,{},&ioError,&ioWarnings);
    CHECK(psd && psd->layers().size()==3 && psd->projection()==formats.projection());
    CHECK(psd->layers()[1].name==QStringLiteral("Camada azul ç"));
    CHECK(psd->layers()[1].opacity==40 && !psd->layers()[1].visible && psd->layers()[1].alphaLocked);
    CHECK(psd->selectLayer(1) && psd->sampleColor(QPoint(32,32),false).red()>240);
    auto mergedPsd=rebuild::Document::openImage(psdPath,{true},&ioError,&ioWarnings);
    CHECK(mergedPsd && mergedPsd->layers().size()==1 && mergedPsd->projection()==formats.projection());
    CHECK(!ioWarnings.isEmpty());
    // Independent tiny RLE PSD composite fixture.
    const auto fixturePath=imageDir.filePath("fixture.psd");
    {
        QFile fixture(fixturePath);
        CHECK(fixture.open(QIODevice::WriteOnly));
        QDataStream stream(&fixture);
        stream.writeRawData("8BPS",4);
        stream<<quint16(1);
        stream.writeRawData(QByteArray(6,'\0').constData(),6);
        stream<<quint16(3)<<quint32(1)<<quint32(2)<<quint16(8)<<quint16(3);
        stream<<quint32(0)<<quint32(0)<<quint32(0)<<quint16(1);
        // PackBits rows of red, green, blue planes: red and green pixels.
        stream<<quint16(3)<<quint16(3)<<quint16(3);
        stream<<quint8(1)<<quint8(255)<<quint8(0);
        stream<<quint8(1)<<quint8(0)<<quint8(255);
        stream<<quint8(1)<<quint8(0)<<quint8(0);
        CHECK(stream.status()==QDataStream::Ok);
    }
    auto fixture=rebuild::Document::openImage(fixturePath,{},&ioError);
    CHECK(fixture && fixture->size()==QSize(2,1));
    CHECK(fixture->sampleColor(QPoint(0,0)).red()>240 && fixture->sampleColor(QPoint(1,0)).green()>240);
    const auto badImage=imageDir.filePath("broken.psd");
    {
        QFile file(badImage); CHECK(file.open(QIODevice::WriteOnly));
        CHECK(file.write("8BPS",4)==4);
    }
    CHECK(!rebuild::Document::openImage(badImage,{},&ioError) && !ioError.isEmpty());
    return EXIT_SUCCESS;
}

static int test_presets() {
    // Native preset discovery, pressure and persistent favorites.
    rebuild::Document nativeLight(64,64), nativeHeavy(64,64);
    CHECK(nativeLight.initializeBrushPresets());
    const auto brushes = nativeLight.brushPresets();
    CHECK(!brushes.isEmpty());
    QString nativeId;
    for (const auto &entry : brushes) {
        CHECK(!entry.id.isEmpty() && !entry.engine.isEmpty());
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
    CHECK(!nativeLight.rememberBrushPreset("missing"));
    CHECK(nativeLight.rememberBrushPreset(nativeId));
    CHECK(nativeHeavy.recentBrushPresets().first().id==nativeId);
    CHECK(nativeLight.rememberBrushPreset(brushes.first().id));
    CHECK(nativeHeavy.recentBrushPresets().first().id==brushes.first().id);
    CHECK(nativeLight.rememberBrushPreset(nativeId));
    CHECK(nativeHeavy.recentBrushPresets().first().id==nativeId);
    for(int i=1;i<brushes.size();++i)CHECK(brushes[i-1].name.compare(brushes[i].name,Qt::CaseInsensitive)<=0);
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
    nativeHeavy.clearSelection();
    CHECK(nativeHeavy.addLayer("Preset guides"));
    CHECK(nativeHeavy.setGuide({GuideType::Infinite,{{8,16},{52,16}}}));
    CHECK(nativeHeavy.setSymmetry({{32,32},false,true}));
    nativeBrush.size=8;
    CHECK(nativeHeavy.strokePreset(nativeId,{{QPointF(12,25),1,0},{QPointF(44,28),1,25}},nativeBrush));
    CHECK(nativeHeavy.sampleColor(QPoint(24,16),false).alpha()>0);
    CHECK(nativeHeavy.sampleColor(QPoint(24,48),false).alpha()>0);
    CHECK(nativeHeavy.sampleColor(QPoint(24,28),false).alpha()==0);
    const auto guidedPreset=nativeHeavy.projection();
    CHECK(nativeHeavy.undo());
    CHECK(nativeHeavy.sampleColor(QPoint(24,16),false).alpha()==0);
    CHECK(nativeHeavy.redo() && nativeHeavy.projection()==guidedPreset);

    // The exact temporary pixels are committed, not a re-rendered stroke.
    rebuild::Document live(96,96);
    CHECK(live.initializeBrushPresets());
    nativeBrush.size=16;nativeBrush.opacity=70;
    const auto liveBlank=live.projection();
    CHECK(live.beginStroke(nativeId,nativeBrush));
    CHECK(live.appendStrokeSample({{20,40},0.4,0}));
    QRect previewArea;
    const auto patch=live.previewStroke(&previewArea);
    CHECK(!patch.isNull() && !previewArea.isEmpty() && patch.size()==previewArea.size());
    CHECK(live.projection()==liveBlank && live.historyIndex()==0);
    CHECK(live.appendStrokeSample({{50,40},1.0,25}));
    const auto livePreview=live.previewStroke();
    CHECK(!livePreview.isNull() && livePreview!=liveBlank);
    CHECK(live.projection()==liveBlank && live.historyIndex()==0);
    CHECK(!live.appendStrokeSample({{60,40},1.3,30}));
    CHECK(live.finishStroke() && live.projection()==livePreview && live.historyIndex()==1);
    CHECK(live.sampleColor(QPoint(45,40),false).alpha()>0);
    CHECK(live.undo() && live.projection()==liveBlank);
    CHECK(live.redo() && live.projection()==livePreview);
    nativeBrush.eraser=true;nativeBrush.opacity=100;
    CHECK(live.beginStroke(nativeId,nativeBrush));
    CHECK(live.appendStrokeSample({{45,40},1.0,0}));
    const auto erased=live.previewStroke();
    CHECK(!erased.isNull() && erased!=livePreview && live.projection()==livePreview);
    live.cancelStroke();
    CHECK(live.projection()==livePreview && live.historyIndex()==1 && !live.finishStroke());
    nativeBrush.eraser=false;
    CHECK(live.beginStroke(nativeId,nativeBrush,80));
    CHECK(live.appendStrokeSample({{20,75},1.0,0}));
    CHECK(!live.previewStroke().isNull());
    CHECK(live.appendStrokeSample({{70,75},1.0,20}));
    CHECK(live.finishStroke());
    CHECK(live.sampleColor(QPoint(67,75),false).alpha()>0);
    CHECK(live.historyIndex()==2);
    CHECK(live.beginStroke(nativeId,nativeBrush));
    CHECK(live.appendStrokeSample({{30,20},1.0,0}));
    CHECK(live.addLayer("Changed layer"));
    CHECK(!live.finishStroke()); // other edits invalidate the pending session.

    // Basic brush preview is still native, including a translucent path
    // union (a frame update must not repeatedly deposit opacity).
    rebuild::Document basic(96,96), batch(96,96);
    nativeBrush.opacity=40;
    const auto basicBlank=basic.projection();
    CHECK(basic.beginStroke({},nativeBrush));
    CHECK(basic.appendStrokeSample({{20,25},1,0}));
    CHECK(!basic.previewStroke().isNull());
    CHECK(basic.appendStrokeSample({{50,25},1,20}));
    CHECK(!basic.previewStroke().isNull());
    CHECK(basic.appendStrokeSample({{20,25},1,40}));
    const auto basicPreview=basic.previewStroke();
    CHECK(basic.projection()==basicBlank && basic.historyIndex()==0);
    CHECK(batch.stroke({{20,25},{50,25},{20,25}},nativeBrush));
    CHECK(basicPreview==batch.projection());
    CHECK(basic.finishStroke() && basic.projection()==basicPreview);

    // Edit native properties without changing the installed original.
    const auto originalOptions=live.brushPresetOptions(nativeId);
    CHECK(originalOptions && originalOptions->pixelDynamics && originalOptions->tipAvailable);
    auto options=*originalOptions;
    options.autoSpacing=false;options.spacing=0.75;options.flow=0.65;
    options.angle=25;options.sizeDynamics=false;
    if(options.automaticTip){options.shape=1;options.ratio=0.5;options.hardness=0.8;}
    nativeBrush.size=24;nativeBrush.opacity=100;
    const auto sampleBefore=live.previewBrushVariant(nativeId,*originalOptions,nativeBrush);
    const auto sampleEdited=live.previewBrushVariant(nativeId,options,nativeBrush);
    CHECK(!sampleBefore.isNull());
    CHECK(!sampleEdited.isNull());
    CHECK(sampleBefore!=sampleEdited);
    const auto textures=live.brushTextures();
    CHECK(!textures.isEmpty());
    options.textureEnabled=true;options.textureId=textures.first().id;
    options.textureScale=0.75;
    CHECK(!live.previewBrushVariant(nativeId,options,nativeBrush).isNull());
    const auto custom=live.createBrushVariant(nativeId,"Rebuild test variant",options);
    CHECK(!custom.isEmpty()&&custom!=nativeId);
    const auto customOptions=live.brushPresetOptions(custom);
    CHECK(customOptions && qAbs(customOptions->spacing-0.75)<0.01);
    CHECK(qAbs(customOptions->flow-0.65)<0.01&&!customOptions->sizeDynamics);
    CHECK(customOptions->textureEnabled && customOptions->textureId==options.textureId);
    CHECK(live.brushPresetOptions(nativeId)->spacing==originalOptions->spacing);
    CHECK(live.brushPresetOptions(nativeId)->sizeDynamics==originalOptions->sizeDynamics);
    const auto restoredTexture=live.brushPresetOptions(custom);
    CHECK(restoredTexture && restoredTexture->textureEnabled);
    QTemporaryDir brushesFolder;CHECK(brushesFolder.isValid());
    const auto presetPath=brushesFolder.filePath("variant.kpp");
    CHECK(live.exportBrushPreset(custom,presetPath));
    const auto imported=live.importBrushPreset(presetPath);
    CHECK(!imported.isEmpty()&&live.brushPresetOptions(imported)->textureEnabled);
    CHECK(live.initializeBrushPresets()&&live.brushPresetOptions(custom).has_value());
    options.spacing=0;
    CHECK(live.createBrushVariant(nativeId,"Invalid",options).isEmpty());

    // Pressure curves use native interpolation and change actual rendered dabs.
    const QVector<QPointF> lowCurve{{0,0.15},{0.5,0.15},{1,0.15}};
    const QVector<QPointF> highCurve{{0,1},{1,1}};
    const auto transfer=rebuild::Document::pressureCurveSamples(lowCurve);
    CHECK(transfer.size()==65&&qAbs(transfer[32]-0.15)<0.0001);
    CHECK(rebuild::Document::pressureCurveSamples({{0,0},{0,1},{1,1}}).isEmpty());
    auto curveOptions=*originalOptions;
    curveOptions.sizeDynamics=true;curveOptions.opacityDynamics=false;
    curveOptions.sizePressureCurve=lowCurve;
    const auto smallDabs=live.previewBrushVariant(nativeId,curveOptions,nativeBrush);
    curveOptions.sizePressureCurve=highCurve;
    const auto bigDabs=live.previewBrushVariant(nativeId,curveOptions,nativeBrush);
    CHECK(!smallDabs.isNull()&&!bigDabs.isNull()&&smallDabs!=bigDabs);
    curveOptions.sizeDynamics=false;curveOptions.opacityDynamics=true;
    curveOptions.opacityPressureCurve=lowCurve;
    const auto faintDabs=live.previewBrushVariant(nativeId,curveOptions,nativeBrush);
    curveOptions.opacityPressureCurve=highCurve;
    const auto opaqueDabs=live.previewBrushVariant(nativeId,curveOptions,nativeBrush);
    CHECK(!faintDabs.isNull()&&!opaqueDabs.isNull()&&faintDabs!=opaqueDabs);
    curveOptions.sizePressureCurve={{0,0},{0,0.3},{1,1}};
    CHECK(live.createBrushVariant(nativeId,"Invalid pressure curve",curveOptions).isEmpty());
    curveOptions.sizePressureCurve=lowCurve;
    curveOptions.opacityPressureCurve=highCurve;

    // Native PNG tips: reject a blank mask, import a distinct silhouette,
    // render it through the real pixel engine, and retain the link in KPP.
    const auto tipFile=brushesFolder.filePath("asymmetric-tip.png");
    QImage tipMask(48,48,QImage::Format_ARGB32);tipMask.fill(Qt::transparent);
    for(int y=4;y<44;++y)for(int x=4;x<44;++x)
        if(x<15||y<15)tipMask.setPixelColor(x,y,Qt::white);
    CHECK(tipMask.save(tipFile,"PNG"));
    CHECK(live.importBrushTip(tipFile,false).isEmpty());
    const auto tipId=live.importBrushTip(tipFile,true);
    CHECK(!tipId.isEmpty());
    bool tipFound=false;for(const auto &tip:live.brushTips())if(tip.id==tipId)tipFound=!tip.thumbnail.isNull();
    CHECK(tipFound);
    const auto beforeTip=live.previewBrushVariant(nativeId,curveOptions,nativeBrush);
    curveOptions.pngTipId=tipId;
    const auto withTip=live.previewBrushVariant(nativeId,curveOptions,nativeBrush);
    CHECK(!beforeTip.isNull()&&!withTip.isNull()&&withTip!=beforeTip);
    const auto tipPreset=live.createBrushVariant(nativeId,"PNG pressure variant",curveOptions);
    CHECK(!tipPreset.isEmpty());
    auto persisted=live.brushPresetOptions(tipPreset);
    CHECK(persisted&&persisted->pngTipId==tipId&&!persisted->automaticTip);
    CHECK(persisted->sizePressureCurve==lowCurve&&persisted->opacityPressureCurve==highCurve);
    const auto tipPresetFile=brushesFolder.filePath("tip-variant.kpp");
    CHECK(live.exportBrushPreset(tipPreset,tipPresetFile));
    const auto importedTipPreset=live.importBrushPreset(tipPresetFile);
    CHECK(!importedTipPreset.isEmpty());
    persisted=live.brushPresetOptions(importedTipPreset);
    CHECK(persisted&&persisted->pngTipId==tipId&&persisted->opacityPressureCurve==highCurve);
    CHECK(live.initializeBrushPresets()&&live.brushPresetOptions(tipPreset).has_value());
    curveOptions.pngTipId="unknown";
    CHECK(live.createBrushVariant(nativeId,"Invalid tip",curveOptions).isEmpty());
    CHECK(live.brushPresetOptions(nativeId)->pngTipId==originalOptions->pngTipId);

    // Secondary masks must render through both native paintops. The
    // original preset is not modified when the user disables its mask.
    QString maskedId;
    for(const auto &preset:live.brushPresets())if(preset.secondaryMask){maskedId=preset.id;break;}
    CHECK(!maskedId.isEmpty());
    auto maskedOptions=live.brushPresetOptions(maskedId);
    CHECK(maskedOptions&&maskedOptions->secondaryMaskAvailable&&maskedOptions->secondaryMaskEnabled);
    nativeBrush.size=32;nativeBrush.opacity=70;nativeBrush.color=Qt::black;
    const auto maskedPreview=live.previewBrushVariant(maskedId,*maskedOptions,nativeBrush);
    CHECK(!maskedPreview.isNull());
    auto unmasked=*maskedOptions;unmasked.secondaryMaskEnabled=false;
    const auto unmaskedPreview=live.previewBrushVariant(maskedId,unmasked,nativeBrush);
    CHECK(!unmaskedPreview.isNull()&&unmaskedPreview!=maskedPreview);
    const auto maskedVariant=live.createBrushVariant(maskedId,"Secondary mask disabled",unmasked);
    CHECK(!maskedVariant.isEmpty());
    CHECK(live.brushPresetOptions(maskedVariant)&&!live.brushPresetOptions(maskedVariant)->secondaryMaskEnabled);
    CHECK(live.brushPresetOptions(maskedId)->secondaryMaskEnabled);
    rebuild::Document masked(128,128);CHECK(masked.initializeBrushPresets());
    CHECK(masked.selectRectangle(QRect(16,16,48,96)));
    const auto maskBefore=masked.projection();const int maskHistory=masked.historyIndex();
    CHECK(masked.beginStroke(maskedId,nativeBrush));
    CHECK(masked.appendStrokeSample({{24,64},1,0}));
    CHECK(masked.appendStrokeSample({{104,64},1,50}));
    const auto maskPreview=masked.previewStroke();
    CHECK(!maskPreview.isNull()&&maskPreview!=maskBefore&&masked.projection()==maskBefore);
    CHECK(masked.finishStroke()&&masked.projection()==maskPreview&&masked.historyIndex()==maskHistory+1);
    CHECK(masked.sampleColor(QPoint(84,64),false).alpha()==0);
    CHECK(masked.undo()&&masked.projection()==maskBefore);

    // The native MyPaint JSON loader, not a reimplementation, imports .myb
    // and persists its settings as a Krita KPP resource.
    bool hasMyPaint=false;
    for(const auto &preset:live.brushPresets())if(preset.engine=="mypaintbrush")hasMyPaint=true;
    if(hasMyPaint) {
        const auto mybPath=brushesFolder.filePath("native-mypaint.myb");
        CHECK(QFile::copy(QStringLiteral(REBUILD_MYPAINT_FIXTURE),mybPath));
        const auto myb=live.importBrushPreset(mybPath);
        CHECK(!myb.isEmpty()&&live.brushPresetEngine(myb)=="mypaintbrush");
        CHECK(live.brushPresetOptions(myb));
        const auto mybPreview=live.previewBrushVariant(myb,*live.brushPresetOptions(myb),nativeBrush);
        CHECK(!mybPreview.isNull());
        CHECK(live.exportBrushPreset(myb,brushesFolder.filePath("native-mypaint.kpp")));
        CHECK(live.initializeBrushPresets()&&live.brushPresetEngine(myb)=="mypaintbrush");
        QFile invalidMyb(brushesFolder.filePath("invalid.myb"));
        CHECK(invalidMyb.open(QIODevice::WriteOnly));invalidMyb.write("invalid-json");invalidMyb.close();
        CHECK(live.importBrushPreset(invalidMyb.fileName()).isEmpty());
    }
    nativeBrush.opacity=100;
    // Additional installed engines must render native strokes, and pixel
    // replacement engines are deliberately excluded from eraser selection.
    QSet<QString> testedEngines, visibleEngines;
    QString cloneId, markerId;
    for(const auto &entry:brushes) {
        if(entry.engine=="paintbrush"||testedEngines.contains(entry.engine))continue;
        testedEngines.insert(entry.engine);
        std::fprintf(stderr,"Testing native engine: %s\n",qPrintable(entry.engine));
        std::fflush(stderr);
        rebuild::Document extra(128,128);
        CHECK(extra.initializeBrushPresets());
        CHECK(extra.selectRectangle(QRect(0,0,60,128))&&extra.fill(Qt::red));
        CHECK(extra.selectRectangle(QRect(60,0,68,128))&&extra.fill(Qt::blue));
        CHECK(extra.selectRectangle(QRect(16,16,96,96)));
        const auto before=extra.projection();const int oldHistory=extra.historyIndex();
        nativeBrush.color=Qt::green;nativeBrush.size=20;
        if(entry.engine=="duplicate") {
            cloneId=entry.id;
            CHECK(!extra.beginStroke(entry.id,nativeBrush));
            CHECK(!extra.setCloneSource({-1,64}));
            CHECK(extra.setCloneSource({24,64}));
        }
        if(entry.engine=="roundmarker")markerId=entry.id;
        CHECK(extra.beginStroke(entry.id,nativeBrush));
        CHECK(extra.appendStrokeSample({{entry.engine=="duplicate"?80.0:24.0,64},0.8,0}));
        CHECK(extra.appendStrokeSample({{104,64},1,25,18,-12,0,0}));
        if(entry.engine=="experimentbrush")
            CHECK(extra.appendStrokeSample({{64,92},1,50}));
        const auto preview=extra.previewStroke();
        CHECK(!preview.isNull()&&extra.projection()==before&&extra.historyIndex()==oldHistory);
        CHECK(extra.finishStroke()&&extra.projection()==preview);
        if(preview!=before)visibleEngines.insert(entry.engine);
        CHECK(extra.sampleColor(QPoint(4,64),false)==QColor(Qt::red));
        if(!entry.eraserCompatible) {
            nativeBrush.eraser=true;CHECK(!extra.beginStroke(entry.id,nativeBrush));nativeBrush.eraser=false;
        }
    }
    CHECK(testedEngines.size()>=3&&visibleEngines.size()>=3);
    for(const auto &engine:{"duplicate","filter","roundmarker","experimentbrush","tangentnormal"})
        CHECK(testedEngines.contains(engine));
    // These engines have actual shipped presets in the runtime; explicitly
    // exercise clone and marker semantics when the corresponding resources
    // are installed. Other optional plugins are discovered dynamically.
    if(!cloneId.isEmpty()) {
        rebuild::Document clone(128,128);CHECK(clone.initializeBrushPresets());
        CHECK(clone.selectRectangle(QRect(0,0,64,128))&&clone.fill(Qt::red));
        CHECK(clone.selectRectangle(QRect(64,0,64,128))&&clone.fill(Qt::blue));
        clone.clearSelection();
        CHECK(clone.setCloneSource({24,64}));
        CHECK(clone.cloneSource()==QPointF(24,64));
        const auto before=clone.projection();const int history=clone.historyIndex();
        nativeBrush.size=28;nativeBrush.opacity=100;
        CHECK(clone.strokePreset(cloneId,{{{90,64},1,0},{{102,64},1,50}},nativeBrush));
        CHECK(clone.projection()!=before&&clone.historyIndex()==history+1);
        const auto copied=clone.sampleColor(QPoint(94,64),false);
        CHECK(copied.red()>copied.blue());
        CHECK(clone.undo()&&clone.projection()==before);
        // Capture a particular layer and keep its identity after reordering.
        CHECK(clone.addLayer("Destination"));
        CHECK(clone.cloneSourceLayer()==0);
        CHECK(clone.strokePreset(cloneId,{{{90,64},1,0},{{102,64},1,50}},nativeBrush));
        CHECK(clone.sampleColor(QPoint(94,64),false).red()>200);
        CHECK(clone.undo());
        CHECK(clone.moveLayer(0,1)&&clone.cloneSourceLayer()==1);
        CHECK(clone.selectLayer(0));
        CHECK(clone.strokePreset(cloneId,{{{90,64},1,0},{{102,64},1,50}},nativeBrush));
        CHECK(clone.sampleColor(QPoint(94,64),false).red()>200);
        CHECK(clone.undo());
        CHECK(clone.setCloneSource({24,64},true)&&clone.cloneSourceMerged());
        CHECK(clone.strokePreset(cloneId,{{{90,64},1,0},{{102,64},1,50}},nativeBrush));
        CHECK(clone.sampleColor(QPoint(94,64),false).red()>200);
        CHECK(clone.undo());
        CHECK(clone.selectLayer(1)&&clone.setCloneSource({24,64}));
        CHECK(clone.removeLayer(1)&&!clone.cloneSource());
        CHECK(!clone.beginStroke(cloneId,nativeBrush));
    }
    if(!markerId.isEmpty()) {
        rebuild::Document marker(128,128);CHECK(marker.initializeBrushPresets());
        CHECK(marker.selectRectangle(QRect(0,0,64,128)));
        nativeBrush.size=30;nativeBrush.opacity=50;nativeBrush.color=Qt::red;
        CHECK(marker.strokePreset(markerId,{{{24,64},1,0},{{104,64},1,60}},nativeBrush));
        const auto ink=marker.sampleColor(QPoint(40,64),false);
        CHECK(ink.red()>200&&ink.alpha()>100&&ink.alpha()<160);
        CHECK(marker.sampleColor(QPoint(80,64),false).alpha()==0);
        nativeBrush.eraser=true;nativeBrush.opacity=100;
        CHECK(marker.strokePreset(markerId,{{{24,64},1,0},{{56,64},1,40}},nativeBrush));
        CHECK(marker.sampleColor(QPoint(40,64),false).alpha()==0);
        nativeBrush.eraser=false;
    }
    // Sparse previews on a large canvas transmit only changed 256px tiles,
    // rather than repeatedly exporting a growing full-stroke rectangle.
    rebuild::Document large(4096,4096);
    CHECK(large.initializeBrushPresets());
    nativeBrush.size=14;nativeBrush.color=Qt::black;
    CHECK(large.beginStroke(nativeId,nativeBrush));
    CHECK(large.appendStrokeSample({{200,200},0.8,0,12,-15,20,0.1}));
    const auto tiles=large.previewStrokeTiles();
    CHECK(!tiles.isEmpty()&&tiles.size()<=4);
    for(const auto &tile:tiles)CHECK(tile.region.width()<=256&&tile.region.height()<=256&&tile.pixels.size()==tile.region.size());
    CHECK(large.previewStrokeTiles().isEmpty());
    CHECK(large.appendStrokeSample({{260,210},0.8,20,20,-10,40,0.2}));
    CHECK(!large.previewStrokeTiles().isEmpty()&&large.historyIndex()==0);
    CHECK(large.finishStroke()&&large.historyIndex()==1);
    CHECK(large.sampleColor(QPoint(230,205),false).alpha()>0);
    return EXIT_SUCCESS;
}

struct TestCase { const char *name; int (*run)(); };
static int test_text_background_and_order(){
    using namespace rebuild;
    Document doc(400,280);
    TextSettings first;first.content="AAA";first.fontSize=36;first.position={100,110};
    first.backgroundColor=Qt::red;first.marginX=20;first.marginY=12;
    CHECK(doc.addTextLayer("Text",first));
    const auto bounds=doc.textBounds(1);CHECK(bounds.width()>40&&bounds.height()>24);
    const QPoint sample(qRound(bounds.left()+6),qRound(bounds.center().y()));
    const auto pixel=[&]{return doc.projection().pixelColor(sample);};
    CHECK(pixel().red()>200&&pixel().blue()<50&&pixel().alpha()>240);
    const auto red=doc.projection();
    TextSettings second=first;second.backgroundColor=Qt::blue;
    const auto blue=doc.previewTextObject(1,-1,second);
    CHECK(!blue.isNull()&&blue!=red&&doc.projection()==red&&doc.textObjectCount(1)==1);
    CHECK(doc.addTextObject(1,second)&&doc.projection()==blue);
    CHECK(pixel().blue()>200&&pixel().red()<50);
    const int before=doc.historyIndex();
    CHECK(!doc.moveVectorObject(1,0,0)&&!doc.moveVectorObject(1,-1,1)&&doc.historyIndex()==before);
    // Move an unselected object. Selection follows the blue object's identity.
    CHECK(doc.moveVectorObject(1,0,1)&&doc.historyIndex()==before+1);
    CHECK(doc.selectedTextObject(1)==0&&doc.textLayer(1)->backgroundColor==QColor(Qt::blue));
    CHECK(pixel().red()>200&&pixel().blue()<50&&doc.textObjectAt(1,sample)==1);
    const auto redOnTop=doc.projection();
    CHECK(doc.undo()&&doc.projection()==blue&&doc.selectedTextObject(1)==1);
    CHECK(doc.redo()&&doc.projection()==redOnTop&&doc.selectedTextObject(1)==0);
    // Mixed path and text ordering shares the same vector stack.
    GeometrySettings path;path.shape=DrawingShape::Rectangle;path.start=sample-QPoint(4,4);path.end=sample+QPoint(4,4);
    path.fill=Qt::green;path.stroke=Qt::transparent;path.strokeWidth=0;
    CHECK(doc.addGeometryObjects(1,{path},"Vector")&&doc.selectedTextObject(1)==2);
    CHECK(pixel().green()>180&&pixel().red()<50);
    CHECK(doc.moveVectorObject(1,2,0)&&doc.selectedTextObject(1)==0&&doc.geometryObject(1,0));
    CHECK(pixel().red()>200&&doc.textObject(1,2)->backgroundColor==QColor(Qt::red));
    CHECK(doc.selectTextObject(1,2));
    auto updated=*doc.textLayer(1);updated.backgroundColor=QColor(255,255,0,180);updated.marginX=26;updated.marginY=16;
    const auto beforeStyle=doc.projection();
    const auto preview=doc.previewTextObject(1,2,updated);
    CHECK(!preview.isNull()&&preview!=beforeStyle&&doc.projection()==beforeStyle);
    CHECK(doc.setTextLayer(1,updated)&&doc.projection()==preview);
    const auto beforeMove=doc.textBounds(1);
    const auto transformed=doc.previewTextTransform(1,{50,40},1.15,1.15,30);
    CHECK(!transformed.isNull()&&transformed!=preview&&doc.projection()==preview);
    CHECK(doc.transformTextLayer(1,{50,40},1.15,1.15,30)&&doc.projection()==transformed);
    CHECK(QLineF(doc.textBounds(1).center(),beforeMove.center()).length()>30);
    CHECK(doc.textLayer(1)->backgroundColor==updated.backgroundColor&&doc.textLayer(1)->marginX==26);
    CHECK(doc.undo()&&doc.projection()==preview);CHECK(doc.redo()&&doc.projection()==transformed);
    // Persist editable settings, object order, affine geometry and pixel cache.
    QTemporaryDir dir;CHECK(dir.isValid());const auto file=dir.filePath("caption.rebuild");
    CHECK(doc.saveProject(file));QFile source(file);CHECK(source.open(QIODevice::ReadOnly));
    auto bytes=source.readAll();source.close();CHECK(bytes.size()>12&&bytes.at(11)==7);
    auto restored=Document::openProject(file);
    CHECK(restored&&restored->projection()==transformed&&restored->textObjectCount(1)==3&&restored->geometryObject(1,0));
    const auto saved=restored->textObject(1,2);
    CHECK(saved&&saved->backgroundColor==updated.backgroundColor&&saved->marginX==26&&saved->marginY==16);
    CHECK(restored->selectTextObject(1,2));
    auto noBackground=*saved;noBackground.backgroundColor=Qt::transparent;
    CHECK(restored->setTextLayer(1,noBackground)&&restored->projection()!=transformed);
    CHECK(restored->undo()&&restored->projection()==transformed);
    auto invalid=*saved;invalid.marginX=-1;
    CHECK(!restored->setTextLayer(1,invalid)&&restored->projection()==transformed);
    // A version downgrade must not silently lose the editable background.
    bytes[11]=6;QFile old(dir.filePath("wrong-version.rebuild"));CHECK(old.open(QIODevice::WriteOnly));
    CHECK(old.write(bytes)==bytes.size());old.close();
    CHECK(!Document::openProject(old.fileName()));
    return EXIT_SUCCESS;
}

static int test_typography(){
    using namespace rebuild;
    Document doc(440,440);
    TextSettings base;base.content="HELLO";base.fontSize=32;base.position={200,60};
    CHECK(doc.addTextLayer("Text",base));
    const auto horizontal=doc.projection();const auto horizontalBounds=doc.textBounds(1);
    CHECK(horizontalBounds.width()>horizontalBounds.height());
    auto styled=base;styled.spans.append({1,3,700,1,Qt::red});
    auto preview=doc.previewTextObject(1,0,styled);
    CHECK(!preview.isNull()&&preview!=horizontal&&doc.projection()==horizontal);
    CHECK(doc.setTextLayer(1,styled)&&doc.projection()==preview);
    bool red=false,black=false;
    for(int y=0;y<preview.height();++y)for(int x=0;x<preview.width();++x){
        const auto c=preview.pixelColor(x,y);
        if(c.alpha()>128&&c.red()>180&&c.green()<50&&c.blue()<50)red=true;
        if(c.alpha()>128&&c.red()<50&&c.green()<50&&c.blue()<50)black=true;
    }
    CHECK(red&&black);
    auto vertical=styled;vertical.writingMode=TextWritingMode::VerticalRightToLeft;
    const auto upright=doc.previewTextObject(1,0,vertical);
    CHECK(!upright.isNull()&&upright!=preview&&doc.projection()==preview);
    CHECK(doc.setTextLayer(1,vertical)&&doc.projection()==upright);
    const auto verticalBounds=doc.textBounds(1);
    CHECK(verticalBounds.height()>verticalBounds.width()&&verticalBounds.height()>horizontalBounds.height());
    CHECK(doc.undo()&&doc.projection()==preview);CHECK(doc.redo()&&doc.projection()==upright);
    // Explicit newlines advance to new columns in opposite directions.
    vertical.content="HELLO\nWORLD";
    CHECK(doc.setTextLayer(1,vertical));const auto rl=doc.textBounds(1);
    vertical.writingMode=TextWritingMode::VerticalLeftToRight;
    CHECK(doc.setTextLayer(1,vertical));const auto lr=doc.textBounds(1);
    CHECK(lr.center().x()>rl.center().x()+10);
    const auto transformed=doc.previewTextTransform(1,{22,25},1.1,1.1,15);
    CHECK(!transformed.isNull()&&doc.transformTextLayer(1,{22,25},1.1,1.1,15)&&doc.projection()==transformed);
    auto saved=doc.textLayer(1);CHECK(saved&&saved->spans.size()==1&&saved->spans[0].color==QColor(Qt::red));
    auto invalid=*saved;invalid.spans.append({2,2,700,-1,{}});
    CHECK(!doc.setTextLayer(1,invalid)&&doc.projection()==transformed);
    invalid=*saved;invalid.spans[0].length=200;
    CHECK(!doc.setTextLayer(1,invalid));
    QTemporaryDir dir;CHECK(dir.isValid());auto path=dir.filePath("typography.rebuild");CHECK(doc.saveProject(path));
    QFile file(path);CHECK(file.open(QIODevice::ReadOnly));auto bytes=file.readAll();file.close();CHECK(bytes.size()>12&&bytes[11]==8);
    auto restored=Document::openProject(path);CHECK(restored&&restored->projection()==transformed);
    auto text=restored->textLayer(1);CHECK(text&&text->content==vertical.content&&text->writingMode==TextWritingMode::VerticalLeftToRight);
    CHECK(text->spans.size()==1&&text->spans[0].start==1&&text->spans[0].length==3&&text->spans[0].weight==700&&text->spans[0].italic==1);
    CHECK(text->spans[0].color==QColor(Qt::red));
    text->spans.clear();CHECK(restored->setTextLayer(1,*text)&&restored->projection()!=transformed);
    CHECK(restored->undo()&&restored->projection()==transformed);
    bytes[11]=7;QFile wrong(dir.filePath("downgrade.rebuild"));CHECK(wrong.open(QIODevice::WriteOnly));
    CHECK(wrong.write(bytes)==bytes.size());wrong.close();CHECK(!Document::openProject(wrong.fileName()));
    return EXIT_SUCCESS;
}

static const TestCase cases[] = {
    {"layers",test_layers},
    {"text_flow",test_text_flow},
    {"vertical_flow",test_vertical_flow},
    {"span_flow",test_span_flow},
    {"extended_spans",test_extended_spans},
    {"panel_mask",test_panel_mask},
    {"screen_tone",test_screen_tone},
    {"full_resolution",test_full_resolution},
    {"selection_outlines",test_selection_outlines},
    {"selection_brush",test_selection_brush},
    {"native_gaps",test_native_gaps},
    {"selection",test_selection},
    {"fill",test_fill},
    {"gradient_clipboard",test_gradient_clipboard},
    {"clipping",test_clipping},
    {"transform",test_transform},
    {"filters",test_filters},
    {"history",test_history},
    {"text",test_text},
    {"vector_objects",test_vector_objects},
    {"text_background_order",test_text_background_and_order},
    {"typography",test_typography},
    {"vector_geometry",test_vector_geometry},
    {"vector_panels",test_vector_panels},
    {"vector_bezier",test_vector_bezier},
    {"guides",test_guides},
    {"project",test_project},
    {"formats",test_formats},
    {"presets",test_presets},
};

int main(int argc,char **argv) {
    std::fprintf(stderr, "REBUILD_SMOKE_ENTERED_MAIN\n");
    std::fflush(stderr);
    if (argc==2 && std::strcmp(argv[1],"--list")==0) {
        for (const auto &test:cases) std::puts(test.name);
        return EXIT_SUCCESS;
    }
    const QByteArray requested=argc==2 ? QByteArray(argv[1]) : QByteArray();
    if (argc>2) return EXIT_FAILURE;
    QApplication app(argc,argv);
    app.setApplicationName(QStringLiteral("RebuildStudioTest"));
    QStandardPaths::setTestModeEnabled(true);
    bool found=false, passed=true;
    for (const auto &test:cases) {
        if (!requested.isEmpty() && requested!=test.name) continue;
        found=true;
        std::fprintf(stderr,"RUN %s\n",test.name);
        std::fflush(stderr);
        try {
            const bool ok=test.run()==EXIT_SUCCESS;
            std::fprintf(stderr,"%s %s\n",ok?"PASS":"FAIL",test.name);
            passed=ok && passed;
        } catch (const std::exception &error) {
            std::fprintf(stderr,"FAIL %s: %s\n",test.name,error.what());
            passed=false;
        } catch (...) {
            std::fprintf(stderr,"FAIL %s: unknown exception\n",test.name);
            passed=false;
        }
        std::fflush(stderr);
    }
    return found && passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
