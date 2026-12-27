// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/Document.h>
#include <QByteArray>
#include <QIODevice>

namespace rebuild::project {
constexpr qint64 MaxDecodedBytes = 512LL * 1024 * 1024;
constexpr qint64 MaxFileBytes = 600LL * 1024 * 1024;
constexpr int MaxLayers = 256;
constexpr int MaxVectorTexts = 128;
constexpr int MaxLayerName = 1024;
struct LayerRecord {
    Layer layer;
    int opacityByte = 255;
    QRect rect;
    QVector<VectorObjectSettings> vectorObjects;
};
struct Manifest {
    QSize size;
    int active = 0;
    QVector<LayerRecord> layers;
    GuideSettings guide;
    SymmetrySettings symmetry;
    bool selection = false;
};
bool fail(QString *error, const QString &message);
qint64 byteCount(const QRect &rect, int channels);
bool writeManifest(QIODevice &file, const Manifest &manifest, QString *error);
bool readManifest(QIODevice &file, Manifest &manifest, QString *error);
bool writePixels(QIODevice &file, const QByteArray &raw, QString *error);
bool readPixels(QIODevice &file, qint64 expected, QByteArray &raw, QString *error);
}
