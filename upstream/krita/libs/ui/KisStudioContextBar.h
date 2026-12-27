// SPDX-License-Identifier: GPL-3.0-only
#ifndef KIS_STUDIO_CONTEXT_BAR_H
#define KIS_STUDIO_CONTEXT_BAR_H

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <kis_types.h>
#include "KisStudioContextModel.h"

class QAction;
class QWidgetAction;
class KisCanvas2;
class KisCanvasResourceProvider;
class KisDoubleSliderSpinBox;
class KisKActionCollection;
class KisStudioCommandBinding;
class KisViewManager;

// The XMLGUI toolbar contains only our own presentation actions. Visibility
// changes never touch the native actions, original menus or dock visibility.
class KisStudioContextBar : public QObject
{
public:
    KisStudioContextBar(KisKActionCollection *collection, KisViewManager *view, QObject *parent);
    ~KisStudioContextBar() override;

private:
    using ToolContext = KisStudioContextModel::ToolContext;
    struct Item {
        KisStudioCommandBinding *binding;
        unsigned contexts;
    };

    bool eventFilter(QObject *watched, QEvent *event) override;
    void add(const char *id, QAction *source, const QString &label, unsigned contexts);
    ToolContext currentContext() const;
    KisCanvasResourceProvider *activeProvider() const;
    bool canEditBrush() const;
    bool sliderTargetCurrent() const;
    void observeCanvas();
    void scheduleRefresh();
    void refresh();
    void refreshBrush();
    void setBrushValue(bool size, qreal value);

    KisKActionCollection *m_collection;
    QPointer<KisViewManager> m_view;
    QList<Item> m_items;
    QList<QMetaObject::Connection> m_canvasConnections;
    QWidgetAction *m_brushAction = nullptr;
    QPointer<KisDoubleSliderSpinBox> m_size;
    QPointer<KisDoubleSliderSpinBox> m_opacity;
    QPointer<KisCanvas2> m_sliderCanvas;
    KisNodeSP m_sliderNode;
    QString m_sliderTool;
    bool m_ignoreSizeInput = false;
    bool m_ignoreOpacityInput = false;
    bool m_pending = false;
};

#endif
