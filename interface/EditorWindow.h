// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QMainWindow>
#include <QColor>
#include <QPointF>
#include <memory>
namespace rebuild { class Document; }
class EditorWindow final : public QMainWindow {
public:
    explicit EditorWindow(bool startInGallery=true);
    ~EditorWindow() override;
protected:
    void closeEvent(QCloseEvent *event) override;
private:
    struct Ui;
    std::unique_ptr<Ui> ui;
    void refresh(bool rebuildLayerRows=true);
    void changed();
    void setColor(QColor color);
    void editVectorObject();
    void editTextAt(QPointF position,bool forceNew=false,bool canvasHit=false);
    void closeTextEditor();
    void armTextPlacement();
    void resetTextPlacement();
    void positionTextEditor();
    void refreshTextActions();
    void choosePreset();
    void applyBrushProfile();
    void replaceDocument(std::unique_ptr<rebuild::Document> document,const QString &path,bool dirty=false);
    bool confirmDiscard();
    bool saveProject(bool choosePath=false);
    void openProject();
    void openProjectPath(const QString &path);
    void showGallery();
    void showEditor();
    bool adoptNewDocument(std::unique_ptr<rebuild::Document> document,bool dirty);
    void rememberProject();
    void copyPixels(bool merged=false,bool cut=false);
    void pastePixels();
    void openImage();
    void exportImage();
    void newProject();
    void warn(const QString &message);
};
