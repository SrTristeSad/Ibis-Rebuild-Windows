// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QBuffer>
#include <QCryptographicHash>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStringList>
#include <QTemporaryFile>
#include <QtEndian>

namespace rebuild {
// Small projects stay plain JSON. Large projects store the same metadata
// after independently checked PNG ranges. No image needs a base64 copy.
class ProjectArchive {
    QFile &file;
    qint64 imageEnd=0;
    static constexpr qint64 Header=8,Footer=40;
    static constexpr qint64 MaxJson=256ll*1024*1024;
    static constexpr qint64 MaxImage=320ll*1024*1024;
    static QByteArray hash(const QByteArray &data){
        return QCryptographicHash::hash(data,QCryptographicHash::Sha256);
    }
    bool append(const QByteArray &data){
        return !data.isEmpty()&&file.pos()<=MaxBytes-data.size()&&file.write(data)==data.size();
    }
public:
    static constexpr qint64 MaxBytes=1024ll*1024*1024;
    explicit ProjectArchive(QFile &device):file(device){}
    bool begin(){return file.pos()==0&&append("PAINTA01");}
    QString put(const QImage &image){
        if(image.isNull())return {};
        QByteArray png;
        QBuffer buffer(&png);
        if(!buffer.open(QIODevice::WriteOnly)||!image.save(&buffer,"PNG")||png.size()>MaxImage)return {};
        const auto offset=file.pos();
        if(!append(png))return {};
        return QStringLiteral("png:%1:%2:%3").arg(offset).arg(png.size()).arg(QString::fromLatin1(hash(png).toHex()));
    }
    bool finish(const QJsonObject &manifest){
        if(manifest.isEmpty())return false;
        const auto json=QJsonDocument(manifest).toJson(QJsonDocument::Compact);
        QByteArray length(8,0);
        qToLittleEndian<quint64>(quint64(json.size()),length.data());
        return json.size()<=MaxJson&&append(json)&&append(length)&&append(hash(json))&&file.flush();
    }
    QJsonObject read(){
        imageEnd=0;
        const auto size=file.size();
        if(size<=0||size>MaxBytes||!file.seek(0))return {};
        QByteArray json;
        if(file.peek(Header)=="PAINTA01"){
            if(size<Header+Footer||!file.seek(size-Footer))return {};
            const auto footer=file.read(Footer);
            if(footer.size()!=Footer)return {};
            const auto length=qFromLittleEndian<quint64>(footer.constData());
            if(!length||length>MaxJson||length>quint64(size-Header-Footer))return {};
            imageEnd=size-Footer-qint64(length);
            if(!file.seek(imageEnd))return {};
            json=file.read(qint64(length));
            if(json.size()!=qint64(length)||hash(json)!=footer.mid(8))return {};
        }else{
            if(size>MaxJson)return {};
            json=file.readAll();
            if(json.size()!=size)return {};
        }
        return QJsonDocument::fromJson(json).object();
    }
    bool packed()const{return imageEnd!=0;}
    QByteArray png(const QString &ref){
        const auto parts=ref.split(':');
        if(parts.size()!=4||parts.at(0)!="png")return {};
        const auto offset=parts.at(1).toLongLong(),length=parts.at(2).toLongLong();
        if(offset<Header||length<=0||length>MaxImage||offset>imageEnd-length||!file.seek(offset))return {};
        auto data=file.read(length);
        if(data.size()!=length||hash(data).toHex()!=parts.at(3).toLatin1())return {};
        return data;
    }
    // Publish only after the application has decoded the staged file.
    static bool publish(QFile &staged,const QString &path){
        QSaveFile output(path);
        if(!staged.seek(0)||!output.open(QIODevice::WriteOnly))return false;
        qint64 remaining=staged.size();
        while(remaining>0){
            const auto part=staged.read(1024*1024);
            if(part.isEmpty()||output.write(part)!=part.size())return false;
            remaining-=part.size();
        }
        return output.commit();
    }
};
}
