// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QImage>
#include <QVariantMap>

namespace rebuild::effects {
enum class Kind {
    Brightness, Curves, Hsl, Balance, Extract, Handwriting,
    Edges, Recolor, Mono, Dither, InvertChannel, GradientMap,
    Levels, Replace, Zoom, Motion, Spin, Lens,
    LargeSharpen, Frost, DoubleOutline, Stained, Wet, InnerGlow,
    InnerBevel, OuterBevel, Relief, HighRelief, ComicRelief, Drop,
    Outline, OuterGlow, Satin, Shadow, Extrude, Rays,
    Linear, Circle, Radial, SpeedRadial, SpeedLines, Clouds,
    QrCode, Watercolor, Background, Anime, Comic, Aberration,
    Glitch, Noise, Retro, Chrome, Bloom, Stars,
    Translucent, Crystal, Hex, Square, Triangle, Dots,
    HexDots, SquareDots, Expand, Fish, Sphere, Waves,
    Ripple, Swirl, Polar, Table, Frame, Rain,
};
QImage render(const QImage &source,Kind kind,const QVariantMap &settings,QString *error=nullptr);
// Empty on success. Layout constraints use document pixels even for thumbnails.
QString adjustmentError(Kind kind,const QVariantMap &settings,QSize documentSize);
QImage renderAdjustment(const QImage &projection,Kind kind,QVariantMap settings,
                        int opacity,QSize documentSize);
}
