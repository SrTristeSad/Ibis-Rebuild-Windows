/*
 *  SPDX-FileCopyrightText: 2009 Cyrille Berger <cberger@cberger.net>
 *
 *  SPDX-License-Identifier: LGPL-2.0-or-later
 */

#ifndef _PRESETDOCKER_DOCK_H_
#define _PRESETDOCKER_DOCK_H_

#include <QPointer>
#include <QList>
#include <QDockWidget>
#include <KoCanvasObserverBase.h>
#include <kis_canvas2.h>

class KisPaintOpPresetsChooserPopup;
class KisDoubleSliderSpinBox;
class KisCanvasResourceProvider;
class KisTagModel;
class KisTagResourceModel;
class QToolButton;
class QLabel;

class PresetDockerDock : public QDockWidget, public KoCanvasObserverBase {
    Q_OBJECT
public:
    PresetDockerDock( );
    QString observerName() override { return "PresetDockerDock"; }
    void setCanvas(KoCanvasBase *canvas) override;
    void unsetCanvas() override;
public Q_SLOTS:
    void canvasResourceChanged(int key = 0, const QVariant& v = QVariant());
private:
    KisCanvasResourceProvider *activeProvider() const;
    bool canUseBrush() const;
    void usePaintMode(bool erase);
    void updateQuickControls();
    void updateFavoriteControls();
    void toggleFavorite();
    void clearCanvasConnections();
    QList<QMetaObject::Connection> m_canvasConnections;
    QPointer<KisCanvas2> m_canvas;
    KisPaintOpPresetsChooserPopup* m_presetChooser;
    KisDoubleSliderSpinBox *m_size;
    KisDoubleSliderSpinBox *m_opacity;
    QToolButton *m_brush;
    QToolButton *m_eraser;
    QToolButton *m_all;
    QToolButton *m_favorites;
    QToolButton *m_favoriteCurrent;
    QLabel *m_currentName;
    KisTagModel *m_tagModel;
    KisTagResourceModel *m_tagResourceModel;
};


#endif
