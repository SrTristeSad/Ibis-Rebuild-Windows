// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "NativeRaster.h"
#include <rebuild/BrushVariation.h>
#include <rebuild/StrokeProfile.h>
#include <rebuild/StrokeRuler.h>
#include <rebuild/StrokeSymmetry.h>
#include <rebuild/WaterBrush.h>
#include <rebuild/DoubleBrush.h>
#include <rebuild/ColorTip.h>
#include "layer_blend.hpp"
#include <QRandomGenerator>
#include <QVariantMap>
#include <QTabletEvent>
#include <cmath>
#include <QtMath>
#include <algorithm>

// One Alpha8 footprint for the entire gesture. Default maximum coverage avoids
// darkening at event boundaries. Selection and layer locks apply at commit.
class NativeDynamics {
    rebuild::StrokeRuler ruler;
    rebuild::StrokeSymmetry symmetry;
    QPointF rasterCenter,rulerScale;
    QPointF constrained(QPointF pixel)const{
        if(!ruler.curved())return pixel;
        const auto p=ruler.project({(pixel.x()-rasterCenter.x())/rulerScale.x(),(pixel.y()-rasterCenter.y())/rulerScale.y()});
        return rasterCenter+QPointF(p.x()*rulerScale.x(),p.y()*rulerScale.y());
    }
    QVector<qreal> transfer;
    QImage tip,mask,selection;
    QVector<rebuild::StrokeSample> samples;
    QVector<QPointF> livePath;
    int strength=0,fast=0;
    bool after=false,linear=false;
    double fadeStart=0,fadeEnd=0,pathLength=0,traveled=0;

    rebuild::StrokeProfile profile;
    rebuild::WaterBrush water;
    rebuild::DoubleBrush dual;
    rebuild::ColorTip colorTip;
    int brushBlend=paint::blend::Normal;
    QImage backdrop;
    QRgb solidColor=0;
    bool live()const{return !after&&(strength||fast);}
    bool deferred()const{return (after&&strength)||fadeStart||fadeEnd||profile.needsLength();}
    double taper(double distance)const{
        if(pathLength<=0)return 1.;
        const double t=std::clamp(distance/pathLength,0.,1.);
        double width=1;
        if(fadeStart>0)width=std::min(width,t/fadeStart);
        if(fadeEnd>0)width=std::min(width,(1-t)/fadeEnd);
        return linear?width:width*width*(3-2*width);
    }
    QPointF confirmedPoint()const{
        // One point of lookahead, at most eleven earlier neighbors.
        const int n=int(samples.size());
        const auto &a=samples[n-2],&b=samples[n-1];
        const double distance=QLineF(a.position,b.position).length()*screenScale;
        const double dt=std::max(1.,b.timeMs-a.timeMs);
        const int amount=strength+qRound((100-strength)*fast*.01*distance/(distance+dt));
        auto window=samples.mid(std::max(0,n-13));
        const auto filtered=rebuild::Document::stabilizeStroke(window,amount);
        return filtered[filtered.size()-2].position;
    }
    QPointF last,origin;
    QImage priority;
    rebuild::BrushVariation variation;
    quint32 dabIndex=0;
    double remaining=0;
    bool spaced=false,capSpacing=false;
    double stepFor(double width)const{
        const double step=variation.step(diameter*spacing*width,dabIndex);
        return capSpacing?std::min(30.,step):step;
    }
    quint64 previousTime=0;
    double speed=0,speedSize=0,speedOpacity=0,speedBlur=0,screenScale=1;
    double movement=0,angle=0,aspect=0,heading=0;
    bool smoothTexture=true,follow=false,antialias=true,multisample=false;
    double edgeSpeed=0,edgePressure=0;
    double lastPressure=1,diameter=1,sizeGain=0,opacityGain=0,blurGain=0;
    double textureAmount=0,lower=0,spacing=.1,patternOpacity=1;
    QTransform textureMap;
    int texture=0,pattern=0;
    bool inverted=false,started=false,tablet=false;

