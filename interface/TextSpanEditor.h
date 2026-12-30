// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/Document.h>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextDocument>

namespace textEditor {
// Explicit overrides use private QTextCharFormat properties; ordinary font
// changes are the object's base style, not a new override on every glyph.
constexpr int SpanWeight=QTextFormat::UserProperty+1;
constexpr int SpanItalic=QTextFormat::UserProperty+2;
constexpr int SpanColor=QTextFormat::UserProperty+3;
inline QTextCharFormat spanFormat(const rebuild::TextSpan &span){
    QTextCharFormat f;
    if(span.weight){f.setProperty(SpanWeight,span.weight);f.setFontWeight(span.weight);}
    if(span.italic>=0){f.setProperty(SpanItalic,span.italic);f.setFontItalic(span.italic!=0);}
    if(span.color.isValid()){f.setProperty(SpanColor,span.color);f.setForeground(span.color);}
    return f;
}
inline QVector<rebuild::TextSpan> textSpans(const QTextDocument *doc){
    QVector<rebuild::TextSpan> result;
    for(auto block=doc->begin();block.isValid();block=block.next())
        for(auto it=block.begin();!it.atEnd();++it){
            const auto fragment=it.fragment();if(!fragment.isValid())continue;
            const auto f=fragment.charFormat();
            rebuild::TextSpan span;
            span.start=fragment.position();span.length=fragment.length();
            if(f.hasProperty(SpanWeight))span.weight=f.intProperty(SpanWeight);
            if(f.hasProperty(SpanItalic))span.italic=f.intProperty(SpanItalic);
            if(f.hasProperty(SpanColor))span.color=f.property(SpanColor).value<QColor>();
            if(span.weight==0&&span.italic==-1&&!span.color.isValid())continue;
            if(!result.isEmpty()){
                auto &last=result.last();
                if(last.start+last.length==span.start&&last.weight==span.weight&&
                   last.italic==span.italic&&last.color==span.color){last.length+=span.length;continue;}
            }
            result.append(span);
        }
    return result;
}
}
