// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/Document.h>
#include <QPainterPathStroker>
#include <algorithm>
#include <cmath>

namespace rebuild::vectorTools {
// Parameters use segment index + local cubic parameter. Flatten only for
// intersection tests. Retained spans use the original cubic control points.
struct Cubic {
    QPointF a,b,c,d;
    std::pair<Cubic,Cubic> split(double t)const{
        const QPointF ab=a+t*(b-a),bc=b+t*(c-b),cd=c+t*(d-c);
        const QPointF left=ab+t*(bc-ab),right=bc+t*(cd-bc),mid=left+t*(right-left);
        return {{a,ab,left,mid},{mid,right,cd,d}};
    }
};
inline int segments(const GeometrySettings &g){
    return int(g.curveNodes.size())-(g.curveClosed?0:1);
}
inline Cubic segment(const GeometrySettings &g,int index){
    const auto &nodes=g.curveNodes;
    const auto &a=nodes[index%nodes.size()],&b=nodes[(index+1)%nodes.size()];
    return {a.anchor,a.outgoing,b.incoming,b.anchor};
}
struct Edge { QLineF line; double start,end; };
inline void subdivide(QVector<Edge> &edges,Cubic c,double start,double end,int depth=0){
    const QLineF chord(c.a,c.d);
    if(depth==10||(QLineF(chord.pointAt(1./3),c.b).length()<.04&&QLineF(chord.pointAt(2./3),c.c).length()<.04)){
        if(!chord.isNull())edges.append(Edge{chord,start,end});
        return;
    }
    const auto halves=c.split(.5);
    const double mid=(start+end)*.5;
    subdivide(edges,halves.first,start,mid,depth+1);
    subdivide(edges,halves.second,mid,end,depth+1);
}
inline QVector<Edge> flatten(const GeometrySettings &g){
    QVector<Edge> edges;
    for(int i=0;i<segments(g);++i)subdivide(edges,segment(g,i),i,i+1);
    return edges;
}
inline double fraction(QLineF line,QPointF p){
    const auto v=line.p2()-line.p1();
    return std::clamp(QPointF::dotProduct(v,p-line.p1())/std::max(1e-20,QPointF::dotProduct(v,v)),0.,1.);
}
inline GeometrySettings span(const GeometrySettings &g,double begin,double end,int cap){
    GeometrySettings out=g;out.curveNodes.clear();out.curveClosed=false;
    out.startCap=begin>1e-7||g.curveClosed?cap:g.startCap;
    out.endCap=end<segments(g)-1e-7||g.curveClosed?cap:g.endCap;
    for(int i=int(std::floor(begin));i<end-1e-8;++i){
        const double a=std::max(0.,begin-i),b=std::min(1.,end-i);
        const auto piece=segment(g,i).split(b).first.split(a/b).second;
        if(QLineF(piece.a,piece.d).length()<.01)continue;
        if(out.curveNodes.isEmpty())out.curveNodes.append(CurveNode{piece.a,piece.a,piece.b});
        else out.curveNodes.last().outgoing=piece.b;
        out.curveNodes.append(CurveNode{piece.d,piece.c,piece.d});
    }
    return out;
}
// Only the clicked section is removed. With no crossing, preserve the path.
inline QVector<GeometrySettings> cut(const GeometrySettings &g,const QVector<GeometrySettings> &others,
                                    QPointF click,double tolerance,int cap){
    const auto edges=flatten(g);
    double hit=-1;
    for(auto e:edges){
        const double t=fraction(e.line,click);
        const double d=QLineF(click,e.line.pointAt(t)).length();
        if(d<tolerance){hit=e.start+t*(e.end-e.start);tolerance=d;}
    }
    if(hit<0)return {};
    QVector<double> cuts;
    const QRectF bounds=Document::geometryPath(g).controlPointRect().adjusted(-.1,-.1,.1,.1);
    for(const auto &other:others){
        if(!bounds.intersects(Document::geometryPath(other).controlPointRect().adjusted(-.1,-.1,.1,.1)))continue;
        const auto lines=flatten(other);
        for(const auto &e:edges){
            const auto box=QRectF(e.line.p1(),e.line.p2()).normalized().adjusted(-.001,-.001,.001,.001);
            for(const auto &line:lines){
                if(!box.intersects(QRectF(line.line.p1(),line.line.p2()).normalized().adjusted(-.001,-.001,.001,.001)))continue;
                QPointF p;
                if(e.line.intersects(line.line,&p)!=QLineF::BoundedIntersection)continue;
                const double t=e.start+fraction(e.line,p)*(e.end-e.start);
                if(g.curveClosed|| (t>1e-6&&t<segments(g)-1e-6))cuts<<t;
            }
        }
    }
    std::sort(cuts.begin(),cuts.end());
    cuts.erase(std::unique(cuts.begin(),cuts.end(),[](double a,double b){return b-a<1e-6;}),cuts.end());
    const double n=segments(g);
    if(g.curveClosed&&cuts.size()>1&&cuts.first()+n-cuts.last()<1e-6)cuts.removeLast();
    if(cuts.size()<(g.curveClosed?2:1))return {};
    auto upper=std::upper_bound(cuts.cbegin(),cuts.cend(),hit);
    const double before=upper==cuts.cbegin()?0.:*(upper-1);
    const double after=upper==cuts.cend()?n:*upper;
    QVector<GeometrySettings> result;
    auto keep=[&](double from,double to){
        if(to-from<1e-6)return;
        const auto part=span(g,from,to,cap);
        if(!Document::geometryPath(part).isEmpty())result.append(part);
    };
    if(!g.curveClosed){keep(0,before);keep(after,n);}
    else if(upper==cuts.cbegin()||upper==cuts.cend())keep(cuts.first(),cuts.last());
    else keep(after,n+before);
    return result;
}
// Cut ends override the ordinary nib. Clip the flat-ended outline against
// a narrowing wedge over the final two stroke widths.
inline QPainterPath outline(const GeometrySettings &g){
    const auto path=Document::geometryPath(g);
    const double r=g.strokeWidth/2;
    QPainterPathStroker stroker;
    stroker.setWidth(g.strokeWidth);stroker.setCapStyle(Qt::FlatCap);
    stroker.setJoinStyle(g.flatNib?Qt::MiterJoin:Qt::RoundJoin);
    auto area=stroker.createStroke(path);
    const double length=path.length();
    if(g.curveClosed||length<=0)return area;
    auto end=[&](bool start,int style){
        const QPointF p=start?path.pointAtPercent(0):path.pointAtPercent(1);
        if(style==1||(style<0&&!g.flatNib)){
            QPainterPath disk;disk.addEllipse(p,r,r);area=area.united(disk);
        }else if(style==0){
            const double h=std::min(length*.45,4*r);
            auto v=path.pointAtPercent(path.percentAtLength(start?h:length-h))-p;
            const double norm=std::hypot(v.x(),v.y());
            if(norm<1e-6)return;
            v/=norm;
            const QPointF side(-v.y(),v.x());
            for(double sign:{-1.,1.}){
                const auto s=sign*r*side;
                QPainterPath trim;trim.moveTo(p);trim.lineTo(p+2*s);trim.lineTo(p+v*h+2*s);
                trim.lineTo(p+v*h+s);trim.closeSubpath();area=area.subtracted(trim);
            }
        }
    };
    end(true,g.startCap);end(false,g.endCap);
    return area;
}
}
