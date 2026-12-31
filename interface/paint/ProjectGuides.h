// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// Editor overlays are per cel. They never become part of rendered artwork.
namespace projectGuides {
inline QString color(const QColor &c){return c.name(QColor::HexArgb);}
inline QJsonObject geometry(const RulerGuide &g){
    QJsonArray warp;
    for(const auto &p:g.warp)warp.append(QJsonArray{p.x(),p.y()});
    return {{"x",g.center.x()},{"y",g.center.y()},{"angle",g.angle},{"rx",g.rx},{"ry",g.ry},{"warp",warp}};
}

inline QJsonObject encode(const RulerState &r,const ViewDraft &v){
    QJsonArray normal,symmetry;
    for(int type=RulerStraight;type<=RulerRadial;++type){
        const auto list=r.guides.value(type);
        if(list.isEmpty())continue;
        QJsonArray items;
        for(const auto &g:list)items.append(geometry(g));
        normal.append(QJsonObject{{"type",type},{"selected",r.selected.value(type)},{"items",items}});
    }
    for(int type=SymmetryMirror;type<=SymmetryPerspective;++type){
        if(type!=r.symmetry&&!r.symmetryGuides.contains(type)&&!r.divisions.contains(type)&&!r.phases.contains(type))continue;
        auto item=geometry(r.symmetryGuides.value(type));
        item["type"]=type;
        item["divisions"]=r.divisions.value(type,6);
        item["phase"]=r.phases.value(type);
        symmetry.append(item);
    }
    const auto &m=v.mangaSettings;
    QJsonObject manga{{"enabled",v.manga},{"paperW",m.paperW},{"paperH",m.paperH},
        {"finalW",m.finalW},{"finalH",m.finalH},{"bleed",m.bleed},{"innerW",m.innerW},
        {"innerH",m.innerH},{"innerX",m.innerX},{"innerY",m.innerY},{"innerColor",color(m.innerColor)},
        {"finalColor",color(m.finalColor)},{"bleedColor",color(m.bleedColor)}};
    QJsonObject grid{{"enabled",v.grid},{"interval",v.interval},{"major",v.major},{"x",v.offsetX},
        {"y",v.offsetY},{"color",color(v.gridColor)},{"majorColor",color(v.majorColor)}};
    return {{"normal",r.normal},{"symmetry",r.symmetry},{"guides",normal},{"symmetries",symmetry},
        {"normalColor",color(r.normalColor)},{"symmetryColor",color(r.symmetryColor)},
        {"arrayX",r.arrayX},{"arrayY",r.arrayY},{"arrayLocked",r.arrayLocked},
        {"perspectiveX",r.perspectiveX},{"perspectiveY",r.perspectiveY},{"perspectiveZ",r.perspectiveZ},
        {"points",r.perspectivePoints},{"face",r.perspectiveFace},{"perspectiveLocked",r.perspectiveLocked},
        {"smooth",v.smooth},{"grid",grid},{"manga",manga}};
}

inline bool number(QJsonValue x,double &out,double low,double high){
    if(!x.isDouble())return false;
    out=x.toDouble();
    return std::isfinite(out)&&out>=low&&out<=high;
}
inline bool integer(QJsonValue x,int &out,int low,int high){
    out=x.toInt(low-1);
    return out>=low&&out<=high;
}
inline bool boolean(QJsonValue x,bool &out){
    out=x.toBool();
    return x.isBool();
}
inline bool readColor(QJsonValue x,QColor &out){
    const auto s=x.toString();
    if(s.size()!=9||!s.startsWith('#'))return false;
    out=QColor(s);
    return out.isValid();
}
inline bool readGeometry(const QJsonObject &o,RulerGuide &g){
    const auto warp=o.value("warp").toArray();
    if(warp.size()!=4||!number(o.value("x"),g.center.rx(),-1e8,1e8)||
       !number(o.value("y"),g.center.ry(),-1e8,1e8)||!number(o.value("angle"),g.angle,-360,360)||
       !number(o.value("rx"),g.rx,1,32768)||!number(o.value("ry"),g.ry,1,32768))return false;
    for(int i=0;i<4;++i){
        const auto p=warp.at(i).toArray();
        if(p.size()!=2||!number(p.at(0),g.warp[i].rx(),-4,4)||!number(p.at(1),g.warp[i].ry(),-4,4))return false;
    }
    return true;
}

inline bool decode(const QJsonValue &value,RulerState &rulers,ViewDraft &view){
    RulerState r;
    ViewDraft v;
    if(value.isUndefined()){rulers=r;view=v;return true;}
    const auto o=value.toObject();
    const auto normal=o.value("guides").toArray(),symmetry=o.value("symmetries").toArray();
    if(!o.value("guides").isArray()||normal.size()>RulerRadial||
       !o.value("symmetries").isArray()||symmetry.size()>SymmetryPerspective)return false;
    for(const auto &entry:normal){
        const auto group=entry.toObject();
        const auto items=group.value("items").toArray();
        int type,index;
        if(!integer(group.value("type"),type,RulerStraight,RulerRadial)||r.guides.contains(type)||
           items.isEmpty()||items.size()>32||!integer(group.value("selected"),index,0,int(items.size())-1))return false;
        r.selected[type]=index;
        for(const auto &item:items){
            RulerGuide g;
            if(!readGeometry(item.toObject(),g))return false;
            r.guides[type].append(g);
        }
    }
    for(const auto &entry:symmetry){
        const auto item=entry.toObject();
        int type;
        if(!integer(item.value("type"),type,SymmetryMirror,SymmetryPerspective)||r.symmetryGuides.contains(type)||
           !integer(item.value("divisions"),r.divisions[type],2,100)||!number(item.value("phase"),r.phases[type],-100,100)||
           !readGeometry(item,r.symmetryGuides[type]))return false;
    }
    if(!integer(o.value("normal"),r.normal,RulerOff,RulerRadial)||(r.normal&&!r.guides.contains(r.normal))||
       !integer(o.value("symmetry"),r.symmetry,SymmetryOff,SymmetryPerspective)||(r.symmetry&&!r.symmetryGuides.contains(r.symmetry))||
       !integer(o.value("arrayX"),r.arrayX,1,10)||!integer(o.value("arrayY"),r.arrayY,1,10)||
       !integer(o.value("perspectiveX"),r.perspectiveX,1,10)||!integer(o.value("perspectiveY"),r.perspectiveY,1,10)||
       !integer(o.value("perspectiveZ"),r.perspectiveZ,1,10)||!integer(o.value("points"),r.perspectivePoints,1,3)||
       !integer(o.value("face"),r.perspectiveFace,0,2)||!boolean(o.value("arrayLocked"),r.arrayLocked)||
       !boolean(o.value("perspectiveLocked"),r.perspectiveLocked)||!readColor(o.value("normalColor"),r.normalColor)||
       !readColor(o.value("symmetryColor"),r.symmetryColor)||!boolean(o.value("smooth"),v.smooth))return false;
    const auto grid=o.value("grid").toObject();
    if(!boolean(grid.value("enabled"),v.grid)||!integer(grid.value("interval"),v.interval,1,8192)||
       !integer(grid.value("major"),v.major,1,8192)||!integer(grid.value("x"),v.offsetX,-16384,16384)||
       !integer(grid.value("y"),v.offsetY,-16384,16384)||!readColor(grid.value("color"),v.gridColor)||
       !readColor(grid.value("majorColor"),v.majorColor))return false;
    const auto manga=o.value("manga").toObject();
    auto &m=v.mangaSettings;
    if(!boolean(manga.value("enabled"),v.manga)||!number(manga.value("paperW"),m.paperW,0,32768)||
       !number(manga.value("paperH"),m.paperH,0,32768)||!number(manga.value("finalW"),m.finalW,0,32768)||
       !number(manga.value("finalH"),m.finalH,0,32768)||!number(manga.value("bleed"),m.bleed,0,32768)||
       !number(manga.value("innerW"),m.innerW,0,32768)||!number(manga.value("innerH"),m.innerH,0,32768)||
       !number(manga.value("innerX"),m.innerX,-32768,32768)||!number(manga.value("innerY"),m.innerY,-32768,32768)||
       !readColor(manga.value("innerColor"),m.innerColor)||!readColor(manga.value("finalColor"),m.finalColor)||
       !readColor(manga.value("bleedColor"),m.bleedColor))return false;
    rulers=std::move(r);view=v;
    return true;
}
}
