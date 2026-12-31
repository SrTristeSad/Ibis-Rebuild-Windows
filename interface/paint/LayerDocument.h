// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/RasterResolution.h>
#include "model.hpp"
#include <rebuild/PaintLimits.h>
#include <rebuild/ScreenTone.h>
#include <QJsonObject>
#include <QJsonArray>
#include <QColor>
#include <QImage>

namespace paint {
// Stable IDs, in bottom-to-top postorder. A folder immediately follows
// its children, so a subtree is one contiguous range even after a move.
struct LayerDocument : Document {
    struct Adjustment {
        enum Kind { None,Invert,Gray,Threshold,Posterize,Blur,Pixelize,Sharpen };
        int kind=None,value=0;
        static constexpr int LastEffect=76;
        QJsonObject parameters;
        QImage mask; // Alpha8. Null means unrestricted, zero coverage hides the effect.
        static int initial(int k){return k==Threshold?128:k==Posterize?5:k>=Blur&&k<=Sharpen?8:0;}
        static int minimum(int k){return k==Posterize?2:k>=Blur&&k<=Sharpen?1:0;}
        static int maximum(int k){return k==Threshold?255:k==Posterize?32:k==Sharpen?200:k>=Blur&&k<=Pixelize?100:0;}
        bool valid()const{
            if(kind<None||kind>LastEffect||value<minimum(kind)||value>maximum(kind))return false;
            if(!mask.isNull()&&(!kind||mask.format()!=QImage::Format_Alpha8||
                               !rebuild::RasterResolution::supported(mask.size())))return false;
            if(kind<=Sharpen){
                if(parameters.isEmpty())return true;
                if(parameters.size()!=1||(kind!=Invert&&kind!=Threshold))return false;
                const int variant=parameters.value(kind==Invert?"channel":"method").toInt(-1);
                return variant>=0&&variant<=(kind==Invert?3:1);
            }
            if(parameters.size()>24)return false;
            for(auto it=parameters.begin();it!=parameters.end();++it){
                const auto key=it.key();
                const QJsonValue v=it.value();
                if(key=="points"){
                    const auto points=v.toArray();
                    if(points.size()<2||points.size()>21)return false;
                    double last=-1;
                    for(const auto &point:points){
                        const auto xy=point.toArray();
                        if(xy.size()!=2)return false;
                        double x=xy[0].toDouble(-1),y=xy[1].toDouble(-1);
                        if((last<0?x!=0:x<=last)||x>1||y<0||y>1)return false;
                        last=x;
                    }
                    if(last!=1)return false;
                }else if(key=="color"||key=="color0"||key=="color1"){
                    const auto color=v.toString();
                    if(color.size()!=9||!color.startsWith('#')||!QColor(color).isValid())return false;
                }else if(key=="text"){
                    if(!v.isString()||v.toString().toUtf8().size()>106)return false;
                }else if(key.size()>32||key.isEmpty()||key.contains('.')||
                         v.toInt(501)>500||v.toInt()<-180)return false;
            }
            return true;
        }
        bool operator==(const Adjustment &b)const{
            return kind==b.kind&&value==b.value&&parameters==b.parameters&&mask==b.mask;
        }
    };
    static bool canTone(int kind){
        return kind==RasterLayer||kind==VectorLayer||kind==TextLayer||kind==FolderLayer;
    }
    std::map<int,rebuild::ScreenTone> tones;
    std::map<int,int> parents;
    std::map<int,Adjustment> adjustments;
    qint64 maskBytes()const{
        qint64 bytes=0;
        for(const auto &entry:adjustments)bytes+=entry.second.mask.sizeInBytes();
        return bytes;
    }
    std::set<int> collapsed;
    int parentOf(int id)const{
        auto it=parents.find(id);return it==parents.end()?0:it->second;
    }
    Adjustment adjustment(int id)const{
        auto it=adjustments.find(id);return it==adjustments.end()?Adjustment{}:it->second;
    }
    bool within(int id,int root)const{
        for(;id;id=parentOf(id))if(id==root)return true;
        return false;
    }
    int depth(int id)const{
        int count=0;
        while((id=parentOf(id)))++count;
        return count;
    }
    bool listed(int id)const{
        while((id=parentOf(id)))if(collapsed.count(id))return false;
        return true;
    }
    bool blocked(int id)const{
        for(;id;id=parentOf(id))if(get(id).locked)return true;
        return false;
    }
    bool shown(int id)const{
        for(;id;id=parentOf(id))if(!get(id).visible||!get(id).opacity)return false;
        return true;
    }
    bool validTree()const{
        // Read top down. Only folders still open on this branch can be parents.
        std::vector<int> path{0};
        for(auto it=layers.rbegin();it!=layers.rend();++it){
            const int p=parentOf(it->id);
            while(!path.empty()&&path.back()!=p)path.pop_back();
            if(path.empty()||path.size()>33)return false;
            if(it->kind==FolderLayer)path.push_back(it->id);
            if(collapsed.count(it->id)&&it->kind!=FolderLayer)return false;
            const auto tone=tones.find(it->id);
            if(tone!=tones.end()&&(!canTone(it->kind)||!tone->second.valid()))return false;
            if(adjustments.count(it->id)&&(it->kind!=AdjustmentLayer||!adjustment(it->id).valid()))return false;
        }
        return true;
    }
    void setParent(int id,int folder){
        if(folder)parents[id]=folder;else parents.erase(id);
    }
    bool canAdd(std::size_t count=1)const{
        return rebuild::paintLimits::canAddLayers(layers.size(),next,count);
    }
    int addOnTop(){
        if(!canAdd())return 0;
        if(!layers.empty())active=layers.back().id;
        return Document::add();
    }
    int add(int kind=RasterLayer){
        if(!canAdd())return 0;
        if(layers.empty())return Document::add(kind);
        restore();
        const int previous=active;
        const int folder=get(previous).kind==FolderLayer&&depth(previous)<32?previous:parentOf(previous);
        const int id=Document::add(kind);
        setParent(id,folder);
        if(folder==previous){
            Document::moveLayer(id,previous);
            collapsed.erase(folder);
        }
        return id;
    }
    // target==0 appends at the top of the destination. Moving a folder
    // never changes the relative order or ownership of its descendants.
    bool relocate(int id,int folder,int target=0,bool after=true){
        if(!id||blocked(id)||within(folder,id)||within(target,id))return false;
        if(folder&&(get(folder).kind!=FolderLayer||blocked(folder)))return false;
        if(target&&parentOf(target)!=folder)return false;
        const int delta=(folder?depth(folder)+1:0)-depth(id);
        std::vector<Layer> block,rest;
        for(const auto &l:layers){
            if(within(l.id,id)){
                if(depth(l.id)+delta>32)return false;
                block.push_back(l);
            }else rest.push_back(l);
        }
        if(block.empty())return false;
        auto at=rest.end();
        if(target){
            at=std::find_if(rest.begin(),rest.end(),[&](const Layer &l){return after?l.id==target:within(l.id,target);});
            if(at==rest.end())return false;
            if(after)++at;
        }else if(folder)at=std::find_if(rest.begin(),rest.end(),[&](const Layer &l){return l.id==folder;});
        rest.insert(at,block.begin(),block.end());
        layers=std::move(rest);restore();setParent(id,folder);collapsed.erase(folder);active=id;
        return true;
    }
    bool moveLayer(int id,int target){
        if(id==target)return false;
        if(get(target).kind==FolderLayer)return relocate(id,target);
        auto first=std::find_if(layers.begin(),layers.end(),[&](const Layer &l){return l.id==id||l.id==target;});
        return relocate(id,parentOf(target),target,first!=layers.end()&&first->id==id);
    }
    int sibling(int id,int direction)const{
        int last=0;
        for(const auto &l:layers)if(parentOf(l.id)==parentOf(id)){
            if(direction<0&&l.id==id)return last;
            if(direction>0&&last==id)return l.id;
            last=l.id;
        }
        return 0;
    }
    void erase(){
        if(layers.size()<=1)return;
        const int old=active,folder=parentOf(old);
        for(const auto &l:layers)if(parentOf(l.id)==old)setParent(l.id,folder);
        parents.erase(old);collapsed.erase(old);adjustments.erase(old);tones.erase(old);
        Document::erase();
    }
    std::map<int,int> copyBranch(){
        std::map<int,int> ids;
        for(const auto &l:layers)if(within(l.id,active))ids.emplace(l.id,next+int(ids.size()));
        if(ids.empty()||!canAdd(ids.size()))return {};
        restore();
        std::vector<Layer> copies;
        for(auto l:layers)if(ids.count(l.id)){
            const int old=l.id,p=parentOf(old);
            l.id=ids.at(old);
            if(old==active)l.name=l.name.substr(0,72)+L" cópia";
            setParent(l.id,ids.count(p)?ids.at(p):p);
            if(tones.count(old))tones[l.id]=tones.at(old);
            if(adjustments.count(old))adjustments[l.id]=adjustments.at(old);
            if(collapsed.count(old))collapsed.insert(l.id);
            copies.push_back(std::move(l));
        }
        auto at=std::find_if(layers.begin(),layers.end(),[&](const Layer &l){return l.id==active;});
        layers.insert(at+1,copies.begin(),copies.end());
        active=ids.at(active);next+=int(ids.size());return ids;
    }
    void toggleSolo(int id){
        if(solo==id){restore();return;}
        restore();
        for(const auto &l:layers)before[l.id]=l.visible;
        solo=id;
        for(auto &l:layers)l.visible=within(id,l.id)||(within(l.id,id)&&before.at(l.id));
    }
};
}
