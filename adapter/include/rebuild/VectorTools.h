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
// Split the actual cubic, including the last-to-first segment of a closed path.
// Return the new anchor index so the next drag can edit it immediately.
inline int insertVertex(GeometrySettings &g,int index,double t){
    auto &nodes=g.curveNodes;
    if(index<0||index>=segments(g)||nodes.size()>=128||!(t>0&&t<1))return -1;
    const auto c=segment(g,index);
    const auto halves=c.split(t);
    const QPointF p=halves.first.d;
    if(QLineF(c.a,p).length()<.01||QLineF(p,c.d).length()<.01)return -1;
    CurveNode middle{p,p,p};
    if(c.a!=c.b||c.c!=c.d){
        nodes[index].outgoing=halves.first.b;
        nodes[(index+1)%nodes.size()].incoming=halves.second.c;
        middle.incoming=halves.first.c;
        middle.outgoing=halves.second.b;
    }
    nodes.insert(index+1,middle);
    return index+1;
}
inline bool removeVertex(GeometrySettings &g,int k){
    auto &nodes=g.curveNodes;
    const int n=int(nodes.size());
    if(k<0||k>=n||n<=(g.curveClosed?3:2))return false;
    if(g.curveClosed||(k>0&&k+1<n)){
        auto &a=nodes[(k+n-1)%n],&b=nodes[k],&c=nodes[(k+1)%n];
        // Recover an exact split if the two halves still match. Otherwise
        // retain the user's handles on the two surviving neighbours.
        const double left=QLineF(b.incoming,b.anchor).length();
        const double right=QLineF(b.anchor,b.outgoing).length();
        if(left>1e-8&&right>1e-8){
            const double t=left/(left+right);
            const Cubic joined{a.anchor,a.anchor+(a.outgoing-a.anchor)/t,
                               c.anchor+(c.incoming-c.anchor)/(1-t),c.anchor};
            const auto halves=joined.split(t);
            if(QLineF(halves.first.d,b.anchor).length()<1e-6&&
               QLineF(halves.first.c,b.incoming).length()<1e-6&&
               QLineF(halves.second.b,b.outgoing).length()<1e-6){
                a.outgoing=joined.b;c.incoming=joined.c;
            }
        }
    }
    nodes.removeAt(k);
    return true;
}
enum class PathEdit { Simplify,Open,Close,Polyline,Smooth };
inline void editPath(GeometrySettings &g,PathEdit edit,double tolerance,double angle){
    auto &nodes=g.curveNodes;
    const int count=int(nodes.size());
    switch(edit){
    case PathEdit::Simplify:
        for(int k=g.curveClosed?count-1:count-2;k>0&&nodes.size()>(g.curveClosed?3:2);--k){
            const int next=(k+1)%nodes.size();
            const auto a=nodes[k-1].anchor,b=nodes[k].anchor,c=nodes[next].anchor;
            if(nodes[k].incoming!=b||nodes[k].outgoing!=b||nodes[k-1].outgoing!=a||nodes[next].incoming!=c)continue;
            const double turn=QLineF(a,b).angleTo(QLineF(b,c));
            const QLineF chord(a,c);
            if(std::min(turn,360-turn)<=angle&&QLineF(b,chord.pointAt(fraction(chord,b))).length()<=tolerance)
                nodes.removeAt(k);
        }
        break;
    case PathEdit::Open:g.curveClosed=false;break;
    case PathEdit::Close:if(count>=3)g.curveClosed=true;break;
    case PathEdit::Polyline:
        for(auto &n:nodes)n.incoming=n.outgoing=n.anchor;
        break;
    case PathEdit::Smooth:
        for(int k=0;k<count;++k){
            auto &n=nodes[k];
            const auto left=k?nodes[k-1].anchor:g.curveClosed?nodes.last().anchor:n.anchor;
            const auto right=k+1<count?nodes[k+1].anchor:g.curveClosed?nodes.first().anchor:n.anchor;
            n.incoming=n.anchor-(right-left)/6;n.outgoing=n.anchor+(right-left)/6;
        }
        break;
    }
}
// A visit at a vertex needs both neighbouring directions. The four rays
// alternate at a crossing, but not at a bounce, overlap or open endpoint.
inline bool crosses(const QVector<Edge> &edges,int i,int j,QPointF p,bool closed){
    std::pair<double,int> rays[4];
    int count=0;
    for(int k:{i,j}){
        QPointF a=edges[k].line.p1(),b=edges[k].line.p2();
        if(QLineF(a,p).length()<1e-7){
            if(!k&&!closed)return false;
            a=edges[k?k-1:edges.size()-1].line.p1();
        }
        if(QLineF(b,p).length()<1e-7){
            if(k+1==edges.size()&&!closed)return false;
            b=edges[(k+1)%edges.size()].line.p2();
        }
        for(auto v:{a-p,b-p})rays[count++]={std::atan2(v.y(),v.x()),k};
    }
    std::sort(rays,rays+4);
    for(int k=0;k<4;++k){
        const auto &next=rays[(k+1)%4];
        const double gap=next.first-rays[k].first+(k==3?2*std::acos(-1.):0.);
        if(next.second==rays[k].second||gap<1e-7)return false;
    }
    return true;
}
inline QVector<double> selfCrossings(const QVector<Edge> &edges,bool closed,const QRectF &bounds){
    struct Interval { double lo,hi,bottom,top; int index; };
    QVector<Interval> order;
    order.reserve(edges.size());
    for(int i=0;i<edges.size();++i){
        auto box=QRectF(edges[i].line.p1(),edges[i].line.p2()).normalized();
        if(bounds.height()>bounds.width())box=QRectF(box.y(),box.x(),box.height(),box.width());
        order.append(Interval{box.left(),box.right(),box.top(),box.bottom(),i});
    }
    std::sort(order.begin(),order.end(),[](const Interval &a,const Interval &b){return a.lo<b.lo;});
    QVector<double> cuts;
    for(int u=0;u<order.size();++u){
        const auto &a=order[u];
        for(int v=u+1;v<order.size()&&order[v].lo<=a.hi+1e-8;++v){
            const auto &b=order[v];
            if(a.top<b.bottom-1e-8||b.top<a.bottom-1e-8)continue;
            const int i=a.index,j=b.index,d=std::abs(i-j);
            if(d==1||(closed&&d==edges.size()-1))continue;
            QPointF p;
            if(edges[i].line.intersects(edges[j].line,&p)!=QLineF::BoundedIntersection||
               !crosses(edges,i,j,p,closed))continue;
            // Keep both visits even when they belong to the same cubic.
            for(int k:{i,j}){
                const auto &e=edges[k];
                cuts<<e.start+fraction(e.line,p)*(e.end-e.start);
            }
        }
    }
    return cuts;
}
inline GeometrySettings span(const GeometrySettings &g,double begin,double end,int cap){
    GeometrySettings out=g;out.curveNodes.clear();out.curveClosed=false;
    out.startCap=begin>1e-7||g.curveClosed?cap:g.startCap;
    out.endCap=end<segments(g)-1e-7||g.curveClosed?cap:g.endCap;
    auto append=[&](const Cubic &piece){
        if(out.curveNodes.isEmpty())out.curveNodes.append(CurveNode{piece.a,piece.a,piece.b});
        else out.curveNodes.last().outgoing=piece.b;
        out.curveNodes.append(CurveNode{piece.d,piece.c,piece.d});
    };
    for(int i=int(std::floor(begin));i<end-1e-8;++i){
        const double a=std::max(0.,begin-i),b=std::min(1.,end-i);
        const auto piece=segment(g,i).split(b).first.split(a/b).second;
        if(QLineF(piece.a,piece.d).length()>=.01)append(piece);
        else{
            // A retained loop can have coincident ends. Give it a middle anchor.
            const auto halves=piece.split(.5);
            if(QLineF(piece.a,halves.first.d).length()>=.01&&QLineF(piece.d,halves.first.d).length()>=.01){
                append(halves.first);append(halves.second);
            }
        }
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
    const QRectF bounds=Document::geometryPath(g).controlPointRect().adjusted(-.1,-.1,.1,.1);
    auto cuts=selfCrossings(edges,g.curveClosed,bounds);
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
    bool valid=true;
    auto keep=[&](double from,double to){
        if(to-from<1e-6)return;
        const auto part=span(g,from,to,cap);
        if(!Document::geometryPath(part).isEmpty())result.append(part);
        else valid=false;
    };
    if(!g.curveClosed){keep(0,before);keep(after,n);}
    else if(upper==cuts.cbegin()||upper==cuts.cend())keep(cuts.first(),cuts.last());
    else keep(after,n+before);
    if(!valid)return {};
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
