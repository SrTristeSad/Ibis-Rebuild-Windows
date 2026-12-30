// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/RasterResolution.h>
#include <QImage>
#include <QPolygonF>
#include <algorithm>
#include <cmath>

namespace rebuild {
enum class LassoFill { Overlap, Saturate, Exclude };

// Resolve loops before applying the document selection. A half-selected
// pixel must be clipped once even when the lasso winds around it twice.
inline QImage lassoCoverage(QSize size,const QPolygonF &path,LassoFill mode,bool antialias,double opacity){
    if(size.isEmpty()||!RasterResolution::native(size)||path.size()<3||
       !std::isfinite(opacity)||opacity<0||opacity>1)return {};
    for(const auto p:path)if(!std::isfinite(p.x())||!std::isfinite(p.y()))return {};
    QImage mask(size,QImage::Format_Alpha8);
    if(mask.isNull())return {};
    mask.fill(0);
    const int samples=antialias?4:1;
    const int width=size.width(),height=size.height();
    struct Edge {int begin,end,sign;double x,y,slope;};
    QVector<Edge> edges;
    auto firstSample=[&](double y){
        return int(std::ceil(std::clamp(y*samples-.5,0.,double(height*samples))));
    };
    QPointF a=path.last();
    for(auto b:path){
        const auto lo=firstSample(std::min(a.y(),b.y()));
        const auto hi=firstSample(std::max(a.y(),b.y()));
        if(lo<hi)edges.append(Edge{lo,hi,b.y()>a.y()?1:-1,a.x(),a.y(),(b.x()-a.x())/(b.y()-a.y())});
        a=b;
    }
    if(edges.isEmpty())return mask;
    std::sort(edges.begin(),edges.end(),[](const Edge &a,const Edge &b){return a.begin<b.begin;});
    struct Crossing {double x;int sign;};
    QVector<Crossing> hits;
    QVector<Edge> active;
    QVector<double> row(width);
    int next=0;
    for(int line=edges.front().begin;line<height*samples;++line){
        while(next<edges.size()&&edges[next].begin==line)active.append(edges[next++]);
        active.erase(std::remove_if(active.begin(),active.end(),[&](const Edge &e){return e.end<=line;}),active.end());
        if(active.isEmpty()&&next==edges.size()&&line%samples==0)break;
        const double y=(line+.5)/samples;
        hits.clear();
        for(const auto &edge:active)hits.append(Crossing{edge.x+(y-edge.y)*edge.slope,edge.sign});
        std::sort(hits.begin(),hits.end(),[](auto a,auto b){return a.x<b.x;});
        int winding=0;
        double left=0;
        for(const auto &hit:hits){
            const double right=std::clamp(hit.x,0.,double(width));
            const int count=std::abs(winding);
            if(right>left&&count&&(mode!=LassoFill::Exclude||count%2)){
                const double alpha=mode==LassoFill::Overlap&&count>1?1-std::pow(1-opacity,count):opacity;
                if(antialias){
                    for(int x=int(left);x<right;++x)
                        row[x]+=alpha*(std::min(right,x+1.)-std::max(left,double(x)));
                }else{
                    for(int x=int(std::ceil(left-.5));x+.5<right;++x)row[x]=alpha;
                }
            }
            left=right;winding+=hit.sign;
        }
        if((line+1)%samples==0){
            auto *out=mask.scanLine(line/samples);
            for(int x=0;x<width;++x)out[x]=uchar(std::clamp(qRound(row[x]*255/samples),0,255));
            row.fill(0);
        }
    }
    return mask;
}
}
