// SPDX-License-Identifier: GPL-3.0-only
#ifndef KIS_STUDIO_CONTEXT_MODEL_H
#define KIS_STUDIO_CONTEXT_MODEL_H

#include <QString>

// This is presentation policy only. Unknown/plugin tools retain the shared
// native options and layer controls; no tool is removed from the registry.
namespace KisStudioContextModel
{
enum class ToolContext : unsigned {
    None = 0,
    Brush = 1u << 0,
    ShapePaint = 1u << 1,
    Color = 1u << 2,
    Selection = 1u << 3,
    Transform = 1u << 4,
    Text = 1u << 5,
    Vector = 1u << 6,
    Guides = 1u << 7,
    Other = 1u << 8,
    Move = 1u << 9
};
constexpr unsigned mask(ToolContext context) { return static_cast<unsigned>(context); }
constexpr unsigned painting = mask(ToolContext::Brush) | mask(ToolContext::ShapePaint);
constexpr unsigned allTools = painting | mask(ToolContext::Color) | mask(ToolContext::Selection)
    | mask(ToolContext::Transform) | mask(ToolContext::Text) | mask(ToolContext::Vector)
    | mask(ToolContext::Guides) | mask(ToolContext::Other) | mask(ToolContext::Move);

inline bool shows(unsigned contexts, ToolContext context)
{
    return (contexts & mask(context)) != 0;
}

inline ToolContext classify(const QString &id, bool ownsCanvas)
{
    if (!ownsCanvas) return ToolContext::None;
    if (id == QStringLiteral("KritaShape/KisToolBrush")
        || id == QStringLiteral("KritaShape/KisToolMultiBrush")) return ToolContext::Brush;
    if (id == QStringLiteral("KritaShape/KisToolRectangle")
        || id == QStringLiteral("KritaShape/KisToolEllipse")
        || id == QStringLiteral("KritaShape/KisToolLine")
        || id == QStringLiteral("KisToolPath")
        || id == QStringLiteral("KisToolPencil")
        || id == QStringLiteral("KritaShape/KisToolDyna")) return ToolContext::ShapePaint;
    if (id == QStringLiteral("KritaFill/KisToolFill")
        || id == QStringLiteral("KritaFill/KisToolGradient")
        || id == QStringLiteral("KritaSelected/KisToolColorSampler")) return ToolContext::Color;
    if (id.startsWith(QStringLiteral("KisToolSelect"))) return ToolContext::Selection;
    if (id == QStringLiteral("KisToolTransform")) return ToolContext::Transform;
    if (id == QStringLiteral("KritaTransform/KisToolMove")) return ToolContext::Move;
    if (id == QStringLiteral("SvgTextTool")) return ToolContext::Text;
    if (id == QStringLiteral("InteractionTool")) return ToolContext::Vector;
    if (id == QStringLiteral("KisAssistantTool")
        || id == QStringLiteral("KritaShape/KisToolMeasure")) return ToolContext::Guides;
    return ToolContext::Other;
}
}

#endif
