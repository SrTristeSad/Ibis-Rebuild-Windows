// SPDX-License-Identifier: GPL-3.0-only
#ifndef KIS_STUDIO_TEXT_LAYER_INFO_H
#define KIS_STUDIO_TEXT_LAYER_INFO_H

#include <QString>
#include <QVariant>

// Presentation-only summary. Never changes the layer type, name or pixels.
struct KisStudioTextLayerInfo
{
    int textCount = 0;
    int directTextCount = 0;
    int otherCount = 0;
    QString preview;

    void addText(bool direct, const QString &content = QString())
    {
        ++textCount;
        if (direct) ++directTextCount;
        if (preview.isEmpty()) {
            const QString simplified = content.simplified();
            if (simplified.size() > 80) {
                // Avoid cutting a UTF-16 surrogate pair in half.
                const int end = simplified.at(79).isHighSurrogate() ? 79 : 80;
                preview = simplified.left(end) + QStringLiteral("…");
            } else {
                preview = simplified;
            }
        }
    }

    QVariantMap properties() const
    {
        return {{QStringLiteral("textCount"), textCount},
                {QStringLiteral("directTextCount"), directTextCount},
                {QStringLiteral("otherCount"), otherCount}};
    }
};
#endif
