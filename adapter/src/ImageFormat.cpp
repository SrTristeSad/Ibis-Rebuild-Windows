// SPDX-License-Identifier: GPL-3.0-only
#include "ImageFormat.h"
#include "ProjectFormat.h"
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QBuffer>
#include <QDataStream>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>
#include <QColorSpace>
#include <psd.h>
#include <compression.h>
#include <webp/decode.h>
#include <webp/encode.h>
#include <zlib.h>

namespace rebuild::imageio {
namespace {
using project::fail;
constexpr qint64 MaxPixels=512LL*1024*1024;
bool validSize(const QSize &s) {
    return s.width()>0 && s.height()>0 && s.width()<=8192 && s.height()<=8192;
}
void warn(QStringList *warnings,const QString &message) {
    if (warnings && !warnings->contains(message)) warnings->append(message);
}
struct Reader {
    QIODevice &file;
    QDataStream stream;
    qint64 end;
    bool ok=true;
    Reader(QIODevice &f,qint64 limit):file(f),stream(&f),end(limit) {}
    template<class T> T number() {
        T value{};
        if (end-file.pos()<qint64(sizeof(T))) { ok=false; return value; }
        stream>>value; ok=ok && stream.status()==QDataStream::Ok; return value;
    }
    QByteArray bytes(qint64 n) {
        if (n<0 || n>end-file.pos()) {ok=false;return {};}
        auto b=file.read(n); ok=ok && b.size()==n; return b;
    }
    bool skip(qint64 n) {
        if (n<0 || n>end-file.pos() || !file.seek(file.pos()+n)) ok=false;
        return ok;
    }
    bool seek(qint64 p) {
        if (p<0 || p>end || !file.seek(p)) ok=false;
        return ok;
    }
};
bool packBitsValid(const QByteArray &data,int width) {
    int i=0,produced=0;
    while (i<data.size()) {
        const int code=qint8(data[i++]);
        if (code==-128) continue;
        if (produced==width) return false;
        const int n=code>=0 ? code+1 : 1-code;
        const int consumed=code>=0 ? n : 1;
        if (consumed>data.size()-i || n>width-produced) return false;
        i+=consumed; produced+=n;
    }
    return produced==width;
}
bool readPlane(Reader &r,int w,int h,quint16 compression,QByteArray &plane) {
    const qint64 count=qint64(w)*h;
    if (count==0) {plane.clear();return compression<=3 && r.ok;}
    if (compression==0) {plane=r.bytes(count);return r.ok;}
    if (compression==1) {
        QVector<quint16> lengths;
        lengths.reserve(h);
        for (int y=0;y<h;++y) lengths.append(r.number<quint16>());
        plane.reserve(count);
        for (int y=0;y<h;++y) {
            const auto row=r.bytes(lengths[y]);
            if (!r.ok || !packBitsValid(row,w)) return false;
            const auto unpacked=Compression::uncompress(w,row,RLE);
            if (unpacked.size()!=w) return false;
            plane.append(unpacked);
        }
        return r.ok;
    }
    if (compression==2 || compression==3) {
        const auto packed=r.bytes(r.end-r.file.pos());
        if (!r.ok) return false;
        plane.resize(count);
        uLongf out=uLongf(count); uLong in=uLong(packed.size());
        if (uncompress2(reinterpret_cast<Bytef*>(plane.data()),&out,
                reinterpret_cast<const Bytef*>(packed.constData()),&in)!=Z_OK ||
            out!=uLongf(count) || in!=uLong(packed.size())) return false;
        if (compression==3)
            for (int y=0;y<h;++y)
                for (int x=1;x<w;++x) {
                    const qsizetype i=qsizetype(y)*w+x;
                    plane[i]=char(quint8(plane.at(i))+quint8(plane.at(i-1)));
                }
        return true;
    }
    return false;
}
QImage combine(const QVector<QByteArray> &planes,int w,int h) {
    if (!w || !h) return {};
    QImage result(w,h,QImage::Format_ARGB32);
    if (result.isNull()) return {};
    for (int y=0;y<h;++y) {
        auto *row=reinterpret_cast<QRgb*>(result.scanLine(y));
        for (int x=0;x<w;++x) {
            const qsizetype i=qsizetype(y)*w+x;
            row[x]=qRgba(quint8(planes[0].at(i)),quint8(planes[1].at(i)),
                         quint8(planes[2].at(i)),planes[3].isEmpty()?255:quint8(planes[3].at(i)));
        }
    }
    return result;
}
struct PsdRecord {
    RasterLayer layer;
    QVector<QPair<int,quint32>> channels;
};
bool readMerged(Reader &r,int channels,const QSize &size,RasterDocument &document,QString *error) {
    const int w=size.width(),h=size.height();
    const quint16 compression=r.number<quint16>();
    QVector<QByteArray> planes(4);
    if (compression==1) {
        QVector<quint16> lengths;
        lengths.reserve(channels*h);
        for (int i=0;i<channels*h;++i) lengths.append(r.number<quint16>());
        for (int c=0;c<channels;++c) {
            QByteArray plane; plane.reserve(qint64(w)*h);
            for (int y=0;y<h;++y) {
                const auto packed=r.bytes(lengths[c*h+y]);
                if (!r.ok || !packBitsValid(packed,w)) return fail(error,"Invalid PSD composite RLE.");
                const auto row=Compression::uncompress(w,packed,RLE);
                if (row.size()!=w) return fail(error,"Invalid PSD composite row.");
                plane.append(row);
            }
            planes[c]=plane;
        }
    } else if (compression==0) {
        for (int c=0;c<channels;++c) planes[c]=r.bytes(qint64(w)*h);
    } else {
        return fail(error,"Merged PSD supports raw and RLE compression.");
    }
    if (!r.ok) return fail(error,"Truncated PSD composite.");
    RasterLayer layer; layer.name="Background"; layer.blend=psd_blendmode_to_composite_op("norm");
    layer.area=QRect(QPoint(),size); layer.pixels=combine(planes,w,h);
    if (layer.pixels.isNull()) return fail(error,"Could not allocate PSD composite.");
    document.layers.append(layer); return true;
}
bool readPsd(QFile &file,const ImageImportOptions &options,RasterDocument &document,
             QString *error,QStringList *warnings) {
    Reader r(file,file.size());
    if (r.bytes(4)!="8BPS" || r.number<quint16>()!=1)
        return fail(error,"Only PSD version 1 is supported (not PSB).");
    r.skip(6);
    const int channels=r.number<quint16>();
    const auto h=r.number<quint32>(),w=r.number<quint32>();
    const auto depth=r.number<quint16>(),mode=r.number<quint16>();
    if (!r.ok || w>8192 || h>8192 || !w || !h || channels<3 || channels>4 || depth!=8 || mode!=3)
        return fail(error,"PSD must be RGB8, 3 or 4 channels, and at most 8192 pixels per axis.");
    document.size=QSize(int(w),int(h));
    r.skip(r.number<quint32>()); // color mode
    r.skip(r.number<quint32>()); // resources
    const auto sectionLength=r.number<quint32>();
    const qint64 sectionEnd=file.pos()+sectionLength;
    if (!r.ok || sectionEnd>file.size()) return fail(error,"Damaged PSD section.");
    if (options.mergedPsd || sectionLength==0) {
        if (!r.seek(sectionEnd)) return fail(error,"Invalid PSD composite offset.");
        if (options.mergedPsd) warn(warnings,"PSD imported as a single merged image.");
        return readMerged(r,channels,document.size,document,error);
    }
    Reader section(file,sectionEnd);
    const auto infoLength=section.number<quint32>();
    const qint64 infoEnd=file.pos()+infoLength;
    if (!section.ok || infoEnd>sectionEnd) return fail(error,"Damaged PSD layer section.");
    if (!infoLength) {r.seek(sectionEnd);return readMerged(r,channels,document.size,document,error);}
    Reader info(file,infoEnd);
    const int layerCount=qAbs(int(info.number<qint16>()));
    if (layerCount==0) {r.seek(sectionEnd);return readMerged(r,channels,document.size,document,error);}
    if (!info.ok || layerCount>256) return fail(error,"PSD layer count exceeds the limit.");
    QVector<PsdRecord> records;
    qint64 total=0;
    for (int i=0;i<layerCount;++i) {
        PsdRecord record;
        const qint32 top=info.number<qint32>(),left=info.number<qint32>(),bottom=info.number<qint32>(),right=info.number<qint32>();
        const qint64 rw=qint64(right)-left,rh=qint64(bottom)-top;
        if (rw<0 || rh<0 || rw>8192 || rh>8192 || qAbs(qint64(left))>65536 || qAbs(qint64(top))>65536)
            return fail(error,"Invalid PSD layer dimensions.");
        record.layer.area=QRect(left,top,int(rw),int(rh));
        total+=rw*rh*4;
        if (total>MaxPixels) return fail(error,"PSD decoded pixels exceed 512 MiB.");
        const int count=info.number<quint16>();
        if (count<3 || count>4) return fail(error,"PSD masks, groups and special layers require merged import.");
        for (int c=0;c<count;++c) {
            const int id=info.number<qint16>(); const auto length=info.number<quint32>();
            if (id<-1 || id>2 || length<2) return fail(error,"Unsupported PSD channel.");
            for (const auto &existing:record.channels)
                if (existing.first==id) return fail(error,"Duplicate PSD channel.");
            record.channels.append({id,length});
        }
        if (info.bytes(4)!="8BIM") return fail(error,"Invalid PSD blend signature.");
        const auto key=QString::fromLatin1(info.bytes(4));
        record.layer.blend=psd_blendmode_to_composite_op(key);
        if (composite_op_to_psd_blendmode(record.layer.blend)!=key)
            return fail(error,"Unsupported PSD blend mode.");
        record.layer.opacity=info.number<quint8>();
        const auto clipping=info.number<quint8>(),flags=info.number<quint8>();
        info.skip(1);
        record.layer.clipping=clipping!=0;
        record.layer.visible=!(flags&2);
        record.layer.alphaLocked=flags&1;
        if ((flags&16) || clipping>1) return fail(error,"Unsupported PSD layer type.");
        const auto extraLength=info.number<quint32>();
        const qint64 extraEnd=file.pos()+extraLength;
        if (!info.ok || extraEnd>infoEnd) return fail(error,"Invalid PSD layer metadata.");
        Reader extra(file,extraEnd);
        const auto maskLength=extra.number<quint32>();
        if (maskLength) return fail(error,"PSD masks require merged import.");
        const auto rangesLength=extra.number<quint32>();
        extra.skip(rangesLength);
        if (rangesLength) warn(warnings,"PSD blend ranges are not applied by this adapter.");
        const auto nameLength=extra.number<quint8>();
        record.layer.name=QString::fromLatin1(extra.bytes(nameLength));
        extra.skip((4-(int(nameLength)+1)%4)%4);
        while (extra.ok && extraEnd-file.pos()>=12) {
            const auto signature=extra.bytes(4),tag=extra.bytes(4);
            const auto length=extra.number<quint32>();
            const qint64 next=file.pos()+length+(length%2);
            if (signature!="8BIM" || next>extraEnd) return fail(error,"Invalid PSD tagged block.");
            if (tag=="luni") {
                Reader unicode(file,file.pos()+length);
                const auto n=unicode.number<quint32>();
                if (n>4096 || qint64(n)*2>unicode.end-file.pos()) return fail(error,"Invalid PSD Unicode name.");
                QString name;
                for (quint32 j=0;j<n;++j) name.append(QChar(unicode.number<quint16>()));
                if (!unicode.ok) return fail(error,"Truncated PSD Unicode name.");
                record.layer.name=name.left(project::MaxLayerName);
            } else if (tag=="TySh" || tag=="Txt2") {
                warn(warnings,"PSD text imported as raster pixels.");
            } else if (tag!="lyid" && tag!="lspf" && tag!="lnsr" && tag!="fxrp" && tag!="shmd") {
                return fail(error,"Unsupported PSD layer metadata; use merged import.");
            }
            extra.seek(next);
        }
        if (!extra.ok || !info.seek(extraEnd)) return fail(error,"Truncated PSD layer metadata.");
        if (record.layer.name.trimmed().isEmpty()) record.layer.name="Layer";
        records.append(record);
    }
    for (auto &record:records) {
        QVector<QByteArray> planes(4);
        const int rw=record.layer.area.width(),rh=record.layer.area.height();
        for (const auto &channel:record.channels) {
            const qint64 end=file.pos()+channel.second;
            if (end>infoEnd) return fail(error,"Truncated PSD channel.");
            Reader data(file,end);
            const auto compression=data.number<quint16>();
            const int index=channel.first==-1?3:channel.first;
            if (!readPlane(data,rw,rh,compression,planes[index]) || !data.ok ||
                !data.seek(end)) return fail(error,"Invalid PSD channel compression or pixels.");
        }
        if (rw && rh) {
            for (int c=0;c<3;++c) if (planes[c].size()!=qint64(rw)*rh)
                return fail(error,"Missing PSD color channel.");
            record.layer.pixels=combine(planes,rw,rh);
            if (record.layer.pixels.isNull()) return fail(error,"Could not allocate PSD layer.");
        }
        if (record.layer.clipping) warn(warnings,"PSD clipping is mapped to Krita alpha inheritance; results may differ.");
        document.layers.prepend(record.layer);
    }
    if (!section.seek(infoEnd)) return fail(error,"Invalid PSD layer section end.");
    if (sectionEnd-file.pos()>=4 && section.number<quint32>()!=0)
        return fail(error,"PSD global masks require merged import.");
    return true;
}
bool writeRaw(QDataStream &out,const QByteArray &bytes) {
    return out.writeRawData(bytes.constData(),int(bytes.size()))==bytes.size();
}
bool writePlane(QDataStream &out,const QImage &image,int c) {
    QByteArray row(image.width(),Qt::Uninitialized);
    for (int y=0;y<image.height();++y) {
        const auto *pixels=reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x=0;x<image.width();++x)
            row[x]=char(c==0?qRed(pixels[x]):c==1?qGreen(pixels[x]):c==2?qBlue(pixels[x]):qAlpha(pixels[x]));
        if (!writeRaw(out,row)) return false;
    }
    return true;
}
bool writePsd(QIODevice &file,const QImage &projection,const QVector<RasterLayer> &layers,QString *error) {
    if (layers.isEmpty() || layers.size()>256) return fail(error,"PSD layer count exceeds the limit.");
    QByteArray records;
    QDataStream rec(&records,QIODevice::WriteOnly);
    qint64 dataLength=0;
    for (int i=layers.size()-1;i>=0;--i) {
        const auto &l=layers[i]; const QRect a=l.area;
        const qint64 count=qint64(a.width())*a.height();
        dataLength+=4*(count+2);
        if (dataLength>MaxPixels) return fail(error,"PSD pixels exceed the format limit.");
        rec<<qint32(a.y())<<qint32(a.x())<<qint32(a.y()+a.height())<<qint32(a.x()+a.width())<<quint16(4);
        for (int id:{-1,0,1,2}) rec<<qint16(id)<<quint32(count+2);
        if (!writeRaw(rec,"8BIM") || !writeRaw(rec,composite_op_to_psd_blendmode(l.blend).toLatin1()))
            return fail(error,"Could not write PSD blend mode.");
        rec<<quint8(l.opacity)<<quint8(l.clipping?1:0)<<quint8((l.visible?0:2)|(l.alphaLocked?1:0))<<quint8(0);
        QByteArray extra; QDataStream e(&extra,QIODevice::WriteOnly);
        e<<quint32(0)<<quint32(0); // mask and blend ranges
        const auto name=l.name.toLatin1().left(255);
        e<<quint8(name.size()); writeRaw(e,name);
        writeRaw(e,QByteArray((4-(int(name.size())+1)%4)%4,'\0'));
        const auto unicode=l.name.left(4096);
        writeRaw(e,"8BIMluni"); e<<quint32(4+2*unicode.size())<<quint32(unicode.size());
        for (QChar c:unicode) e<<quint16(c.unicode());
        rec<<quint32(extra.size()); writeRaw(rec,extra);
        if (e.status()!=QDataStream::Ok || rec.status()!=QDataStream::Ok)
            return fail(error,"Could not serialize PSD layer records.");
    }
    const qint64 infoLength=2+records.size()+dataLength;
    const qint64 padding=infoLength%2;
    if (infoLength+qint64(projection.width())*projection.height()*4+64>project::MaxFileBytes)
        return fail(error,"PSD output exceeds the file size limit.");
    QDataStream out(&file);
    writeRaw(out,"8BPS"); out<<quint16(1); writeRaw(out,QByteArray(6,'\0'));
    out<<quint16(4)<<quint32(projection.height())<<quint32(projection.width())<<quint16(8)<<quint16(3);
    out<<quint32(0)<<quint32(0); // color mode and resources
    out<<quint32(4+infoLength+padding+4)<<quint32(infoLength+padding)<<qint16(-layers.size());
    if (!writeRaw(out,records)) return fail(error,"Could not write PSD records.");
    for (int i=layers.size()-1;i>=0;--i)
        for (int c:{3,0,1,2}) {
            out<<quint16(0);
            if (!writePlane(out,layers[i].pixels,c)) return fail(error,"Could not write PSD pixels.");
        }
    if (padding) out<<quint8(0);
    out<<quint32(0)<<quint16(0); // global mask and merged compression
    for (int c=0;c<4;++c) if (!writePlane(out,projection,c)) return fail(error,"Could not write PSD composite.");
    return out.status()==QDataStream::Ok || fail(error,"Could not finish PSD.");
}
}
bool read(const QString &path,const ImageImportOptions &options,RasterDocument &document,
          QString *error,QStringList *warnings) {
    QFile file(path);
    if (path.trimmed().isEmpty() || !file.open(QIODevice::ReadOnly))
        return fail(error,"Could not open image: "+file.errorString());
    if (file.size()>project::MaxFileBytes) return fail(error,"Image file is too large.");
    const auto magic=file.peek(12);
    if (magic.startsWith("8BPS")) return readPsd(file,options,document,error,warnings);
    QImage image;
    if (magic.startsWith("RIFF") && magic.mid(8,4)=="WEBP") {
        const auto data=file.readAll(); WebPBitstreamFeatures features{};
        const auto *bytes=reinterpret_cast<const uint8_t*>(data.constData());
        if (WebPGetFeatures(bytes,size_t(data.size()),&features)!=VP8_STATUS_OK ||
            !validSize(QSize(features.width,features.height)) || features.has_animation)
            return fail(error,"Invalid, oversized or animated WebP.");
        image=QImage(features.width,features.height,QImage::Format_RGBA8888);
        if (image.isNull() || !WebPDecodeRGBAInto(bytes,size_t(data.size()),image.bits(),
                size_t(image.sizeInBytes()),image.bytesPerLine())) return fail(error,"WebP decode failed.");
    } else {
        QImageReader reader(&file);
        reader.setDecideFormatFromContent(true);
        const auto format=reader.format().toLower();
        if (format!="png" && format!="jpeg" && format!="jpg")
            return fail(error,"Unsupported image format.");
        if (!validSize(reader.size())) return fail(error,"Invalid or oversized image dimensions.");
        reader.setAutoTransform(true);
        image=reader.read();
        if (image.isNull()) return fail(error,reader.errorString());
        if (image.colorSpace().isValid() && image.colorSpace()!=QColorSpace(QColorSpace::SRgb))
            image.convertToColorSpace(QColorSpace(QColorSpace::SRgb));
    }
    if (!validSize(image.size())) return fail(error,"Invalid image size.");
    document.size=image.size();
    RasterLayer layer; layer.name=QFileInfo(path).completeBaseName().left(project::MaxLayerName);
    if (layer.name.trimmed().isEmpty()) layer.name="Image";
    layer.pixels=image.convertToFormat(QImage::Format_ARGB32);
    layer.area=QRect(QPoint(),image.size()); layer.blend=psd_blendmode_to_composite_op("norm");
    document.layers.append(layer);
    return !layer.pixels.isNull() || fail(error,"Could not allocate image pixels.");
}
bool write(const QString &path,const ImageExportOptions &options,const QImage &projection,
           const QVector<RasterLayer> &layers,QString *error) {
    if (path.trimmed().isEmpty() || !validSize(projection.size()) || options.quality<0 || options.quality>100)
        return fail(error,"Invalid export path, image size or quality.");
    QSaveFile file(path); file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) return fail(error,file.errorString());
    if (options.format==ImageFormat::Psd) {
        if (!writePsd(file,projection.convertToFormat(QImage::Format_ARGB32),layers,error)) return false;
    } else if (options.format==ImageFormat::WebP) {
        const auto rgba=projection.convertToFormat(QImage::Format_RGBA8888);
        uint8_t *encoded=nullptr;
        const size_t size=options.losslessWebP ?
            WebPEncodeLosslessRGBA(rgba.constBits(),rgba.width(),rgba.height(),rgba.bytesPerLine(),&encoded) :
            WebPEncodeRGBA(rgba.constBits(),rgba.width(),rgba.height(),rgba.bytesPerLine(),float(options.quality),&encoded);
        const bool ok=size && file.write(reinterpret_cast<const char*>(encoded),qint64(size))==qint64(size);
        WebPFree(encoded);
        if (!ok) return fail(error,"WebP encode failed.");
    } else if (options.format==ImageFormat::Png || options.format==ImageFormat::Jpeg) {
        QImage image=projection;
        const bool jpeg=options.format==ImageFormat::Jpeg;
        if (jpeg) {
            if (!options.jpegBackground.isValid() || options.jpegBackground.alpha()!=255)
                return fail(error,"JPEG requires an opaque background.");
            image=QImage(projection.size(),QImage::Format_RGB32);
            image.fill(options.jpegBackground);
            QPainter painter(&image); painter.drawImage(0,0,projection);
        }
        QImageWriter writer(&file,jpeg?"jpeg":"png");
        if (jpeg) writer.setQuality(options.quality);
        if (!writer.write(image)) return fail(error,writer.errorString());
    } else return fail(error,"Invalid export format.");
    if (!file.commit()) return fail(error,file.errorString());
    return true;
}
}
