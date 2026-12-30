// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QFont>
#include <QFontMetricsF>
#include <QStringList>
#include <QTextLayout>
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
    // Native objects are centered on the ink, not on unused box space.
    qreal centerOffset(int width,int alignment)const{
        return (alignment-1)*std::max(0.,width-advance)/2.;
    }
};
}
