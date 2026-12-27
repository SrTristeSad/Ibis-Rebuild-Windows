// SPDX-License-Identifier: GPL-3.0-only
#include "KisStudioContextModel.h"
#include "KisStudioCommandBinding.h"

#include <QApplication>
#include <QAction>
#include <cassert>

using namespace KisStudioContextModel;

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    const auto is = [](const char *tool, ToolContext expected) {
        assert(classify(QString::fromLatin1(tool), true) == expected);
    };
    is("KritaShape/KisToolBrush", ToolContext::Brush);
    is("KritaShape/KisToolMultiBrush", ToolContext::Brush);
    is("KritaShape/KisToolRectangle", ToolContext::ShapePaint);
    is("KritaShape/KisToolLine", ToolContext::ShapePaint);
    is("KritaFill/KisToolFill", ToolContext::Color);
    is("KritaFill/KisToolGradient", ToolContext::Color);
    is("KritaSelected/KisToolColorSampler", ToolContext::Color);
    is("KisToolSelectRectangular", ToolContext::Selection);
    is("KisToolSelectContiguous", ToolContext::Selection);
    is("KisToolTransform", ToolContext::Transform);
    is("KritaTransform/KisToolMove", ToolContext::Move);
    is("SvgTextTool", ToolContext::Text);
    is("InteractionTool", ToolContext::Vector);
    is("KisAssistantTool", ToolContext::Guides);
    is("KritaShape/KisToolMeasure", ToolContext::Guides);
    is("ThirdPartyUnknownTool", ToolContext::Other);
    assert(classify(QStringLiteral("SvgTextTool"), false) == ToolContext::None);
    assert(shows(allTools, ToolContext::Other));
    assert(!shows(allTools, ToolContext::None));
    assert(shows(painting, ToolContext::Brush));
    assert(!shows(painting, ToolContext::Text));

    QAction native(QStringLiteral("Original action"));
    native.setCheckable(true);
    QAction originalMenu(QStringLiteral("Original menu shortcut"));
    int invocations = 0;
    QObject::connect(&native, &QAction::triggered, &app, [&] { ++invocations; });

    ToolContext context = ToolContext::Brush;
    KisStudioCommandBinding proxy(&native, QStringLiteral("Context action"), [&] {
        return shows(painting, context);
    });
    const auto update = [&] {
        proxy.action()->setVisible(shows(painting, context));
        proxy.refresh();
    };
    update();
    assert(proxy.action()->isVisible());
    proxy.action()->trigger();
    assert(invocations == 1 && proxy.action()->isChecked() && native.isChecked());
    // The context may change before a queued click is delivered. Guard it
    // even before visibility/state has been refreshed.
    context = ToolContext::Text;
    proxy.action()->trigger();
    assert(invocations == 1);
    update();
    assert(!proxy.action()->isVisible() && !proxy.action()->isEnabled());
    assert(native.isVisible() && native.isEnabled() && originalMenu.isVisible());
    native.trigger();
    assert(invocations == 2 && !native.isChecked());
    context = ToolContext::Brush;
    update();
    assert(proxy.action()->isVisible() && proxy.action()->isEnabled() && !proxy.action()->isChecked());
    native.setEnabled(false);
    assert(!proxy.action()->isEnabled());
    return 0;
}
