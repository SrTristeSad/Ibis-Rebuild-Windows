// SPDX-License-Identifier: GPL-3.0-only
#ifndef KIS_STUDIO_ACTION_ADAPTER_H
#define KIS_STUDIO_ACTION_ADAPTER_H

#include <QList>
#include <QObject>
#include <QPointer>
#include <functional>

class QAction;
class KoSvgTextShape;
class KisKActionCollection;
class KisStudioCommandBinding;
class KisViewManager;

// Translates stable Studio command IDs into Krita's existing actions.
class KisStudioActionAdapter : public QObject
{
public:
    KisStudioActionAdapter(KisKActionCollection *collection, KisViewManager *view,
                           QObject *parent);

private:
    enum class Context { Document, WritableDocument, EditableTextLayer, PixelSelectionTransform, EditableFilterLayer, EditableAlphaLockLayer, EditableClipLayer, EditableClipGroup };

    bool allows(Context context) const;
    void bind(const char *id, const char *nativeId, const QString &label, Context context,
              std::function<void(QAction *)> dispatch = {});
    QList<KoSvgTextShape *> editableTextShapes() const;
    void activateTextTool(QAction *nativeAction, const QString &toolId, const QString &dialogTitle);
    void observeActiveLayer();
    void observeDocument();
    void refresh();
    void scheduleRefresh();

    KisKActionCollection *m_collection;
    QPointer<KisViewManager> m_view;
    QList<KisStudioCommandBinding *> m_bindings;
    bool m_refreshPending = false;
    QMetaObject::Connection m_readWriteConnection;
    QMetaObject::Connection m_nodeChangeConnection;
    QMetaObject::Connection m_shapeChangeConnection;
    QMetaObject::Connection m_shapeStructureConnection;
    QMetaObject::Connection m_shapeSelectionConnection;
};

#endif
