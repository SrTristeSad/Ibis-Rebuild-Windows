// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QWidget>
#include <QImage>
#include <QStringList>
#include <functional>
class QLabel;
class QListWidget;
class QPushButton;

namespace editor {
// The library is a catalogue, not a file manager. Folders organize references
// without moving the original .rebuild files or their recovery sidecars.
class GalleryPage final : public QWidget {
public:
    explicit GalleryPage(QWidget *parent=nullptr);
    void reload(const QString &sessionLabel);
    QString folder() const { return currentFolder; }
    static void remember(const QString &path,const QImage &preview,const QString &folder);
    static QString newManagedPath();
    std::function<void()> resume,create,browse,importImage;
    std::function<void(const QString&)> edit;
private:
    QString currentFolder;
    QLabel *breadcrumb=nullptr,*session=nullptr,*preview=nullptr,*details=nullptr,*empty=nullptr;
    QListWidget *list=nullptr;
    QPushButton *up=nullptr,*move=nullptr,*open=nullptr;
    void refresh();
    void updateSelection();
    void activate();
    void makeFolder();
    void moveSelected();
};
}
