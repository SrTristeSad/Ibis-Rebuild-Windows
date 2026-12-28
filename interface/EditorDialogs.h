// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/Document.h>
#include <optional>
#include <functional>
class QWidget;
namespace editor {
// UI-only choice: the adapter still receives precisely the selected pixels.
std::optional<QSize> chooseCanvasSize(QWidget *parent);
bool exportDrawing(QWidget *parent,const rebuild::Document &document,const QString &suggestedName={});
std::optional<rebuild::FilterRequest> chooseFilter(QWidget *parent,rebuild::Document &doc,
                                        const std::function<void(const QImage&)> &preview);
std::optional<rebuild::GuideSettings> editGuide(QWidget *parent,QSize size,rebuild::GuideSettings guide);
std::optional<rebuild::SymmetrySettings> editSymmetry(QWidget *parent,QSize size,rebuild::SymmetrySettings symmetry);
}
