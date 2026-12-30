// SPDX-License-Identifier: GPL-3.0-only
#include <rebuild/RasterResolution.h>
#include <rebuild/CatalogFilter.h>
#include "FilterQr.h"
#include <QPainter>
#include <array>
#include <cmath>
#include <algorithm>
#include <vector>

namespace rebuild::effects {
namespace {
using K=Kind;
constexpr double pi=3.141592653589793;
double unit(double x){return std::clamp(x,0.,1.);}
double frac(double x){return x-std::floor(x);}
int byte(double x){return int(std::clamp(x,0.,255.)+.5);}
double smooth(double x){x=unit(x);return x*x*(3-2*x);}
double noise(int x,int y,int seed=0){
    uint32_t v=uint32_t(x)*0x8da6b343u+uint32_t(y)*0xd8163841u+uint32_t(seed)*0xcb1ab31fu;
    v^=v>>16;v*=0x7feb352du;v^=v>>15;v*=0x846ca68bu;v^=v>>16;
    return v/4294967296.;
}
double cloud(double x,double y){
    const int i=int(std::floor(x)),j=int(std::floor(y));
    const double a=smooth(frac(x)),b=smooth(frac(y));
    return (1-b)*((1-a)*noise(i,j)+a*noise(i+1,j))+b*((1-a)*noise(i,j+1)+a*noise(i+1,j+1));
}
struct Pixel {
    double r=0,g=0,b=0,a=1;
    Pixel()=default;
    Pixel(double r,double g,double b,double a=1):r(r),g(g),b(b),a(a){}
    explicit Pixel(QRgb c):r(qRed(c)),g(qGreen(c)),b(qBlue(c)),a(qAlpha(c)/255.){}
    double light()const{return .299*r+.587*g+.114*b;}
    Pixel alpha(double v)const{return {r,g,b,unit(v)};}
    Pixel shift(double v)const{return {r+v,g+v,b+v,a};}
    QRgb rgba()const{return qRgba(byte(r),byte(g),byte(b),byte(255*a));}
};
Pixel gray(double v,double a=1){return {v,v,v,a};}
Pixel mix(Pixel a,Pixel b,double t){
    t=unit(t);
    return {a.r+(b.r-a.r)*t,a.g+(b.g-a.g)*t,a.b+(b.b-a.b)*t,a.a+(b.a-a.a)*t};
}
Pixel over(Pixel front,Pixel back){
    const double alpha=front.a+back.a*(1-front.a);
    return alpha>0?mix(back,front,front.a/alpha).alpha(alpha):gray(0,0);
}
double difference(Pixel a,Pixel b){
    return std::sqrt((a.r-b.r)*(a.r-b.r)+(a.g-b.g)*(a.g-b.g)+(a.b-b.b)*(a.b-b.b))/441.673;
}
struct Sum {
    double r=0,g=0,b=0,a=0;
    void add(Pixel p,double w=1){
        w*=p.a;r+=p.r*w;g+=p.g*w;b+=p.b*w;a+=w;
    }
    Pixel average(double n)const{return a>1e-7?Pixel(r/a,g/a,b/a,unit(a/n)):gray(0,0);}
};
struct View {
    const QImage &im;
    Pixel at(int x,int y)const{
        const auto line=reinterpret_cast<const QRgb*>(im.constScanLine(std::clamp(y,0,im.height()-1)));
        return Pixel(line[std::clamp(x,0,im.width()-1)]);
    }
    Pixel sample(double x,double y)const{
        int i=int(std::floor(x)),j=int(std::floor(y));
        x-=i;y-=j;Sum sum;
        sum.add(at(i,j),(1-x)*(1-y));sum.add(at(i+1,j),x*(1-y));
        sum.add(at(i,j+1),(1-x)*y);sum.add(at(i+1,j+1),x*y);
        return sum.average(1);
    }
};
// Separable sliding sums, accumulating premultiplied channels to avoid dark fringes.
QImage soften(const QImage &input,int radius){
    if(radius<=0)return input;
    QImage src=input;
    for(int axis=0;axis<2;++axis){
        QImage dst(input.size(),QImage::Format_ARGB32);
        if(dst.isNull())return {};
        View v{src};
        int n=axis?src.height():src.width(),m=axis?src.width():src.height();
        for(int i=0;i<m;++i){
            auto at=[&](int j){return axis?v.at(i,j):v.at(j,i);};
            Sum sum;
            for(int j=-radius;j<=radius;j++)sum.add(at(j));
            for(int j=0;j<n;j++){
                dst.setPixel(axis?i:j,axis?j:i,sum.average(radius*2+1).rgba());
                sum.add(at(j-radius),-1);sum.add(at(j+radius+1));
            }
        }
        src=std::move(dst);
    }
    return src;
}
struct Settings {
    const QVariantMap &map;
    int get(const char *key,int initial,int lo=0,int hi=100)const{
        return std::clamp(map.value(QString::fromLatin1(key),initial).toInt(),lo,hi);
    }
    Pixel color(const char *key,Qt::GlobalColor fallback)const{
        auto c=map.value(QString::fromLatin1(key)).value<QColor>();
        return Pixel((c.isValid()?c:QColor(fallback)).rgba());
    }
};
std::array<double,256> toneCurve(const QVariantList &points){
    std::array<double,256> table{};
    std::vector<QPointF> curve;
    for(const auto &item:points){
        const auto xy=item.toList();if(xy.size()!=2)continue;
        QPointF p(unit(xy[0].toDouble()),unit(xy[1].toDouble()));
        if(curve.empty()||curve.back().x()<p.x())curve.push_back(p);
    }
    if(curve.size()<2)curve={{0,0},{1,1}};
    size_t i=0;
    for(int k=0;k<256;++k){
        double x=k/255.;
        while(i+2<curve.size()&&curve[i+1].x()<x)++i;
        auto a=curve[i],b=curve[i+1];
        table[k]=255*(a.y()+(b.y()-a.y())*unit((x-a.x())/(b.x()-a.x())));
    }
    return table;
}
QString checkLayout(K kind,const Settings &s,QSize size,Qr &qr){
    if(kind==K::QrCode){
        const auto text=s.map.value("text").toString().toUtf8();
        if(!qr.encode(text.toStdString(),s.get("correction",0,0,2)))
            return "Digite um conteúdo curto para o QR ou reduza a correção.";
        if(std::min(size.width(),size.height())<qr.size+8)
            return "A camada é pequena para o código QR.";
    }else if(kind==K::Table){
        const int margin=s.get("margin",10,0,500),gap=s.get("gap",10,0,500);
        if(size.width()<=2*margin+gap*(s.get("cols",2,1,50)-1)||
           size.height()<=2*margin+gap*(s.get("rows",2,1,50)-1))
            return "Reduza as margens ou o espaçamento da tabela.";
    }
    return {};
}
QImage pattern(const QImage &source,K kind,const Settings &s,QString *error,QSize layoutSize={}){
    if(layoutSize.isEmpty())layoutSize=source.size();
    Qr qr;
    const auto reason=checkLayout(kind,s,layoutSize,qr);
    if(!reason.isEmpty()){
        if(error)*error=reason;
        return {};
    }
    QImage out=source.copy();if(out.isNull())return {};
    QPainter painter(&out);
    const int w=layoutSize.width(),h=layoutSize.height();
    painter.scale(double(out.width())/w,double(out.height())/h);
    const auto first=s.color("color0",Qt::black),second=s.color("color1",Qt::white);
    if(kind==K::QrCode){
        const int step=std::min(s.get("size",20,1,200),std::min(w,h)/(qr.size+8));
        const int side=step*(qr.size+8),x0=(w-side)/2,y0=(h-side)/2;
        painter.fillRect(x0,y0,side,side,QColor::fromRgba(second.rgba()));
        for(int y=0;y<qr.size;y++)for(int x=0;x<qr.size;x++)if(qr.cells[y*qr.size+x])
            painter.fillRect(x0+(x+4)*step,y0+(y+4)*step,step,step,QColor::fromRgba(first.rgba()));
    }else if(kind==K::Table){
        int cols=s.get("cols",2,1,50),rows=s.get("rows",2,1,50);
        int margin=s.get("margin",10,0,500),gap=s.get("gap",10,0,500),line=s.get("line",3);
        double cw=(w-2.*margin-gap*(cols-1))/cols,ch=(h-2.*margin-gap*(rows-1))/rows;
        painter.setPen(QPen(Qt::black,line));
        if(line)for(int j=0;j<rows;j++)for(int i=0;i<cols;i++)
            painter.drawRect(QRectF(margin+i*(cw+gap),margin+j*(ch+gap),cw,ch));
    }else{
        painter.setRenderHint(QPainter::Antialiasing);
        const double angle=s.get("angle",0,-180,180)*pi/180;
        const int density=s.get("density",50),size=s.get("size",20,1,200);
        const int threshold=s.get("threshold",128,0,255);
        const double opacity=s.get("alpha",100)/100.,speed=s.get("speed",35,1,100)/100.;
        View v{source};
        const int count=int(std::min(250000.,double(w)*h*density/(kind==K::Rain?90000.:12000.)));
        for(int i=0;i<count;i++){
            double x=w*noise(i,1),y=h*noise(i,2),r=noise(i,3);
            if(kind==K::Rain){
                const double length=(3+speed*55)*(.35+r);
                painter.setPen(QPen(QColor(195,220,255,byte(opacity*(50+145*r))),.5+r));
                painter.drawLine(QPointF(x,y),QPointF(x+length*std::sin(angle),y+length*std::cos(angle)));
            }else{
                const Pixel p=v.at(int(x),int(y));
                if(p.light()*p.a<threshold)continue;
                for(int j=0;j<4;j++){
                    double a=angle+j*pi/2,len=size*(.2+.8*r);
                    QPointF from(x,y),to(x+std::cos(a)*len,y+std::sin(a)*len);
                    QLinearGradient fade(from,to);fade.setColorAt(0,Qt::white);fade.setColorAt(1,QColor(255,255,255,0));
                    painter.setPen(QPen(QBrush(fade),1.5));painter.drawLine(from,to);
                }
            }
        }
    }
    painter.end();return out;
}
// Flood only the background reachable from a border. Interior islands are kept.
QImage cutout(const QImage &source,double strength,double softness){
    if(!strength)return source;
    int w=source.width(),h=source.height();
    View v{source};QImage result=source.copy();if(result.isNull())return {};
    std::vector<unsigned char> seen(w*h);
    std::vector<int> queue;
    Pixel corners[]={v.at(0,0),v.at(w-1,0),v.at(0,h-1),v.at(w-1,h-1)};
    auto visit=[&](int i){
        if(seen[i])return;
        seen[i]=1;const int x=i%w,y=i/w;
        Pixel p=v.at(x,y);
        double d=1;
        for(auto c:corners)if(c.a>.05)d=std::min(d,difference(p,c));
        double keep=smooth((d-.5*strength)/(.001+.22*softness));
        if(p.a>.05&&keep>=1)return;
        result.setPixel(x,y,p.alpha(p.a*keep).rgba());
        if(keep<.99||p.a<=.05)queue.push_back(i);
    };
    for(int x=0;x<w;x++){visit(x);visit((h-1)*w+x);}
    for(int y=0;y<h;y++){visit(y*w);visit(y*w+w-1);}
    for(size_t k=0;k<queue.size();++k){
        int i=queue[k];if(i%w)visit(i-1);if(i%w<w-1)visit(i+1);
        if(i>=w)visit(i-w);if(i<w*(h-1))visit(i+w);
    }
    return result;
}
} // namespace

// Two-pass chamfer distances for outlines on transparent layers.
static std::vector<float> distances(const QImage &image){
    const int w=image.width(),h=image.height();
    std::vector<float> field(w*h,1e6f);
    for(int y=0;y<h;y++)for(int x=0;x<w;x++){
        int i=y*w+x;
        if(qAlpha(image.pixel(x,y))>0)field[i]=0;
        if(x)field[i]=std::min(field[i],field[i-1]+1);
        if(y){
            field[i]=std::min(field[i],field[i-w]+1);
            if(x)field[i]=std::min(field[i],field[i-w-1]+1.4142f);
            if(x+1<w)field[i]=std::min(field[i],field[i-w+1]+1.4142f);
        }
    }
    for(int y=h-1;y>=0;y--)for(int x=w-1;x>=0;x--){
        int i=y*w+x;
        if(x+1<w)field[i]=std::min(field[i],field[i+1]+1);
        if(y+1<h){
            field[i]=std::min(field[i],field[i+w]+1);
            if(x)field[i]=std::min(field[i],field[i+w-1]+1.4142f);
            if(x+1<w)field[i]=std::min(field[i],field[i+w+1]+1.4142f);
        }
    }
    return field;
}
static QImage renderProjection(const QImage &source,Kind kind,const QVariantMap &settings,QString *error){
    if(error)error->clear();
    const Settings s{settings};
    const auto src=source.convertToFormat(QImage::Format_ARGB32);
    if(src.isNull())return {};
    if(kind==K::QrCode||kind==K::Rain||kind==K::Table||kind==K::Stars)return pattern(src,kind,s,error);
    const double strength=s.get("strength",50)/100.,soft=s.get("softness",50)/100.;
    if(kind==K::Background)return cutout(src,strength,soft);
    const double density=s.get("density",50)/100.,alpha=s.get("alpha",kind==K::Shadow?75:100)/100.;
    const int w=src.width(),h=src.height(),size=s.get("size",20,1,200);
    const double angle=s.get("angle",kind==K::Shadow?45:0,-180,180)*pi/180;
    const double co=std::cos(angle),si=std::sin(angle);
    const double cx=(w-1)*s.get("centerX",50)/100.,cy=(h-1)*s.get("centerY",50)/100.;
    const double diagonal=std::hypot(w,h),scale=s.get("scale",100,1,200)/100.;
    const int width=s.get("width",3,1,100),outer=s.get("outerWidth",5,1,100);
    const int radius=s.get("radius",8,kind==K::Shadow?0:1,200);
    const int distance=s.get("distance",kind==K::Shadow?8:12,0,300);
    const int frequency=s.get("frequency",10,1,100),levels=s.get("levels",5,2,32);
    const int threshold=s.get("threshold",128,0,255),channel=s.get("channel",0,0,3);
    const int shape=s.get("shape",0,0,2),range=s.get("range",0,0,2);
    const bool reverse=s.get("direction",0,0,1),mono=s.get("type",0,0,1);
    const bool lightFirst=kind==K::Clouds||kind==K::Rays||kind==K::InnerGlow||kind==K::OuterGlow||
        (kind>=K::InnerBevel&&kind<=K::ComicRelief);
    const auto first=s.color(kind==K::Shadow?"color":"color0",lightFirst?Qt::white:Qt::black);
    const auto second=s.color("color1",lightFirst?Qt::black:Qt::white);
    const double brightness=2.55*s.get("brightness",0,-100,100);
    const double contrast=std::pow(2.,s.get("contrast",0,-100,100)/50.);
    const int hue=s.get("hue",0,-180,180),sat=s.get("sat",0,-100,100),light=s.get("light",0,-100,100);
    const double red=s.get("red",0,-100,100),green=s.get("green",0,-100,100),blue=s.get("blue",0,-100,100);
    const int black=s.get("black",0,0,254),white=s.get("white",255,1,255);
    const int lo=s.get("outBlack",0,0,255),hi=s.get("outWhite",255,0,255);
    const double gamma=100./s.get("gamma",100,10,300),tolerance=s.get("tolerance",50)/100.;
    const auto curve=toneCurve(settings.value("points").toList());
    auto quantize=[&](double t){return std::round(t*(levels-1)/255)*255/(levels-1);};
    auto level=[&](double t){return lo+(hi-lo)*std::pow(unit((t-black)/std::max(1,white-black)),gamma);};
    int blur=0;
    switch(kind){
    case K::LargeSharpen:case K::Shadow:case K::Satin:case K::Drop:case K::Frame:
    case K::InnerGlow:case K::OuterGlow:case K::Bloom:blur=radius;break;
    case K::Watercolor:blur=std::max(1,qRound(scale*(1+soft*10)));break;
    case K::Anime:case K::Comic:case K::Wet:blur=width;break;
    case K::Translucent:blur=qRound(soft*20);break;
    case K::Chrome:blur=2;break;
    default:break;
    }
    auto softened=soften(src,blur);
    if(softened.isNull())return {};
    if(kind==K::Bloom){
        auto bright=src.copy();if(bright.isNull())return {};
        for(int y=0;y<h;y++)for(int x=0;x<w;x++){
            const Pixel c(src.pixel(x,y));
            const double t=unit((c.light()-threshold+1)/std::max(1,255-threshold))*c.a;
            bright.setPixel(x,y,qRgb(byte(c.r*t),byte(c.g*t),byte(c.b*t)));
        }
        softened=soften(bright,blur);
        if(softened.isNull())return {};
    }
    View v{src},low{softened};
    std::vector<float> field;
    if(kind==K::Outline||kind==K::DoubleOutline)field=distances(src);
    std::vector<double> row(w+2),next(w+2);
    auto pixel=[&](int x,int y)->Pixel{
        const auto p=v.at(x,y);
        const double l=p.light(),a=p.a;
        const double dx=x-cx,dy=y-cy;
        auto tint=[&](Pixel color,double f){return mix(p,color.alpha(a),f);};
        auto edge=[&]{
            auto luminance=[&](int i,int j){auto c=v.at(i,j);return c.light()*c.a+255*(1-c.a);};
            return std::hypot(luminance(x+width,y)-luminance(x-width,y),
                              luminance(x,y+width)-luminance(x,y-width));
        };
        switch(kind){
        case K::Brightness:
            return Pixel(128+contrast*(p.r-128),128+contrast*(p.g-128),128+contrast*(p.b-128),a).shift(brightness);
        case K::Curves:case K::InvertChannel:{
            auto map=[&](int i,double c){return channel&&i!=channel?c:kind==K::Curves?curve[byte(c)]:255-c;};
            return {map(1,p.r),map(2,p.g),map(3,p.b),a};
        }
        case K::Hsl:{
            const auto c=QColor::fromRgba(p.rgba());
            auto change=[](int t,int q){return byte(t+(q>0?255-t:t)*q*.01);};
            return Pixel(QColor::fromHsl((std::max(0,c.hslHue())+hue+360)%360,
                change(c.hslSaturation(),sat),change(c.lightness(),light),c.alpha()).rgba());
        }
        case K::Balance:{
            double f=2.55*unit(1-std::abs(l/127.5-range));
            return {p.r+f*red,p.g+f*green,p.b+f*blue,a};
        }
        case K::Extract:{
            double ink=unit((threshold-l)/std::max(1,threshold)+edge()/255.);
            return gray(0,a*unit(ink*2*strength));
        }
        case K::Edges:case K::Handwriting:{
            double t=kind==K::Edges?edge():std::max(255-l,edge()*.65);
            double ink=smooth(.5+(t-threshold)/(1+soft*192));
            return kind==K::Edges?gray(255*ink,a):gray(0,a*ink);
        }
        case K::Recolor:return tint(first,alpha);
        case K::Mono:return tint(mix(first,gray(255),l/255.),strength);
        case K::GradientMap:return tint(mix(first,second,l/255.),strength);
        case K::Dither:{
            double c=l+row[x+1],out=c>=threshold?255:0,e=(c-out)*a/16;
            row[x+2]+=7*e;next[x]+=3*e;next[x+1]+=5*e;next[x+2]+=e;
            return gray(out,a);
        }
        case K::Levels:return {level(p.r),level(p.g),level(p.b),a};
        case K::Replace:return tint(second,difference(p,first)<=tolerance?strength:0.);
        case K::Motion:case K::Zoom:case K::Spin:case K::Lens:{
            const double length=std::max(.001,std::hypot(dx,dy));
            const double reach=kind==K::Motion?distance:kind==K::Spin?std::abs(angle)*length:radius;
            const int n=std::clamp(int(reach)+2,3,32);
            Sum sum;double weight=0;
            for(int i=0;i<n;i++){
                const double t=i/double(n-1)-.5;
                double u=x,b=y,k=1;
                if(kind==K::Motion){u+=co*t*distance;b+=si*t*distance;}
                if(kind==K::Zoom){u+=dx/length*t*radius;b+=dy/length*t*radius;}
                if(kind==K::Spin){
                    double cs=std::cos(angle*t),sn=std::sin(angle*t);
                    u=cx+cs*dx-sn*dy;b=cy+sn*dx+cs*dy;
                }
                if(kind==K::Lens){
                    double theta=i*2.39996323,r=radius*std::sqrt((i+.5)/n);
                    if(shape){
                        int sides=shape==1?6:8;
                        r*=std::cos(pi/sides)/std::cos((frac(theta*sides/(2*pi))-.5)*2*pi/sides);
                    }
                    u+=r*std::cos(theta);b+=r*std::sin(theta);k=1-soft*(i+.5)/n;
                }
                sum.add(v.sample(u,b),k);weight+=k;
            }
            return sum.average(weight);
        }
        case K::LargeSharpen:{
            auto q=low.at(x,y);
            return {p.r+(p.r-q.r)*strength,p.g+(p.g-q.g)*strength,p.b+(p.b-q.b)*strength,a};
        }
        case K::Frost:return v.sample(x+(noise(x,y)-.5)*size*strength,y+(noise(x,y,1)-.5)*size*strength);
        case K::Outline:case K::DoubleOutline:{
            double d=field[y*w+x];
            Pixel line=kind==K::DoubleOutline&&d>width?second:first;
            return over(p,line.alpha(alpha*unit(1+width+(kind==K::DoubleOutline?outer:0)-d)));
        }
        case K::Wet:{
            auto q=low.at(x,y);
            return tint(p.shift(-140),strength*alpha*unit(1-q.a+std::abs(l-q.light())/72));
        }
        case K::InnerGlow:return tint(first,(1-low.at(x,y).a)*alpha*strength*2);
        case K::OuterGlow:return over(p,first.alpha(low.at(x,y).a*strength*alpha*2));
        case K::InnerBevel:case K::OuterBevel:case K::Relief:case K::HighRelief:case K::ComicRelief:{
            auto left=v.sample(x-width*co,y-width*si),right=v.sample(x+width*co,y+width*si);
            double g=right.a-left.a;
            if(kind>=K::Relief)g+=(right.light()*right.a-left.light()*left.a)/255;
            Pixel color=g>0?first:second;
            if(kind==K::OuterBevel)return over(p,color.alpha(std::abs(g)*strength));
            if(kind==K::ComicRelief)return tint(color,strength*(std::abs(g)>.13));
            if(kind==K::Relief)return tint(mix(second,first,.5+.5*g),strength);
            return tint(color,std::abs(g)*strength*(kind==K::HighRelief?3:1));
        }
        case K::Drop:case K::Satin:case K::Shadow:{
            int u=qRound(co*distance),b=qRound(si*distance);
            auto mask=[&](int i,int j){return i>=0&&j>=0&&i<w&&j<h?low.at(i,j).a:0.;};
            double m=mask(x-u,y-b);
            if(kind==K::Satin)return tint(first,alpha*std::abs(m-mask(x+u,y+b)));
            if(kind==K::Drop)return over(tint(gray(255),alpha*(1-m)*.8),gray(40,alpha*m*.6));
            return over(p,first.alpha(m*alpha));
        }
        case K::Extrude:{
            double m=0;
            for(int i=1;i<=distance&&m<1.;i++){
                int u=qRound(x-i*co),b=qRound(y-i*si);
                if(u<0||u>=w||b<0||b>=h)break;
                m=std::max(m,v.at(u,b).a);
            }
            return over(p,first.alpha(alpha*m));
        }
        case K::Rays:case K::SpeedRadial:case K::SpeedLines:{
            if(density<=0)return p;
            double d=std::hypot(dx,dy),theta=frac((std::atan2(dy,dx)-angle)/(2*pi));
            double band=kind==K::SpeedLines?(x*si-y*co)*density/width:theta*std::round(220*density);
            double seed=noise(int(std::floor(band)),7);
            double delta=std::abs(frac(band)-.5);
            if(kind==K::Rays)return over(first.alpha(strength*seed*(1-2*delta)*unit(1-d/diagonal)),p);
            double f=kind==K::SpeedLines?unit((x*co+y*si)/diagonal+.5):unit(d/diagonal*2);
            double t=kind==K::SpeedLines?density*.4:width*(1+220*density)/(4*pi*std::max(1.,d));
            return over(first.alpha(smooth((f-seed*.65)*7)*unit((t-delta)*10)),p);
        }
        case K::Linear:case K::Circle:case K::Radial:{
            double t=kind==K::Linear?.5+(dx*co+dy*si)/std::max(1.,std::abs(w*co)+std::abs(h*si)):
                     kind==K::Circle?2*std::hypot(dx,dy)/(scale*std::max(w,h)):
                     frac((std::atan2(dy,dx)/(2*pi)+.5)/scale);
            return over(mix(first,second,t).alpha(alpha),p);
        }
        case K::Clouds:{
            double u=x/(scale*70),b=y/(scale*70),t=0;
            for(double k=.5;k>.015;k*=.5){t+=k*cloud(u,b);u*=2;b*=2;}
            return over(mix(first,second,.5+2*(t-density)).alpha(alpha),p);
        }
        case K::Watercolor:{
            auto q=low.sample(x+(noise(x,y)-.5)*scale*3,y+(noise(x,y,4)-.5)*scale*3);
            double bleed=unit(1-difference(p,q)*(5-4*soft));
            auto wash=mix(p,q,bleed).shift(12*(cloud(x/scale/9,y/scale/9)-.5)+5*(noise(x,y)-.5));
            return mix(p,wash,strength);
        }
        case K::Anime:case K::Comic:{
            auto q=low.at(x,y);
            double ink=smooth(edge()/140);
            Pixel flat{quantize(q.r),quantize(q.g),quantize(q.b)};
            if(kind==K::Comic){
                double v1=quantize(q.light())/255;
                double dot=std::hypot(frac((x+y)/8.)-.5,frac((x-y)/8.)-.5);
                flat=gray(dot<.56*std::sqrt(1-v1)?0:255);
            }
            return tint(mix(flat,gray(0),ink*(kind==K::Anime?.65:1.)),strength);
        }
        case K::Aberration:case K::Glitch:{
            double u=distance*co,b=distance*si;
            if(kind==K::Glitch){
                int band=y*frequency/h;
                u=(noise(band,13)*2-1)*distance*strength;b=0;
                return tint({v.sample(x+u,y).r,v.sample(x+u*.8,y).g,v.sample(x-u*.5,y).b},strength);
            }
            return {v.sample(x+u,y+b).r,p.g,v.sample(x-u,y-b).b,a};
        }
        case K::Noise:{
            if(noise(x,y,5)>=density)return p;
            auto change=[&](int seed){return 255*strength*(noise(x,y,mono?1:seed)-.5);};
            return {p.r+change(1),p.g+change(2),p.b+change(3),a};
        }
        case K::Retro:{
            auto q=v.at(x/size*size+size/2,y/size*size+size/2);
            return {quantize(q.r),quantize(q.g),quantize(q.b),q.a};
        }
        case K::Chrome:{
            double d=low.sample(x+2*co,y+2*si).light()-low.sample(x-2*co,y-2*si).light();
            double t=127+120*std::sin((l+d)*.052);
            return tint({t*.92,t,t*1.08+10},strength);
        }
        case K::Bloom:{
            auto q=low.at(x,y);
            return tint({p.r+q.r,p.g+q.g,p.b+q.b},strength);
        }
        case K::Translucent:{
            const auto q=low.at(x,y);
            return mix(p,q,soft).alpha(alpha*((1-soft)*a+soft*q.a));
        }
        case K::Stained:case K::Crystal:case K::Hex:case K::Square:case K::Triangle:
        case K::Dots:case K::HexDots:case K::SquareDots:{
            const double u=(dx*co+dy*si)/size,b=(dy*co-dx*si)/size;
            double tx=std::floor(u)+.5,ty=std::floor(b)+.5;
            double best=1e9,other=1e9;
            if(kind==K::Triangle){
                double f=frac(u)+frac(b)<1?1./3:2./3;
                tx=std::floor(u)+f;ty=std::floor(b)+f;
            }else if(kind!=K::Square&&kind!=K::SquareDots){
                bool hex=kind==K::Hex||kind==K::HexDots;
                double pitch=hex?std::sqrt(.75):1.;
                int iy=int(std::floor(b/pitch)),ix=int(std::floor(u));
                for(int j=iy-1;j<=iy+1;j++)for(int i=ix-1;i<=ix+1;i++){
                    double sx=i+(hex?.5*(j&1):.1+.8*noise(i,j)),sy=pitch*(j+(hex?0:.1+.8*noise(i,j,1)));
                    double d=(sx-u)*(sx-u)+(sy-b)*(sy-b);
                    if(d<best){other=best;best=d;tx=sx;ty=sy;}else other=std::min(other,d);
                }
            }
            auto q=v.sample(cx+size*(tx*co-ty*si),cy+size*(tx*si+ty*co));
            if(kind==K::Stained&&(std::sqrt(other)-std::sqrt(best))*size<width)return first.alpha(q.a);
            if(kind==K::Dots||kind==K::HexDots||kind==K::SquareDots){
                double r=kind==K::Dots?.72*density:.72*std::sqrt((1-q.light()/255)*density);
                return q.alpha(q.a*unit(.5+size*(r-std::hypot(tx-u,ty-b))));
            }
            return q;
        }
        case K::Expand:case K::Fish:case K::Sphere:case K::Swirl:{
            double d=std::hypot(dx,dy)/radius;
            if(d>=1)return p;
            if(kind==K::Swirl){
                double t=-angle*(1-d)*(1-d);
                return v.sample(cx+dx*std::cos(t)-dy*std::sin(t),cy+dx*std::sin(t)+dy*std::cos(t));
            }
            double factor=kind==K::Expand?1-strength*(1-d):
                kind==K::Fish?1/(1+strength*3*(1-d*d)):
                1-strength*(1-(d>.0001?std::asin(d)/d:1.)*2/pi);
            return v.sample(cx+dx*factor,cy+dy*factor);
        }
        case K::Waves:case K::Ripple:{
            double d=std::hypot(dx,dy);
            double phase=(kind==K::Waves?dy*co-dx*si:d)*frequency*2*pi/diagonal;
            double t=strength*diagonal*.04*std::sin(phase+(kind==K::Ripple?angle:0));
            if(kind==K::Ripple)return v.sample(x+dx*t/std::max(1.,d),y+dy*t/std::max(1.,d));
            return v.sample(x+t*co,y+t*si);
        }
        case K::Polar:{
            if(reverse){
                double t=2*pi*x/w+angle;
                return v.sample(cx+cx*y/h*std::cos(t),cy+cy*y/h*std::sin(t));
            }
            double u=dx/std::max(.5,cx),b=dy/std::max(.5,cy);
            return v.sample((w-1)*frac((std::atan2(b,u)-angle)/(2*pi)),(h-1)*std::hypot(u,b));
        }
        case K::Frame:{
            int d=std::min({x,y,w-1-x,h-1-y});
            return mix(p,low.at(x,y),smooth((width-d)/std::max(1.,soft*width)));
        }
        default:return p; // whole-image operations are handled above
        }
    };
    QImage result(src.size(),QImage::Format_ARGB32);
    if(result.isNull())return {};
    for(int y=0;y<h;y++){
        auto line=reinterpret_cast<QRgb*>(result.scanLine(y));
        for(int x=0;x<w;x++)line[x]=pixel(x,y).rgba();
        if(kind==K::Dither){row.swap(next);std::fill(next.begin(),next.end(),0.);}
    }
    return result;
}

QImage render(const QImage &source,Kind kind,const QVariantMap &settings,QString *error){
    if(source.isNull()||!RasterResolution::native(source.size()))return {};
    return renderProjection(source,kind,settings,error);
}

QString adjustmentError(Kind kind,const QVariantMap &settings,QSize documentSize){
    Qr qr;
    return checkLayout(kind,Settings{settings},documentSize,qr);
}

QImage renderAdjustment(const QImage &projection,Kind kind,QVariantMap settings,
                        int opacity,QSize documentSize){
    if(projection.isNull()||documentSize.isEmpty()||opacity<=0)return projection;
    if(projection.width()>16384||projection.height()>16384||
       qint64(projection.width())*projection.height()>64000000)return {};
    QImage filtered;
    if(kind==K::Table||kind==K::QrCode){
        QString error;
        filtered=pattern(projection,kind,Settings{settings},&error,documentSize);
        // A crop can make an existing layout too large. Keep its editable
        // settings and the rest of the stack visible until it fits again.
        if(!error.isEmpty())return projection;
    }else{
        const double scale=std::min({1.,double(projection.width())/documentSize.width(),
                                        double(projection.height())/documentSize.height()});
        if(scale<1.){
            auto resize=[&](const QString &key,int fallback){
                const int n=settings.value(key,fallback).toInt();
                if(n>0)settings[key]=std::max(1,qRound(n*scale));
            };
            resize("radius",8);resize("distance",kind==K::Shadow?8:12);
            resize("width",3);resize("outerWidth",5);resize("size",20);
        }
        filtered=renderProjection(projection,kind,settings,nullptr);
    }
    if(filtered.isNull())return {};
    filtered.convertTo(QImage::Format_ARGB32_Premultiplied);
    if(opacity>=100||filtered.isNull())return filtered;
    // Interpolate all four premultiplied channels. Source-over would keep
    // opaque input opaque for effects such as background removal.
    const auto base=projection.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if(base.isNull())return {};
    for(int y=0;y<base.height();++y){
        const auto *src=base.constScanLine(y);
        auto *dst=filtered.scanLine(y);
        for(int i=0;i<4*base.width();++i)
            dst[i]=(src[i]*(100-opacity)+dst[i]*opacity+50)/100;
    }
    return filtered;
}
} // namespace rebuild::effects
