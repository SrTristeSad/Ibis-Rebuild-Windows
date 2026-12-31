// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/ProjectArchive.h>
#include <rebuild/PaintLimits.h>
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
#include <utility>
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
            const auto prior=entry.toObject().value("previous").toString();
            if(validKey(prior))result.insert(prior);
        }
        return result;
    }
    QMap<int,QJsonObject> records;
    QSet<int> missing,recovered;
    bool preserveObjects=false;
    static QByteArray encode(const QJsonArray &items){
        const auto checksum=digest(QJsonDocument(items).toJson(QJsonDocument::Compact));
        return QJsonDocument(QJsonObject{{"format","PaintInterface-gallery-2"},
            {"items",items},{"checksum",checksum}}).toJson(QJsonDocument::Compact);
    }
    static QString fileKey(QFile &file){
        if(file.size()<=0||file.size()>ProjectArchive::MaxBytes||!file.seek(0))return {};
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if(!hash.addData(&file)||file.pos()!=file.size())return {};
        return QString::fromLatin1(hash.result().toHex());
    }
    template<class Visit>
    bool visitObject(const QString &key,Visit &visit)const{
        if(!validKey(key))return false;
        QFile file(objectPath(key));
        if(!file.open(QIODevice::ReadOnly)||fileKey(file)!=key)return false;
        ProjectArchive archive(file);
        const auto data=archive.read();
        return !data.isEmpty()&&visit(data,archive.packed()?&archive:nullptr);
    }
    static bool parse(const QByteArray &bytes,QJsonArray &items,bool &legacy){
        const auto index=QJsonDocument::fromJson(bytes).object();
        const auto format=index.value("format").toString();
        if(!index.value("items").isArray()||
           (format!="PaintInterface-gallery-1"&&format!="PaintInterface-gallery-2"))return false;
        legacy=format=="PaintInterface-gallery-1";
        items=index.value("items").toArray();
        if(items.size()>paintLimits::galleryItems)return false;
        if(format=="PaintInterface-gallery-2"&&
           index.value("checksum").toString()!=digest(QJsonDocument(items).toJson(QJsonDocument::Compact)))return false;
        QSet<int> seen,folders;
        QMap<int,int> parents;
        for(auto entry:items){
            const auto item=entry.toObject();
            const int id=item.value("id").toInt(),parent=item.value("parent").toInt(-1);
            if(id<=0||id>paintLimits::maxGalleryId||parent<0||seen.contains(id))return false;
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
        return true;
    }
public:
    enum Result { Opened,Recovered,Blocked };
    const QSet<int> &unavailable()const{return missing;}
    const QSet<int> &restored()const{return recovered;}
    bool contains(int id)const{return records.contains(id);}
    template<class Visit>
    bool load(int id,Visit visit)const{
        if(missing.contains(id)||!records.contains(id))return false;
        const auto item=records.value(id);
        if(item.contains("project"))return visit(item.value("project").toObject(),nullptr);
        return visitObject(item.value("object").toString(),visit);
    }
    // Resolve each artwork independently. Never replace a newer, healthy
    // sibling or change folder order just because one object failed.
    template<class Restore,class Validate>
    Result open(const QString &file,Restore restore,Validate validate){
        ready=false;records.clear();missing.clear();recovered.clear();
        current.clear();preserveObjects=false;
        path=file;
        if(!QDir().mkpath(path+".works"))return Blocked;
        lock=std::make_unique<QLockFile>(path+".lock");
        lock->setStaleLockTime(0);
        if(!lock->tryLock())return Blocked;
        if(!QFile::exists(path)&&!QFile::exists(path+".bak")){
            ready=true;return Opened;
        }
        current=read(path);
        const auto previous=read(path+".bak");
        bool legacy=false,oldLegacy=false;
        QJsonArray entries,older;
        const bool fallback=!parse(current,entries,legacy);
        if(fallback){
            if(!parse(previous,entries,legacy))return Blocked;
            current=previous;
        }
        QMap<int,QJsonObject> alternate;
        if(!fallback&&parse(previous,older,oldLegacy)&&!oldLegacy)
            for(auto v:older){
                const auto row=v.toObject();
                if(!row.value("folder").toBool())alternate.insert(row.value("id").toInt(),row);
            }
        if(legacy&&!QFile::exists(path+".legacy")&&!write(path+".legacy",current))return Blocked;
        for(int i=0;i<entries.size();++i){
            auto item=entries.at(i).toObject();
            if(item.value("folder").toBool())continue;
            const int id=item.value("id").toInt();
            if(legacy){
                if(!validate(id,item.value("project").toObject(),nullptr))return Blocked;
            }else{
                item.remove("project");
                const auto old=alternate.value(id);
                const auto original=item.value("object").toString();
                QStringList keys{original,item.value("previous").toString(),
                                 old.value("object").toString(),old.value("previous").toString()};
                keys.removeDuplicates();
                auto accept=[&](const QJsonObject &data,ProjectArchive *archive){return validate(id,data,archive);};
                bool found=false;
                for(const auto &key:keys){
                    if(!visitObject(key,accept))continue;
                    found=true;
                    if(key!=original){
                        item["object"]=key;item.remove("previous");
                        recovered.insert(id);
                    }
                    break;
                }
                if(!found)missing.insert(id);
                entries[i]=item;
            }
            records.insert(id,item);
        }
        if(!restore(entries,[this](const QJsonObject &item){
            QJsonObject data;
            load(item.value("id").toInt(),[&](const QJsonObject &value,ProjectArchive *){data=value;return true;});
            return data;
        }))return Blocked;
        const bool damaged=fallback||!missing.isEmpty()||!recovered.isEmpty();
        if(damaged){
            // Keep evidence once per damaged index, including unresolved IDs.
            const auto raw=read(path);
            const auto copy=path+".damaged-"+digest(raw);
            if(QFile::exists(path)&&!QFile::exists(copy)&&!QFile::copy(path,copy))return Blocked;
            preserveObjects=true;
            if(!legacy)current=encode(entries);
        }
        ready=true;return damaged?Recovered:Opened;
    }
    template<class Restore>
    Result open(const QString &file,Restore restore){
        return open(file,restore,[](int,const QJsonObject &data,ProjectArchive *){return !data.isEmpty();});
    }
    enum class SaveFailure { Storage, Project, Unavailable };
    struct SaveReport {
        // Partial success is meaningful only after the atomic index commit.
        bool indexCommitted=false;
        QMap<int,SaveFailure> failed;
    };
private:
    template<class Write>
    bool stageObject(Write writeObject,QString &key,SaveFailure &failure){
        QTemporaryFile staged(path+".works/.saving-XXXXXX");
        failure=SaveFailure::Storage;
        if(!staged.open())return false;
        if(!writeObject(staged)){
            if(staged.error()==QFileDevice::NoError)failure=SaveFailure::Project;
            return false;
        }
        if(!staged.flush())return false;
        const auto candidate=fileKey(staged);
        if(!validKey(candidate))return false;
        const auto dest=objectPath(candidate);
        if(QFile::exists(dest)){
            QFile existing(dest);
            if(!existing.open(QIODevice::ReadOnly))return false;
            if(fileKey(existing)!=candidate){
                existing.close();
                if(!QFile::rename(dest,dest+".damaged-"+QUuid::createUuid().toString()))return false;
            }
        }
        if(!QFile::exists(dest)){
            staged.close();
            if(!staged.rename(dest))return false;
            staged.setAutoRemove(false);
        }
        key=candidate;
        return true;
    }
public:
    template<class Writer>
    bool saveFiles(const QJsonArray &items,Writer writer,const QSet<int> *dirty=nullptr,
                   SaveReport *report=nullptr){
        SaveReport local;
        auto &result=report?*report:local;
        result=SaveReport{};
        if(!ready||items.size()>paintLimits::galleryItems)return false;
        QMap<int,QJsonObject> saved;
        QJsonArray published;
        for(const auto &entry:items){
            auto item=entry.toObject();
            const int id=item.value("id").toInt();
            if(id<=0||id>paintLimits::maxGalleryId)return false;
            if(item.value("folder").toBool()){published.append(item);continue;}
            const auto old=records.value(id);
            const auto known=old.value("object").toString();
            auto prior=old.value("previous").toString();
            auto key=known;
            const bool changed=!dirty||dirty->contains(id);
            const bool legacy=old.contains("project");
            auto migrate=[&](QFile &file){
                const auto bytes=QJsonDocument(old.value("project").toObject()).toJson(QJsonDocument::Compact);
                return bytes.size()<=limit&&file.write(bytes)==bytes.size();
            };
            SaveFailure failure=SaveFailure::Storage;
            if(missing.contains(id)){
                if(changed)result.failed.insert(id,SaveFailure::Unavailable);
            }else if(changed||!validKey(known)){
                const bool ok=stageObject([&](QFile &file){
                    return !changed&&legacy?migrate(file):writer(id,file);
                },key,failure);
                if(!ok){
                    result.failed.insert(id,failure);
                    // An existing entry keeps its last object and backup. A new
                    // work stays pending in RAM; never publish a dangling ID.
                    if(legacy){
                        if(!changed||!stageObject(migrate,key,failure))return false;
                    }else if(!validKey(known))continue;
                }else if(validKey(known)&&known!=key)prior=known;
            }
            item["object"]=key;
            if(validKey(prior)&&prior!=key)item["previous"]=prior;
            published.append(item);saved.insert(id,item);
        }
        const auto next=encode(published);
        if(next!=current||read(path)!=current){
            const auto previous=read(path+".bak");
            const auto backup=current.isEmpty()?next:current;
            if(!write(path+".bak",backup)||!write(path,next))return false;
            if(!preserveObjects){
                const auto expired=references(previous)-references(backup)-references(next);
                for(const auto &key:expired)QFile::remove(objectPath(key));
            }
            preserveObjects=false;
        }
        current=next;records=std::move(saved);
        result.indexCommitted=true;
        return result.failed.isEmpty();
    }
    template<class Project>
    bool save(QJsonArray items,Project project,const QSet<int> *dirty=nullptr){
        return saveFiles(items,[&](int id,QFile &file){
            const auto data=project(id);
            if(data.isEmpty())return false;
            const auto bytes=QJsonDocument(data).toJson(QJsonDocument::Compact);
            return bytes.size()<=limit&&file.write(bytes)==bytes.size();
        },dirty);
    }
};
}