    static double noise(int x,int y){
        quint32 v=quint32(x)*0x9e3779b1u+quint32(y)*0x85ebca77u;
        v^=v>>16;v*=0x7feb352du;v^=v>>15;
        return (v&65535)/65535.;
    }
    double texel(int x,int y)const{
        const double grain=noise(x,y);
        return texture==1?.38+.32*grain+.30*noise(qFloor(x/6.),y):grain;
    }
    double surface(int x,int y,QPointF offset)const{
        if(!texture||!textureAmount)return 1.;
        const auto p=textureMap.map(QPointF(x+.5,y+.5)-offset);
        const int u=qFloor(p.x()),v=qFloor(p.y());
        double value=texel(u,v);
        if(smoothTexture){
            const double fx=p.x()-u,fy=p.y()-v;
            value=(1-fy)*((1-fx)*value+fx*texel(u+1,v))+
                   fy*((1-fx)*texel(u,v+1)+fx*texel(u+1,v+1));
        }
        if(inverted)value=1-value;
        return 1-textureAmount*(1-std::max(lower,value));
    }
    double response(double input)const{
        if(!tablet||input<0)return 1;
        const double p=std::clamp(input,0.,1.);
        if(transfer.size()<2)return p;
        const double pos=p*(transfer.size()-1);
        const int i=std::min(int(pos),int(transfer.size())-2);
        return std::clamp(double(transfer[i]+(pos-i)*(transfer[i+1]-transfer[i])),0.,1.);
    }
    static double gain(double p,double amount){
        return 1-std::abs(amount)+std::abs(amount)*(amount<0?1-p:p);
    }
    double widthFactor(double pressure,double velocity)const{
        return gain(pressure,sizeGain)*gain(velocity,speedSize);
    }
    QRect stamp(QPointF pos,double pressure,double velocity,double distance){
        const auto factors=profile.at(distance,pathLength);
        const double radius=.5*diameter*widthFactor(pressure,velocity)*taper(distance)*factors.width;
        const double modulation=profile.constant?1.:gain(pressure,opacityGain)*gain(velocity,speedOpacity);
        const double alpha=patternOpacity*modulation*factors.opacity*
            gain(pressure,blurGain)*gain(velocity,speedBlur);
        const double rotation=angle+(follow?heading:0.);
        const auto index=dabIndex++;
        const auto &edge=profile.edge;
        const double softness=edge.active()?edge.amount(distance,pathLength,
            edge.jitter?variation.sample(index,150):.5)*gain(pressure,edgePressure)*gain(velocity,edgeSpeed):0.;
        QRect dirty;
        for(int i=0;i<symmetry.arms.size();++i){
            const auto &arm=symmetry.arms[i];
            if(water.active()&&radius>0&&alpha>0)
                water.advance(symmetry.map(arm,pos),radius,selection,i);
            // Reuse the same random sample across all copies of this dab.
            auto draw=[&](QPointF p,double r,double opacity,double a){
                if(r<=0||opacity<=0)return QRect{};
                const auto center=symmetry.map(arm,p);
                auto axis=arm.vector({std::cos(a),std::sin(a)});
                auto shadow=arm.vector(dual.offset);
                if(arm.projected){
                    // Local change of area scales the round footprint. Rotate
                    // directional tips and project the double brush offset too.
                    const auto dx=symmetry.map(arm,p+QPointF(.25,0))-center;
                    const auto dy=symmetry.map(arm,p+QPointF(0,.25))-center;
                    const auto v=dx*axis.x()+dy*axis.y();
                    const double length=std::hypot(v.x(),v.y());
                    if(length<1e-8)return QRect{};
                    axis=v/length;
                    r*=std::clamp(4*std::sqrt(std::abs(dx.x()*dy.y()-dx.y()*dy.x())),.125,4.);
                    if(dual.active())shadow=symmetry.map(arm,p+dual.offset)-center;
                }
                const auto start=symmetry.map(arm,origin);
                auto area=deposit(center,r,opacity,axis,arm.reflected,start,softness,false);
                if(dual.active()&&dual.size>0)
                    area|=deposit(center+shadow,dual.radius(r),opacity,axis,arm.reflected,start,softness,true);
                return area;
            };
            dirty|=variation.enabled()?variation.apply(index,pos,radius,alpha,rotation,draw)
                                      :draw(pos,radius,alpha,rotation);
        }
        return dirty;
    }
    QRect deposit(QPointF pos,double radius,double alpha,QPointF axis,bool reflected,QPointF start,double softness,bool shadow){
        auto &target=shadow?dual.shadow:mask;
        auto &ranks=shadow?dual.priority:priority;
        const bool useTexture=!shadow||dual.textured;
        const QPointF offset=(pos-start)*movement;
        const double c=axis.x(),s=axis.y();
        const double sx=1/std::max(.05,1-std::max(0.,aspect));
        const double sy=(pattern==1?2.:1.)/std::max(.05,1+std::min(0.,aspect));
        const QRect area=QRectF(pos.x()-radius-.5,pos.y()-radius-.5,2*radius+1,2*radius+1)
            .toAlignedRect().intersected(mask.rect());
        for(int y=area.top();y<=area.bottom();++y){
            auto *row=target.scanLine(y);
            auto *rank=ranks.isNull()?nullptr:ranks.scanLine(y);
            auto *pigment=water.active()?water.row(y):colorTip.active()?colorTip.row(y):nullptr;
            const auto *selected=pigment&&!selection.isNull()?selection.constScanLine(y):nullptr;
            for(int x=area.left();x<=area.right();++x){
                const double px=x+.5-pos.x(),py=y+.5-pos.y();
                rebuild::ColorTip::Sample sample;
                const auto sampleAt=[&](double u,double v){
                    const double dx=(c*u+s*v)*sx,dy=(c*v-s*u)*sy*(reflected?-1:1);
                    double value=1.;
                    if(!tip.isNull()){
                        const int tx=qFloor((.5+dx/(2*radius))*tip.width());
                        const int ty=qFloor((.5+dy/(2*radius))*tip.height());
                        if(!tip.valid(tx,ty))return 0.;
                        if(colorTip.active())colorTip.collect(sample,tx,ty);
                        value=tip.constScanLine(ty)[tx]/255.;
                        if(!softness)return value;
                    }
                    if(!softness&&(multisample||!antialias))
                        return dx*dx+dy*dy<=radius*radius?1.:0.;
                    const double d=std::hypot(dx,dy);
                    if(softness){
                        const double falloff=rebuild::StrokeProfile::SoftEdge::falloff(d/radius,softness);
                        if(!tip.isNull()||multisample||!antialias)return value*falloff;
                        return std::min(falloff,std::clamp(radius+.5-d,0.,1.));
                    }
                    return std::clamp(radius+.5-d,0.,1.);
                };
                const double coverage=multisample?
                    .25*(sampleAt(px-.375,py-.125)+sampleAt(px+.125,py-.375)+
                         sampleAt(px+.375,py+.125)+sampleAt(px-.125,py+.375)):
                    sampleAt(px,py);
                if(coverage<=0)continue;
                if(rank){
                    // Keep a single texture phase at overlaps. Taking the
                    // brightest grain from every dab would bleach the paper.
                    const double proximity=1-std::min(1.,(px*px+py*py)/(radius*radius));
                    const int score=qRound(255*coverage*alpha*(.75+.25*proximity));
                    if(score<=rank[x])continue;
                    rank[x]=uchar(score);
                }
                const auto value=uchar(qRound(255*coverage*alpha*(useTexture?surface(x,y,offset):1.)));
                const auto previous=row[x];
                row[x]=rank?value:profile.combine(previous,value);
                if(pigment&&value&&(rank||value>=previous||row[x]>previous)){
                    const int clip=selected?selected[x]:255;
                    pigment[x]=water.active()?water.deposit(row[x],clip):sample.pixel((row[x]*clip+127)/255);
                }
            }
        }
        return area;
    }
public:
    bool pressureChanged(double input)const{
        return tablet&&response(input)!=(samples.isEmpty()?lastPressure:response(samples.last().pressure));
    }
    bool active()const{return !mask.isNull();}
    const QImage &coverage()const{return mask;}
    // Both the canvas and the panel use the same native operation. The
    // default round tip needs no additional dynamics mask.
    QImage applySoft(NativeRaster &raster,const QImage &base,const QVector<QPointF> &points,
                     const rebuild::Brush &brush,const QImage &clip,bool lock,bool blur,int strength)const{
        if(active()&&symmetry.active()&&!blur)
            return raster.symmetricSmudge(base,points,brush,mask,clip,lock,symmetry);
        if(active()&&ruler.active()&&!blur){
            // Keep sampling inside the layer. The original mask still clips
            // the visible result to the actual arc when it crosses an edge.
            auto bounded=points;
            for(auto &p:bounded){
                p.setX(std::clamp(p.x(),0.,double(base.width()-1)));
                p.setY(std::clamp(p.y(),0.,double(base.height()-1)));
            }
            return raster.softStroke(base,bounded,brush,mask,clip,lock,false,strength);
        }
        if(active())return raster.softStroke(base,points,brush,mask,clip,lock,blur,strength);
        return blur?raster.blurStroke(base,points,brush,strength,clip,lock)
                   :raster.smudge(base,points,brush,clip,lock);
    }
    // Replay the current prefix on a detached patch. finish() may rebuild the
    // entire mask (stabilization, taper), so it must only touch the copy.
    QImage previewSoft(const QImage &base,QVector<QPointF> points,const rebuild::Brush &brush,
                       const QImage &clip,bool lock,bool blur,int strength,QPoint &offset)const{
        if(base.isNull()||points.isEmpty()||!brush.opacity)return {};
        NativeDynamics draft=*this;
        if(draft.active())draft.finish(points);
        if(points.isEmpty())return {};
        // Include displaced dabs, antialiasing and filter source pixels.
        const double radius=blur?std::clamp(brush.size*(.05+.45*strength/100.),.5,100.):0.;
        const bool array=symmetry.arms.size()>1&&symmetry.arms[1].projected;
        const int pad=qCeil(brush.size*(variation.enabled()?2.:.5)*(array?4:1)+4*radius)+4;
        QRect bounds;
        for(const auto &arm:symmetry.arms)
            for(const auto &point:points)bounds|=QRect(symmetry.map(arm,point).toPoint(),QSize(1,1));
        const auto area=bounds.adjusted(-pad,-pad,pad,pad).intersected(base.rect());
        if(area.isEmpty())return {};
        offset=area.topLeft();
        QImage source=base,selected=clip;
        if(area!=base.rect()){
            source=base.copy(area);
            draft.symmetry.center-=QPointF(offset);
            for(auto &point:points)point-=QPointF(offset);
            if(draft.active()){
                draft.mask=draft.mask.copy(area);
                if(draft.mask.isNull())return {};
            }
            if(!clip.isNull()){
                if(clip.size()!=base.size())
                    selected=clip.scaled(base.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
                selected=selected.copy(area);
                if(selected.isNull())return {};
            }
        }
        NativeRaster scratch;
        return draft.applySoft(scratch,source,points,brush,selected,lock,blur,strength);
    }
    bool colored()const{return water.active()||dual.active()||colorTip.active()||brushBlend!=paint::blend::Normal;}
    QImage coloredInk()const{return inkFor(mask.rect());}
private:
    QImage inkFor(QRect area)const{
        QImage ink;
        if(dual.active())ink=dual.render(mask,selection,area);
        else if(water.active()||colorTip.active()){
            const auto &pixels=water.active()?water.pixels():colorTip.pixels();
            ink=area==pixels.rect()?pixels:pixels.copy(area);
        }else ink=QImage(area.size(),QImage::Format_ARGB32);
        if(brushBlend==paint::blend::Normal||ink.isNull())return ink;
        // Blend the full-strength source against the premultiplied backdrop.
        // Native source-over then applies the real coverage and opacity ONCE.
        const bool solid=!dual.active()&&!water.active()&&!colorTip.active();
        for(int j=0;j<area.height();++j){
            const int y=j+area.top();
            const auto *base=reinterpret_cast<const QRgb*>(backdrop.constScanLine(y));
            const auto *coverage=mask.constScanLine(y);
            const auto *clip=selection.isNull()?nullptr:selection.constScanLine(y);
            auto *out=reinterpret_cast<QRgb*>(ink.scanLine(j));
            for(int i=0;i<area.width();++i){
                const int x=i+area.left();
                const int a=solid?(coverage[x]*(clip?clip[x]:255)+127)/255:qAlpha(out[i]);
                if(!a){out[i]=0;continue;}
                const QRgb src=solid?solidColor:out[i],dst=base[x];
                const auto result=paint::blend::compose(brushBlend,
                    {qRed(dst),qGreen(dst),qBlue(dst),qAlpha(dst)},{qRed(src),qGreen(src),qBlue(src),255});
                out[i]=qRgba(result.r,result.g,result.b,a);
            }
        }
        return ink;
    }
public:
    bool begin(QSize size,double width,const QString &key,const QVariantMap &settings,
               const QVariantList &curve,bool pen,bool blur,const QImage &image,const QImage &selected,double screenPixelsPerPixel,
               const QString &stabilizer,const QString &fade,
               const QImage &paintLayer={},QRgb paintColor=0,QRgb bodyColor=0,bool requireMask=false){
        *this=NativeDynamics{};
        const auto number=[&](const QString &name,int initial){
            return settings.value(key+name,initial).toInt();
        };
        const auto percent=[&](const QString &name,int initial){
            return std::clamp(number(name,initial),0,100)/100.;
        };
        auto control=[&](const QString &name,int initial=0){
            return std::clamp(settings.value(stabilizer+name,initial).toInt(),0,100);
        };
        after=control("method")==1;
        if(after)strength=10*std::min(10,control("afterStrength"));
        else if(control("legacy"))strength=10*std::min(10,control("legacyStrength"));
        else{strength=control("constant");fast=control("fast");}
        if(settings.value(fade+"force",false).toBool()){
            fadeStart=std::clamp(settings.value(fade+"start",40).toInt(),0,100)/100.;
            fadeEnd=std::clamp(settings.value(fade+"end",40).toInt(),0,100)/100.;
            linear=settings.value(fade+"shape",0).toInt()==1;
        }
        tablet=pen;
        screenScale=screenPixelsPerPixel;
        speedSize=std::clamp(number("5.speedSize",0),-100,100)/100.;
        speedOpacity=std::clamp(number("5.speedOpacity",0),-100,100)/100.;
        if(blur)speedBlur=std::clamp(number("5.speedBlur",0),-100,100)/100.;
        movement=percent("4.moving",0);
        smoothTexture=number("4.textureAA",1);
        angle=qDegreesToRadians(double(std::clamp(number("2.angle",0),-180,180)));
        aspect=std::clamp(number("2.aspect",0),-100,100)/100.;
        follow=number("2.rotation",0);
        antialias=number("2.aa",1);
        multisample=antialias&&number("2.msaa",0);
        if(number("1.blurShape",0)==1){
            auto &edge=profile.edge;
            edge.base=percent("1.blur",0);
            edge.begin=percent("1.begin",0);
            edge.middle=percent("1.middle",0);
            edge.end=percent("1.end",0);
            edge.jitter=percent("1.jitter",0);
            // The blur tool already uses these inputs for filter intensity.
            if(!blur){
                edgeSpeed=std::clamp(number("5.speedBlur",0),-100,100)/100.;
                if(pen)edgePressure=std::clamp(number("5.pressureBlur",0),-100,100)/100.;
            }
        }
        diameter=std::clamp(width,1.,512.);
        if(pen){
            QVector<QPointF> points;
            for(const auto &entry:curve){
                auto xy=entry.toList();
                if(xy.size()==2)points.append(QPointF(xy[0].toDouble(),xy[1].toDouble()));
            }
            transfer=rebuild::Document::pressureCurveSamples(points);
            // Paint also accepts curves with 17–21 nodes, above the preset limit.
            if(transfer.isEmpty()&&points.size()>=2&&points.size()<=21){
                int j=1;
                for(int i=0;i<=100;++i){
                    const double x=i/100.;
                    while(j+1<points.size()&&points[j].x()<x)++j;
                    const auto a=points[j-1],b=points[j];
                    if(b.x()<=a.x()){transfer.clear();break;}
                    transfer.append(a.y()+(b.y()-a.y())*(x-a.x())/(b.x()-a.x()));
                }
            }
            sizeGain=std::clamp(number("5.pressureSize",100),-100,100)/100.;
            opacityGain=std::clamp(number("5.pressureOpacity",0),-100,100)/100.;
            if(blur)blurGain=std::clamp(number("5.pressureBlur",0),-100,100)/100.;
        }
        texture=number("4.texture",0);
        textureAmount=percent("4.textureOpacity",100);
        lower=percent("4.lower",0);
        inverted=number("4.invert",0);
        pattern=number("2.pattern",0);
        patternOpacity=percent("2.patternOpacity",100);
        if(!paintLayer.isNull()){
            brushBlend=std::clamp(number("6.blend",0),0,int(paint::blend::ModeCount)-1);
            if(brushBlend!=paint::blend::Normal){
                backdrop=paintLayer.convertToFormat(QImage::Format_ARGB32_Premultiplied);
                if(backdrop.isNull()||backdrop.size()!=size)return false;
                solidColor=paintColor;
            }
        }
        if(!image.isNull()){
            tip=image.convertToFormat(QImage::Format_Alpha8);
            if(tip.isNull())return false;
            bool any=false,solid=true;
            for(int y=0;y<tip.height();++y)for(int x=0;x<tip.width();++x){
                const uchar a=tip.constScanLine(y)[x];any|=a>0;solid&=a==255;
            }
            if(!paintLayer.isNull()&&number("4.type",0)==3){
                if(!colorTip.begin(image,size))return false;
            }else if(!any)tip={};
            else if(solid){
                for(int y=0;y<tip.height();++y)for(int x=0;x<tip.width();++x)
                    tip.scanLine(y)[x]=uchar(255-qGray(image.pixel(x,y)));
            }
        }
        if(pattern==2&&tip.isNull()&&!texture)texture=2;
        profile.startSize=percent("0.startSize",100);
        profile.endSize=number("0.fadeEnd",0)?0.:percent("0.endSize",100);
        profile.startOpacity=percent("0.startOpacity",100);
        profile.endOpacity=percent("0.endOpacity",100);
        profile.decrease=number("2.decrease",0);
        profile.constant=number("2.constantOpacity",0);
        using Blend=rebuild::StrokeProfile::Blend;
        if(!profile.constant){
            if(number("2.addOpacity",0))profile.blend=Blend::Add;
            else if(!number("2.saturation",1))profile.blend=Blend::Over;
        }
        spacing=std::clamp(number("2.spacing",5),1,200)/100.;
        capSpacing=number("2.max30",0);
        variation.position=percent("3.pos",0);
        variation.size=percent("3.size",0);
        variation.opacity=percent("3.opacity",0);
        variation.spacing=percent("3.spacing",0);
        variation.angle=percent("3.angle",0);
        variation.scatter=number("3.scatter",0);
        variation.absolute=number("3.absolute",0);
        variation.particle=std::clamp(number("3.particle",5),1,100);
        variation.density=percent("3.density",100);
        variation.deviation=std::clamp(number("3.deviation",0),-100,100)/100.;
        variation.radial=number("3.center",0);
        // Ignore width modulation for this gesture only. Keep the stored
        // dynamics and independent opacity/softness channels intact.
        if(number("2.fixedThickness",0)){
            sizeGain=speedSize=variation.size=fadeStart=fadeEnd=0;
            profile.startSize=profile.endSize=1;
        }
        if(profile.constant)variation.opacity=0;
        if(variation.enabled()||profile.edge.jitter)variation.seed=QRandomGenerator::global()->generate();
        if(!paintLayer.isNull()&&number("4.type",0)==1){
            const double mix=percent("4.mix",0),wet=percent("4.wet",0),drag=percent("4.drag",0);
            if((mix||wet||drag)&&!water.begin(paintLayer,paintColor,mix,wet,drag))return false;
        }
        if(!paintLayer.isNull()&&number("4.type",0)==2){
            const bool chooseShadow=number("4.shadowColor",0);
            if(!dual.begin(size,chooseShadow?bodyColor:paintColor,chooseShadow?paintColor:qRgb(0,0,0),
                diameter,std::clamp(number("4.shadowSize",100),0,100),number("4.absoluteShadow",0),
                std::clamp(number("4.shadowAngle",45),-180,180),std::clamp(number("4.shadowDistance",25),0,100),
                number("4.shadowTexture",0),texture&&textureAmount&&movement&&profile.blend==Blend::Maximum))
                return false;
        }
        spaced=water.active()||spacing!=.05||profile.edge.jitter||variation.enabled()||capSpacing||profile.blend!=Blend::Maximum;
        if(!requireMask&&!colored()&&!spaced&&!multisample&&!profile.edge.active()&&!pen&&!texture&&!pattern&&tip.isNull()&&patternOpacity==1&&antialias&&
           !aspect&&!speedSize&&!speedOpacity&&!speedBlur&&!live()&&!deferred())return true;
        if(texture&&textureAmount&&movement&&profile.blend==Blend::Maximum){
            priority=QImage(size,QImage::Format_Alpha8);
            if(priority.isNull())return false;
            priority.fill(0);
        }
        const double scale=std::clamp(number("4.scale",100),1,300)/100.*
            (number("4.absTexture",0)?1.:std::clamp(diameter/32.,.5,8.));
        textureMap.rotate(-std::clamp(number("4.textureAngle",0),-180,180));
        textureMap.scale(1/scale,1/scale);
        mask=QImage(size,QImage::Format_Alpha8);
        if(mask.isNull())return false;
        mask.fill(0);
        if(!selected.isNull()){
            selection=selected.scaled(size,Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_Alpha8);
            if(selection.isNull())return false;
        }
        return true;
    }
    void setSymmetry(const rebuild::StrokeSymmetry &guide){symmetry=guide;}
    bool symmetric()const{return symmetry.active();}
    void setRuler(const rebuild::StrokeRuler &guide,QSize size,QSize document){
        ruler=guide;rasterCenter={size.width()*.5,size.height()*.5};
        rulerScale={double(size.width())/document.width(),double(size.height())/document.height()};
    }
    QRect append(QPointF point,double input,quint64 timeMs){
        if(!live()&&!deferred())return renderPoint(point,input,timeMs);
        samples.append(rebuild::StrokeSample{point,input,double(timeMs)});
        if(live()){
            if(samples.size()==2)return {};
            if(samples.size()>2){
                point=constrained(confirmedPoint());
                const auto &sample=samples[samples.size()-2];
                input=sample.pressure;timeMs=quint64(sample.timeMs);
            }
            livePath.append(point);
        }
        return renderPoint(point,input,timeMs);
    }
    // Generated contours have no pointer velocity. Keep texture and tip
    // geometry without interpreting polygon corners as input samples.
    void traceOutline(const QPainterPath &path,double input){
        const double pressure=response(input);
        // Recognition replaces the freehand preview, including texture ranks.
        mask.fill(0);
        if(!priority.isNull())priority.fill(0);
        water.reset();dual.clear();colorTip.clear();
        dabIndex=0;remaining=0;
        speedSize=speedOpacity=speedBlur=edgeSpeed=0;
        // Generated contours use the tip profile, not freehand stabilization.
        fadeStart=fadeEnd=0;
        bool first=true;
        for(const auto &poly:path.toSubpathPolygons()){
            if(poly.isEmpty())continue;
            if(first){origin=poly.first();first=false;}
            remaining=pathLength=0;
            double along=0;
            const bool closed=poly.first()==poly.last();
            if(profile.needsLength()&&!closed)
                for(int i=1;i<poly.size();++i)pathLength+=QLineF(poly[i-1],poly[i]).length();
            for(int i=1;i<poly.size();++i){
                const QLineF line(poly[i-1],poly[i]);
                heading=std::atan2(line.dy(),line.dx());
                if(spaced){
                    if(line.isNull())continue;
                    while(remaining<=line.length()){
                        if(!closed||i+1<poly.size()||remaining<line.length()-1e-8)
                            stamp(line.pointAt(remaining/line.length()),pressure,0,along+remaining);
                        remaining+=stepFor(gain(pressure,sizeGain));
                    }
                    remaining-=line.length();along+=line.length();
                    continue;
                }
                const double step=std::max(.5,diameter*spacing*gain(pressure,sizeGain));
                const int n=std::max(1,qCeil(line.length()/step));
                for(int j=0;j<=n;++j){
                    const double t=double(j)/n;
                    stamp(line.pointAt(t),pressure,0,along+t*line.length());
                }
                along+=line.length();
            }
        }
    }
    void finish(QVector<QPointF> &path){
        if(samples.isEmpty())return;
        if(live()&&samples.size()>1){
            const auto &end=samples.last();
            livePath.append(end.position);
            if(!deferred())renderPoint(end.position,end.pressure,quint64(end.timeMs));
        }
        if(after&&strength){
            samples=rebuild::Document::stabilizeStroke(samples,strength);
            if(ruler.curved())for(auto &sample:samples)sample.position=constrained(sample.position);
        }
        path.clear();path.reserve(samples.size());
        for(int i=0;i<samples.size();++i)path.append(live()?livePath[i]:samples[i].position);
        if(!deferred())return;

        // Rebuild the footprint once the final arc length is known. Preserve
        // pressure and input timestamps, including on a two-point stroke.
        mask.fill(0);
        if(!priority.isNull())priority.fill(0);
        water.reset();dual.clear();colorTip.clear();
        started=false;speed=heading=traveled=0;dabIndex=0;remaining=0;
        pathLength=0;
        if(fadeStart||fadeEnd||profile.needsLength()){
            for(int i=1;i<path.size();++i)pathLength+=QLineF(path[i-1],path[i]).length();
        }
        for(int i=0;i<samples.size();++i)
            renderPoint(path[i],samples[i].pressure,quint64(samples[i].timeMs));
    }
private:
    QRect renderPoint(QPointF point,double input,quint64 timeMs){
        const double pressure=response(input);
        QRect dirty;
        if(!started){
            origin=point;dirty=stamp(point,pressure,0.,0.);
            if(spaced)remaining=stepFor(widthFactor(pressure,0));
        }
        else{
            const QLineF segment(last,point);
            if(!segment.isNull())heading=std::atan2(segment.dy(),segment.dx());
            const double dt=timeMs>previousTime?double(timeMs-previousTime):1.;
            const double distance=segment.length()*screenScale;
            // Smooth in elapsed time, independent of the input report rate.
            // One logical screen pixel per millisecond gives half response.
            const double measured=distance/(distance+dt);
            const double next=speed+(measured-speed)*(1-std::exp(-dt/12.));
            const double length=segment.length();
            if(spaced){
                // Carry the gap across pointer reports instead of restarting
                // the pattern at every mouse or tablet event.
                if(segment.isNull()){
                    if(pressure!=lastPressure)dirty|=stamp(point,pressure,next,traveled);
                }else{
                    while(remaining<=length){
                        const double t=remaining/length;
                        const double p=lastPressure+(pressure-lastPressure)*t,v=speed+(next-speed)*t;
                        dirty|=stamp(segment.pointAt(t),p,v,traveled+remaining);
                        remaining+=stepFor(widthFactor(p,v));
                    }
                    remaining-=length;
                }
            }else{
                const double step=std::max(.5,diameter*spacing*
                    std::min(widthFactor(lastPressure,speed),widthFactor(pressure,next)));
                const int count=std::max(1,qCeil(length/(pathLength>0?std::min(step,std::max(.5,pathLength/64)):step)));
                for(int i=1;i<=count;++i){
                    const double t=double(i)/count;
                    dirty|=stamp(segment.pointAt(t),lastPressure+(pressure-lastPressure)*t,speed+(next-speed)*t,traveled+length*t);
                }
            }
            traveled+=length;speed=next;
        }
        previousTime=timeMs;last=point;lastPressure=pressure;started=true;
        return dirty;
    }
public:
    void preview(QImage &out,const QImage &base,const QRect &dirty,QColor color,bool erase,bool lock)const{
        if(dirty.isEmpty())return;
        const auto colors=colored()?inkFor(dirty):QImage();
        if(colored()&&colors.isNull())return;
        QImage ink(dirty.size(),QImage::Format_ARGB32_Premultiplied);
        if(ink.isNull())return;
        for(int y=0;y<ink.height();++y){
            const int v=y+dirty.y();
            auto *row=reinterpret_cast<QRgb*>(ink.scanLine(y));
            for(int x=0;x<ink.width();++x){
                const int u=x+dirty.x();
                if(colored()){
                    const QRgb pixel=reinterpret_cast<const QRgb*>(colors.constScanLine(y))[x];
                    row[x]=qPremultiply(qRgba(qRed(pixel),qGreen(pixel),qBlue(pixel),
                        (qAlpha(pixel)*color.alpha()+127)/255));
                    continue;
                }
                const int a=mask.constScanLine(v)[u]*(selection.isNull()?255:selection.constScanLine(v)[u]);
                row[x]=qPremultiply(qRgba(color.red(),color.green(),color.blue(),(a*color.alpha()+32512)/65025));
            }
        }
        QPainter painter(&out);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.drawImage(dirty,base,dirty);
        painter.setCompositionMode(erase?QPainter::CompositionMode_DestinationOut:
            lock?QPainter::CompositionMode_SourceAtop:QPainter::CompositionMode_SourceOver);
        painter.drawImage(dirty.topLeft(),ink);
    }
};
