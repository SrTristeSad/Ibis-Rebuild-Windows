// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QMap>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QSet>
#include <QUuid>
#include <memory>

namespace rebuild {
// Immutable projects first, atomic index last. The previous index continues
// to refer to its own files even if the process dies during a save.
class GalleryStore {
    QString path;
    std::unique_ptr<QLockFile> lock;
    QByteArray current;
    bool ready=false;
    static constexpr qint64 limit=256ll*1024*1024;
    static QByteArray read(const QString &file){
        QFile f(file);
        if(!f.open(QIODevice::ReadOnly)||f.size()>limit)return {};
        auto bytes=f.readAll();
        return bytes.size()==f.size()?bytes:QByteArray{};
    }
    static bool write(const QString &file,const QByteArray &bytes){
        QSaveFile f(file);
        return !bytes.isEmpty()&&bytes.size()<=limit&&f.open(QIODevice::WriteOnly)&&
               f.write(bytes)==bytes.size()&&f.commit();
    }
    static QString digest(const QByteArray &bytes){
        return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
    }
    static bool validKey(const QString &key){
        return key.size()==64&&QString::fromLatin1(QByteArray::fromHex(key.toLatin1()).toHex())==key;
    }
    QString objectPath(const QString &key)const{return path+".works/"+key+".paintproj";}
    static QSet<QString> references(const QByteArray &index){
        QSet<QString> result;
        for(auto entry:QJsonDocument::fromJson(index).object().value("items").toArray()){
            const auto key=entry.toObject().value("object").toString();
            if(validKey(key))result.insert(key);
        }
        return result;
    }
    template<class Restore>
    bool decode(const QByteArray &bytes,Restore &restore)const{
        const auto index=QJsonDocument::fromJson(bytes).object();
        const auto format=index.value("format").toString();
        if(!index.value("items").isArray()||
           (format!="PaintInterface-gallery-1"&&format!="PaintInterface-gallery-2"))return false;
        auto items=index.value("items").toArray();
        if(items.size()>10000)return false;
        if(format=="PaintInterface-gallery-2"&&
           index.value("checksum").toString()!=digest(QJsonDocument(items).toJson(QJsonDocument::Compact)))return false;
        QSet<int> seen,folders;
        QMap<int,int> parents;
        for(auto entry:items){
            const auto item=entry.toObject();
            const int id=item.value("id").toInt(),parent=item.value("parent").toInt(-1);
            if(id<=0||id>=10000000||parent<0||seen.contains(id))return false;
            seen.insert(id);parents[id]=parent;
            if(item.value("folder").toBool())folders.insert(id);
        }
        for(int id:seen){
            QSet<int> chain;
            for(int p=parents.value(id);p;p=parents.value(p)){
                if(!folders.contains(p)||chain.contains(p))return false;
                chain.insert(p);
            }
        }
        // Restore stages decoded projects and publishes them only after the
        // entire snapshot succeeds, including its last animation.
        return restore(items,[&](const QJsonObject &item)->QJsonObject{
            if(format=="PaintInterface-gallery-1")return item.value("project").toObject();
            const auto key=item.value("object").toString();
            if(!validKey(key))return {};
            const auto data=read(objectPath(key));
            if(data.isEmpty()||digest(data)!=key)return {};
            return QJsonDocument::fromJson(data).object();
        });
    }
public:
    enum Result { Opened,Recovered,Blocked };
    template<class Restore>
    Result open(const QString &file,Restore restore){
        path=file;
        if(!QDir().mkpath(path+".works"))return Blocked;
        lock=std::make_unique<QLockFile>(path+".lock");
        lock->setStaleLockTime(0);
        if(!lock->tryLock())return Blocked;
        if(!QFile::exists(path)&&!QFile::exists(path+".bak")){
            ready=true;return Opened;
        }
        current=read(path);
        if(decode(current,restore)){
            if(QJsonDocument::fromJson(current).object().value("format")=="PaintInterface-gallery-1"&&
               !QFile::exists(path+".legacy")&&!write(path+".legacy",current))return Blocked;
            ready=true;return Opened;
        }
        current=read(path+".bak");
        if(!decode(current,restore))return Blocked;
        if(QFile::exists(path)&&!QFile::copy(path,path+".damaged-"+QUuid::createUuid().toString()))return Blocked;
        ready=true;return Recovered;
    }
    template<class Project>
    bool save(QJsonArray items,Project project,const QSet<int> *dirty=nullptr){
        if(!ready||items.size()>10000)return false;
        QMap<int,QJsonObject> saved;
        if(dirty){
            const auto index=QJsonDocument::fromJson(current).object();
            for(auto v:index.value("items").toArray()){
                auto item=v.toObject();saved.insert(item.value("id").toInt(),item);
            }
        }
        for(int i=0;i<items.size();++i){
            auto item=items[i].toObject();
            if(item.value("folder").toBool())continue;
            const int id=item.value("id").toInt();
            const auto old=saved.value(id);
            const auto known=old.value("object").toString();
            if(dirty&&!dirty->contains(id)&&validKey(known)&&item.value("name")==old.value("name")&&
               QFile::exists(objectPath(known))){
                item["object"]=known;items[i]=item;continue;
            }
            const auto object=project(id);
            if(object.isEmpty())return false;
            const auto bytes=QJsonDocument(object).toJson(QJsonDocument::Compact);
            if(bytes.size()>limit)return false;
            const auto key=digest(bytes),file=objectPath(key);
            if(read(file)!=bytes&&!write(file,bytes))return false;
            item["object"]=key;items[i]=item;
        }
        const auto checksum=digest(QJsonDocument(items).toJson(QJsonDocument::Compact));
        const QJsonObject index{{"format","PaintInterface-gallery-2"},{"items",items},{"checksum",checksum}};
        const auto next=QJsonDocument(index).toJson(QJsonDocument::Compact);
        if(next==current&&read(path)==current)return true;
        const auto previous=read(path+".bak");
        const auto backup=current.isEmpty()?next:current;
        if(!write(path+".bak",backup)||!write(path,next))return false;
        current=next;
        const auto expired=references(previous)-references(backup)-references(next);
        for(const auto &key:expired)QFile::remove(objectPath(key));
        return true;
    }
};
}
