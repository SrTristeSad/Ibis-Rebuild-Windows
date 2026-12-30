// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/Document.h>
#include <QFont>
#include <QFontMetricsF>
#include <QStringList>
#include <QTextBoundaryFinder>
#include <QTextCharFormat>
#include <QTextLayout>
#include <QVector>
#include <algorithm>

namespace rebuild {
// Visual lines are a projection. Never put soft breaks in the editable source.
struct TextFlow {
    QStringList lines;
    // Source coordinates are UTF-16, as in QTextCursor and TextSpan. A soft
    // break may replace several spaces or split a word without removing any.
    QVector<int> starts;
    static QVector<TextSpan> slice(const QVector<TextSpan> &spans,int start,int length){
        QVector<TextSpan> result;
        auto it=std::partition_point(spans.cbegin(),spans.cend(),
            [start](const TextSpan &s){return s.start+s.length<=start;});
        for(;it!=spans.cend()&&it->start<start+length;++it){
            const int left=std::max(start,it->start);
            const int right=std::min(start+length,it->start+it->length);
            if(right>left){
                auto copy=*it;copy.start=left-start;copy.length=right-left;
                result.append(copy);
            }
        }
        return result;
    }
    QVector<TextSpan> projected(const QVector<TextSpan> &spans)const{
        QVector<TextSpan> result;
        if(spans.isEmpty())return result;
        int offset=0;
        for(int i=0;i<lines.size();++i){
            for(auto span:slice(spans,starts.at(i),int(lines[i].size()))){
                span.start+=offset;result.append(span);
            }
            offset+=int(lines[i].size())+1;
        }
        return result;
    }
    static QList<QTextLayout::FormatRange> formats(const QVector<TextSpan> &spans){
        QList<QTextLayout::FormatRange> result;
        for(const auto &span:spans){
            QTextCharFormat f;
            if(!span.fontFamily.isEmpty())f.setFontFamilies(QStringList{span.fontFamily});
            if(span.fontSize)f.setProperty(QTextFormat::FontPixelSize,span.fontSize);
            if(span.weight)f.setFontWeight(span.weight);
            if(span.italic>=0)f.setFontItalic(span.italic!=0);
            if(span.color.isValid())f.setForeground(span.color);
            result.append(QTextLayout::FormatRange{span.start,span.length,f});
        }
        return result;
    }
    qreal advance=0;
    static constexpr int maxWidth=65536;

    static TextFlow wrap(const QString &source,QFont font,qreal spacing,int width,
                         const QVector<TextSpan> &spans={}){
        TextFlow result;
        font.setLetterSpacing(QFont::AbsoluteSpacing,spacing);
        const QFontMetricsF metrics(font);
        QTextOption options;
        options.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        options.setUseDesignMetrics(true);
        const auto paragraphs=QString(source).replace("\r\n","\n").replace('\r','\n').split('\n');
        int offset=0;
        auto append=[&](const QString &line,int sourceStart,qreal measured=-1){
            result.starts.append(sourceStart);
            result.lines.append(line);
            result.advance=std::max(result.advance,measured<0?metrics.horizontalAdvance(line):measured);
        };
        for(const auto &paragraph:paragraphs){
            const int base=offset;
            offset+=int(paragraph.size())+1;
            if(width<=0||paragraph.isEmpty()){append(paragraph,base);continue;}
            QTextLayout layout(paragraph,font);
            layout.setTextOption(options);
            const auto local=slice(spans,base,int(paragraph.size()));
            if(!local.isEmpty())layout.setFormats(formats(local));
            layout.beginLayout();
            for(;;){
                auto line=layout.createLine();
                if(!line.isValid())break;
                line.setLineWidth(std::min(width,maxWidth));
                const int start=line.textStart();
                int end=start+line.textLength();
                // Qt includes separator spaces in the preceding line. Keep
                // intentional paragraph indentation and hard line endings.
                if(end<paragraph.size())
                    while(end>start&&paragraph.at(end-1)==' ')--end;
                append(paragraph.mid(start,end-start),base+start,local.isEmpty()?-1:line.horizontalAdvance());
            }
            layout.endLayout();
        }
        return result;
    }
    // Upright SVG text advances down the column, one grapheme per cell.
    // Use the same cell and pixel spacing for the handles and the projection.
    static qreal verticalStep(qreal cell,qreal spacing){
        return std::max(1.,cell+spacing);
    }
    static qreal cellFor(const QVector<TextSpan> &spans,int position,qreal cell,qreal baseSize){
        if(spans.isEmpty()||baseSize<=0)return cell;
        const auto it=std::partition_point(spans.cbegin(),spans.cend(),
            [position](const TextSpan &s){return s.start+s.length<=position;});
        return it!=spans.cend()&&it->start<=position&&it->fontSize?
            std::max(1.,cell*it->fontSize/baseSize):cell;
    }
    static TextFlow vertical(const QString &source,qreal cell,qreal spacing,int height,
                             const QVector<TextSpan> &spans={},qreal baseSize=0){
        TextFlow result;
        cell=std::max(1.,cell);
        const int limit=std::clamp(height,0,maxWidth);
        const auto paragraphs=QString(source).replace("\r\n","\n").replace('\r','\n').split('\n');
        int offset=0;
        for(const auto &paragraph:paragraphs){
            const int base=offset;
            offset+=int(paragraph.size())+1;
            if(paragraph.isEmpty()){result.lines.append(QString());result.starts.append(base);continue;}
            QTextBoundaryFinder clusters(QTextBoundaryFinder::Grapheme,paragraph);
            QTextBoundaryFinder breaks(QTextBoundaryFinder::Line,paragraph);
            QVector<int> offsets{0},lastBreak{0};
            for(int end=clusters.toNextBoundary();end>=0;end=clusters.toNextBoundary()){
                breaks.setPosition(end);
                lastBreak.append(breaks.isAtBoundary()?int(offsets.size()):lastBreak.last());
                offsets.append(end);
            }
            const int count=int(offsets.size())-1;
            QVector<qreal> advances{0};
            for(int k=0;k<count;++k){
                const qreal h=cellFor(spans,base+offsets[k],cell,baseSize);
                advances.append(advances.last()+verticalStep(h,spacing));
            }
            auto extent=[&](int start,int end){
                if(end<=start)return 0.;
                return advances[end-1]-advances[start]+cellFor(spans,base+offsets[end-1],cell,baseSize);
            };
            for(int start=0;start<count;){
                int end=limit?start+1:count;
                while(end<count&&extent(start,end+1)<=limit)++end;
                if(end<count&&lastBreak[end]>start&&paragraph.at(offsets[end])!=' ')
                    end=lastBreak[end];
                // Hide spaces at a soft break only. Keep hard breaks and the
                // complete editable string, including spaces, in the draft.
                int visible=end;
                if(end<count){
                    while(visible>start&&paragraph.at(offsets[visible-1])==' ')--visible;
                    while(end<count&&paragraph.at(offsets[end])==' ')++end;
                }
                if(visible>start||end==count){
                    result.starts.append(base+offsets[start]);
                    result.lines.append(paragraph.mid(offsets[start],offsets[visible]-offsets[start]));
                    result.advance=std::max(result.advance,extent(start,visible));
                }
                start=end;
            }
        }
        return result;
    }
    // Native objects are centered on the ink, not on unused box space.
    qreal centerOffset(int width,int alignment)const{
        return (alignment-1)*std::max(0.,width-advance)/2.;
    }
};
}
