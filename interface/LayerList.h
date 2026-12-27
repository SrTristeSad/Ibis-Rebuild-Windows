// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QListWidget>
#include <QTimer>
#include <functional>

// Row actions are translated by EditorWindow into native document operations.
// This view never moves the model's items independently of the document.
class LayerList final : public QListWidget {
public:
    enum Role { NameRole=Qt::UserRole+1, VisibleRole, SummaryRole, FlagsRole };
    explicit LayerList(QWidget *parent=nullptr);
    std::function<void(int)> toggleVisibility;
    std::function<void(int,int)> moveRow;
    void resetGesture(){cancelDrag();}
    static QRect visibilityRect(const QRect &row);
    static QRect gripRect(const QRect &row);
protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
private:
    int eyeRow=-1,sourceRow=-1,targetRow=-1;
    QPoint pressPoint,dragPoint;
    bool dragging=false;
    QTimer edgeScroll;
    void cancelDrag();
    void updateTarget();
};
