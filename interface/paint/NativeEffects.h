// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/Document.h>
#include <QVariantMap>

// Keys match the controls in the pinned Paint catalog. Reject unsupported
// variants explicitly so a different effect is never silently applied.
inline std::optional<rebuild::FilterRequest> paintEffect(
    const QString &name, const QString &prefix, const QVariantMap &options)
{
    auto value = [&](const QString &key, int initial) {
        return options.value(prefix + key, initial).toInt();
    };
    rebuild::FilterRequest request;
    const double radius = value("radius", 8);
    if (name == "Gaussiano") {
        request.id = "gaussian blur";
        request.parameters = {{"horizRadius", radius}, {"vertRadius", radius}};
    } else if (name == "Mosaico") {
        request.id = "pixelize";
        request.parameters = {{"pixelWidth", radius}, {"pixelHeight", radius}};
    } else if (name == "Escala de cinza") {
        request.id = "desaturate";
        request.intensity = value("strength", 50);
    } else if (name == "Posterizar") {
        request.id = "posterize";
        request.parameters["steps"] = value("levels", 5);
    } else if (name == "Inverter cores" && !value("channel", 0)) {
        request.id = "invert";
    } else if (name == "Preto e branco" && !value("method", 0)) {
        request.id = "threshold";
        request.parameters["threshold"] = value("threshold", 128);
    } else if (name == "Nitidez" && radius <= 50) {
        request.id = "unsharp";
        request.parameters["halfSize"] = radius;
        request.intensity = value("strength", 50);
    } else {
        return std::nullopt;
    }
    return request;
}
