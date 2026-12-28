// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QWidget>
#include <QImage>
#include <QStringList>
#include <functional>
class QStackedLayout;
class QLabel;
class QAction;
class QListWidget;
class QPushButton;

namespace editor {
// The library is a catalogue, not a file manager. Folders organize references
// without moving the original .rebuild files or their recovery sidecars.
class GalleryPage final : public QWidget {
public:
    explicit GalleryPage(QWidget *parent=nullptr);
    void showHome();
    void reload(const QString &sessionLabel,const QString &sessionPath={});
    QString folder() const { return currentFolder; }
    static void remember(const QString &path,const QImage &preview,const QString &folder);
    static QString newManagedPath();
    static QString displayName(const QString &path);
    std::function<void()> resume,create,browse,importImage;
    std::function<void(const QString&)> edit;
private:
    QStackedLayout *screens=nullptr;
    QListWidget *recent=nullptr;
    QString currentFolder,activePath;
    bool trashMode=false;
    QLabel *breadcrumb=nullptr,*session=nullptr,*preview=nullptr,*details=nullptr,*empty=nullptr;
    QListWidget *list=nullptr;
    QWidget *selectionBar=nullptr;
    QPushButton *up=nullptr,*move=nullptr,*open=nullptr,*trashToggle=nullptr,*view=nullptr,*exportButton=nullptr,*options=nullptr;
    QPushButton *newFolder=nullptr,*newDrawing=nullptr,*importFile=nullptr,*openFile=nullptr;
    QAction *renameAction=nullptr,*duplicateAction=nullptr,*trashAction=nullptr,*restoreAction=nullptr;
    void refresh();
    void updateSelection();
    void activate();
    void makeFolder();
    void moveSelected();
    void renameSelected();
    void duplicateSelected();
    void trashSelected();
    void restoreSelected();
    void previewSelected();
    void exportSelected();
    QStringList selectedPaths() const;
};
}
