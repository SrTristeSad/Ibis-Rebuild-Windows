// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/Document.h>
namespace rebuild::imageio {
struct RasterLayer {
    QString name;
    QImage pixels;
    QRect area;
    int opacity=255;
    QString blend=QStringLiteral("normal");
    bool visible=true;
    bool alphaLocked=false;
    bool clipping=false;
};
struct RasterDocument {
    QSize size;
    QVector<RasterLayer> layers; // bottom to top
};
bool read(const QString &path,const ImageImportOptions &options,RasterDocument &document,
          QString *error,QStringList *warnings);
bool write(const QString &path,const ImageExportOptions &options,const QImage &projection,
           const QVector<RasterLayer> &layers,QString *error);
}
