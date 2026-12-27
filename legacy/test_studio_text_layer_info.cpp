// SPDX-License-Identifier: GPL-3.0-only
#include "KisStudioTextLayerInfo.h"
#include <cstdlib>
#include <iostream>

#define CHECK(condition) do { if (!(condition)) { \
    std::cerr << "Failed at line " << __LINE__ << ": " << #condition << '\n'; \
    return EXIT_FAILURE; } } while (false)

int main()
{
    // Empty vector layer, then a text object with an empty payload.
    KisStudioTextLayerInfo info;
    CHECK(info.properties().value("textCount").toInt() == 0);
    info.addText(true);
    CHECK(info.textCount == 1 && info.directTextCount == 1 && info.preview.isEmpty());

    // Nested text is counted, but not exposed as a direct-edit target.
    info.addText(false, QStringLiteral("  Hello \n  world  "));
    CHECK(info.textCount == 2 && info.directTextCount == 1);
    CHECK(info.preview == QStringLiteral("Hello world"));
    info.addText(true, QStringLiteral("other text"));
    CHECK(info.preview == QStringLiteral("Hello world"));
    ++info.otherCount;
    CHECK(info.properties().value("otherCount").toInt() == 1);

    // Preview is bounded even if a non-BMP character crosses the boundary.
    KisStudioTextLayerInfo longText;
    const QString word = QString(79, QLatin1Char('x')) + QStringLiteral("😀 more");
    longText.addText(false, word);
    CHECK(longText.preview == QString(79, QLatin1Char('x')) + QStringLiteral("…"));
    CHECK(longText.directTextCount == 0);
    std::cout << "OK: layer text counts, nested/mixed content, first preview and Unicode-safe truncation.\n";
    return EXIT_SUCCESS;
}
