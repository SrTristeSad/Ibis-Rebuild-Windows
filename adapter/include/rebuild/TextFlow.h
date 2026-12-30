// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QFont>
#include <QFontMetricsF>
#include <QStringList>
#include <QTextBoundaryFinder>
#include <QTextLayout>
#include <QVector>
#include <algorithm>

namespace rebuild {
// Visual lines are a projection. Never put soft breaks in the editable source.
struct TextFlow {
    QStringList lines;
    qreal advance=0;
    static constexpr int maxWidth=65536;

    static TextFlow wrap(const QString &source,QFont font,qreal spacing,int width){
        TextFlow result;
        font.setLetterSpacing(QFont::AbsoluteSpacing,spacing);
        const QFontMetricsF metrics(font);
        QTextOption options;
        options.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        options.setUseDesignMetrics(true);
        const auto paragraphs=QString(source).replace("\r\n","\n").replace('\r','\n').split('\n');
        auto append=[&](const QString &line){
            result.lines.append(line);
            result.advance=std::max(result.advance,metrics.horizontalAdvance(line));
        };
        for(const auto &paragraph:paragraphs){
            if(width<=0||paragraph.isEmpty()){append(paragraph);continue;}
            QTextLayout layout(paragraph,font);
            layout.setTextOption(options);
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
                append(paragraph.mid(start,end-start));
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
    static TextFlow vertical(const QString &source,qreal cell,qreal spacing,int height){
        TextFlow result;
        cell=std::max(1.,cell);
        const auto step=verticalStep(cell,spacing);
        const int capacity=height>0?1+int(std::max(0.,std::min(height,maxWidth)-cell)/step):0;
        const auto paragraphs=QString(source).replace("\r\n","\n").replace('\r','\n').split('\n');
        for(const auto &paragraph:paragraphs){
            if(paragraph.isEmpty()){result.lines.append(QString());continue;}
            QTextBoundaryFinder clusters(QTextBoundaryFinder::Grapheme,paragraph);
            QTextBoundaryFinder breaks(QTextBoundaryFinder::Line,paragraph);
            QVector<int> offsets{0},lastBreak{0};
            for(int end=clusters.toNextBoundary();end>=0;end=clusters.toNextBoundary()){
                breaks.setPosition(end);
                lastBreak.append(breaks.isAtBoundary()?int(offsets.size()):lastBreak.last());
                offsets.append(end);
            }
            const int count=int(offsets.size())-1;
            for(int start=0;start<count;){
                int end=capacity?start+std::min(capacity,count-start):count;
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
                    result.lines.append(paragraph.mid(offsets[start],offsets[visible]-offsets[start]));
                    result.advance=std::max(result.advance,cell+std::max(0,visible-start-1)*step);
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
