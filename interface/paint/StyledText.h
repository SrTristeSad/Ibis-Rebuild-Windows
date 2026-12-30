// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/TextFlow.h>
#include <QJsonArray>
#include <QJsonObject>
#include <QGlyphRun>
#include <QRawFont>

namespace paintText {
inline QJsonArray encode(const QVector<rebuild::TextSpan> &spans){
    QJsonArray result;
    for(const auto &s:spans){
        QJsonObject o{{"start",s.start},{"length",s.length},{"weight",s.weight},{"italic",s.italic}};
        if(s.color.isValid())o["color"]=s.color.name(QColor::HexArgb);
        if(!s.fontFamily.isEmpty())o["fontFamily"]=s.fontFamily;
        if(s.fontSize)o["fontSize"]=s.fontSize;
        if(s.outlineWidth>=0)o["outlineWidth"]=s.outlineWidth;
        if(s.outlineColor.isValid())o["outlineColor"]=s.outlineColor.name(QColor::HexArgb);
        result.append(o);
    }
    return result;
}
inline bool decode(const QJsonValue &value,const QString &text,QVector<rebuild::TextSpan> &spans){
    if(value.isUndefined())return true;
    if(!value.isArray()||value.toArray().size()>text.size())return false;
    int previous=0;
    QVector<rebuild::TextSpan> result;
    const auto split=[&](int pos){
        return pos>0&&pos<text.size()&&text.at(pos).isLowSurrogate()&&text.at(pos-1).isHighSurrogate();
    };
    for(const auto &item:value.toArray()){
        const auto o=item.toObject();
        rebuild::TextSpan s;
        s.start=o.value("start").toInt(-1);s.length=o.value("length").toInt();
        s.weight=o.value("weight").toInt(-1);s.italic=o.value("italic").toInt(-2);
        if(o.contains("color")){
            s.color=QColor(o.value("color").toString());
            if(!s.color.isValid())return false;
        }
        if(o.contains("fontFamily")){
            s.fontFamily=o.value("fontFamily").toString();
            if(s.fontFamily.isEmpty())return false;
        }
        if(o.contains("fontSize")){
            s.fontSize=o.value("fontSize").toInt(-1);
            if(s.fontSize<1)return false;
        }
        if(o.contains("outlineWidth")){
            s.outlineWidth=o.value("outlineWidth").toInt(-1);
            if(s.outlineWidth<0)return false;
        }
        if(o.contains("outlineColor")){
            s.outlineColor=QColor(o.value("outlineColor").toString());
            if(!s.outlineColor.isValid())return false;
        }
        if(s.start<previous||s.length<=0||s.length>text.size()-s.start||
           split(s.start)||split(s.start+s.length)||!s.validStyle())return false;
        previous=s.start+s.length;
        result.append(s);
    }
    spans=std::move(result);
    return true;
}

// Keep the edit handles and the existing large-document fallback styled.
// One layout per line keeps bidi and shaping across adjacent styles.
struct Ink {QPainterPath path;QColor color;int outlineWidth=-1;QColor outlineColor;};
inline qreal linePaths(const QString &text,const QFont &font,const QVector<rebuild::TextSpan> &spans,
                       qreal y,qreal width,int alignment,QVector<Ink> &ink){
    if(text.isEmpty())return 0;
    QTextLayout layout(text,font);
    layout.setFormats(rebuild::TextFlow::formats(spans));
    layout.beginLayout();
    auto line=layout.createLine();
    if(line.isValid())line.setLineWidth(1e7);
    layout.endLayout();
    if(!line.isValid())return 0;
    const qreal advance=line.horizontalAdvance();
    const qreal x=(width-advance)*alignment/2.;
    auto draw=[&](int start,int end,const rebuild::TextSpan &style){
        if(start>=end)return;
        QPainterPath path;
        for(const auto &run:line.glyphRuns(start,end-start)){
            const auto raw=run.rawFont();
            const auto glyphs=run.glyphIndexes();
            const auto positions=run.positions();
            for(int i=0;i<glyphs.size();++i)
                path.addPath(raw.pathForGlyph(glyphs[i]).translated(positions[i]+QPointF(x,y)));
        }
        ink.append(Ink{path,style.color,style.outlineWidth,style.outlineColor});
    };
    int pos=0;
    for(const auto &s:spans){
        draw(pos,s.start,{});
        draw(s.start,s.start+s.length,s);
        pos=s.start+s.length;
    }
    draw(pos,int(text.size()),{});
    return advance;
}
}
