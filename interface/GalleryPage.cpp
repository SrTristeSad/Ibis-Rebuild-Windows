// SPDX-License-Identifier: GPL-3.0-only
#include "GalleryPage.h"
#include "EditorDialogs.h"
#include <QAction>
#include <QStackedLayout>
#include <QBrush>
#include <memory>
#include <QDialog>
#include <QFile>
#include <QMenu>
#include <QScrollArea>
#include <QResizeEvent>
#include <QTimer>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QLineEdit>
#include <QIcon>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <algorithm>

namespace editor {
namespace {
constexpr int pathRole=Qt::UserRole;
constexpr int folderRole=Qt::UserRole+1;
QString key(const QString &kind,const QString &path) {
    return "gallery/"+kind+"/"+QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(),QCryptographicHash::Sha256).toHex());
}
QString parentFolder(const QString &folder) { const int slash=folder.lastIndexOf('/');return slash<0?QString():folder.left(slash); }
QString folderName(const QString &folder) { return folder.section('/',-1); }
QString folderOf(QSettings &settings,const QString &path) {
    return settings.value(key("folder",path)).toString();
}
QStringList trashed(QSettings &settings) {return settings.value("gallery/trash").toStringList();}
QString projectName(QSettings &settings,const QString &path) {return settings.value(key("name",path),QFileInfo(path).completeBaseName()).toString();}
QStringList folders(QSettings &settings) { return settings.value("gallery/folders").toStringList(); }
QImage thumbnail(QSettings &settings,const QString &path) {
    return qvariant_cast<QImage>(settings.value(key("thumb",path)));
}
QPushButton *button(const QString &label,const char *name) {
    auto *b=new QPushButton(label); b->setObjectName(name);return b;
}
// Composite previews over a neutral transparency pattern. Do not change
// the saved projection or the original project's alpha channel.
QPixmap artworkPreview(const QImage &image,QSize bounds) {
    if(image.isNull())return {};
    const auto scaled=image.scaled(bounds,Qt::KeepAspectRatio,Qt::SmoothTransformation);
    QPixmap result(scaled.size());result.fill(QColor("#f4f4f4"));
    QPainter p(&result);
    QPixmap tile(16,16);tile.fill(QColor("#f4f4f4"));
    {QPainter pattern(&tile);pattern.fillRect(8,0,8,8,QColor("#dedee1"));pattern.fillRect(0,8,8,8,QColor("#dedee1"));}
    p.fillRect(result.rect(),QBrush(tile));
    p.drawImage(0,0,scaled);return result;
}
QPixmap cardIcon(const QImage &image,bool folder) {
    QPixmap pix(184,172);pix.fill(Qt::transparent);
    QPainter p(&pix);p.setRenderHint(QPainter::Antialiasing);
    const auto cover=artworkPreview(image,folder?QSize(154,146):QSize(180,168));
    QRect frame(QPoint(),cover.isNull()?QSize(140,110):cover.size());
    frame.moveCenter(pix.rect().center());
    p.setPen(QColor("#9d9ca4"));p.setBrush(Qt::white);
    if(folder){
        frame.translate(-4,-4);
        for(int offset:{10,5})p.drawRect(frame.translated(offset,offset));
    }
    p.drawRect(frame.adjusted(-1,-1,0,0));
    if(!cover.isNull())p.drawPixmap(frame.topLeft(),cover);
    else p.drawText(frame,Qt::AlignCenter,folder?QStringLiteral("Pasta vazia"):QStringLiteral("Sem prévia"));
    return pix;
}
}
GalleryPage::GalleryPage(QWidget *parent):QWidget(parent) {
    setObjectName("projectLibrary");
    setStyleSheet(R"(
        QWidget#projectLibrary {background:#f5f4f0;}
        QLabel {color:#2b4150;}
        QFrame#galleryHeader {background:#292a39;border-radius:8px;}
        QLabel#libraryHeading {font-size:22px;font-weight:600;color:#f3f7f9;}
        QFrame#galleryHeader QLabel#gallerySession {color:#c8d9e4;}
        QFrame#galleryHeader QPushButton {background:#395261;color:#f5f8fa;border-color:#637e90;}
        QFrame#galleryHeader QPushButton:hover {background:#4b6677;}
        QFrame#galleryHeader QPushButton:disabled {background:#395261;color:#9cafbd;border-color:#536d7d;}
        QFrame#galleryHeader QPushButton#galleryNew {background:#e4f0f7;color:#233e50;border-color:#e4f0f7;font-weight:600;}
        QFrame#galleryHeader QPushButton#galleryNew:disabled {background:#395261;color:#9cafbd;border-color:#536d7d;}
        QLabel#galleryEmpty {font-size:16px;color:#647d8d;}
        QLabel#galleryBreadcrumb {font-size:16px;font-weight:600;color:#334e60;}
        QLabel#gallerySession {color:#587283;}
        QListWidget#galleryList {background:#f5f4f0;color:#293f4d;border:0;padding:3px;}
        QListWidget#galleryList::item {padding:6px;}
        QListWidget#galleryList::item:hover {background:#dce9f1;border-radius:7px;}
        QListWidget#galleryList::item:selected {background:#d0e5f3;color:#203b4c;border:1px solid #76a7c5;border-radius:7px;}
        QFrame#gallerySelectionBar {background:#f8fafb;border:1px solid #b8cbd7;border-radius:8px;}
        QPushButton {background:#f7fafb;color:#2b4150;border:1px solid #a8bfcd;border-radius:5px;padding:6px 10px;}
        QPushButton:hover {background:#dbe9f0;}
        QPushButton:disabled {background:#e5ebef;color:#91a3af;border-color:#d2dde4;}
        QPushButton#galleryNew, QPushButton#galleryOpenSelected {background:#625195;color:white;border-color:#625195;font-weight:600;}
        QPushButton#galleryOpenSelected:disabled {background:#e5ebef;color:#91a3af;border-color:#d2dde4;}
    )");
    screens=new QStackedLayout(this);
    auto *library=new QWidget;
    screens->addWidget(library);
    auto *home=new QWidget;home->setObjectName("studioHome");
    screens->addWidget(home);
    home->setStyleSheet(R"(
        QWidget#studioHome {background:#222333;}
        QLabel {color:#fcfaf6;font-size:16px;}
        QLabel#studioName {font-size:42px;font-weight:600;}
        QPushButton {padding:14px 24px;border-radius:14px;background:#41435c;color:white;border:0;font-size:16px;}
        QPushButton#enterGallery {background:#c8baff;color:#221b37;}
        QPushButton:hover, QPushButton#enterGallery:hover {background:#716199;color:white;}
        QListWidget#recentArt {background:#191a28;border:0;color:#f1effb;padding:6px;}
        QListWidget#recentArt::item:hover {background:#41435c;}
    )");
    auto *intro=new QVBoxLayout(home);intro->setContentsMargins(0,18,0,0);
    intro->addStretch(2);
    auto *brand=new QLabel("Rebuild Studio");brand->setObjectName("studioName");
    intro->addWidget(brand,0,Qt::AlignCenter);
    intro->addSpacing(18);
    auto *choices=new QHBoxLayout;
    auto *enter=button("Minha galeria","enterGallery");
    auto *start=button("+ Novo desenho","homeNew");
    auto *load=button("Abrir projeto","homeOpen");
    choices->addStretch();choices->addWidget(enter);choices->addWidget(start);choices->addWidget(load);choices->addStretch();
    intro->addLayout(choices);intro->addStretch(2);
    recent=new QListWidget;recent->setObjectName("recentArt");
    recent->setViewMode(QListView::IconMode);recent->setMovement(QListView::Static);
    recent->setWrapping(false);recent->setFlow(QListView::LeftToRight);
    recent->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    recent->setIconSize(QSize(144,124));recent->setGridSize(QSize(166,154));recent->setFixedHeight(190);
    auto *caption=new QLabel("  Obras recentes");caption->setObjectName("recentCaption");
    intro->addWidget(caption);intro->addWidget(recent);
    auto *layout=new QVBoxLayout(library);layout->setContentsMargins(14,12,14,10);layout->setSpacing(8);
    auto *masthead=new QFrame;masthead->setObjectName("galleryHeader");
    auto *header=new QHBoxLayout(masthead);header->setContentsMargins(14,10,14,10);
    auto *homeButton=button("‹ Início","galleryHome");header->addWidget(homeButton);
    auto *heading=new QLabel("Minha galeria");heading->setObjectName("libraryHeading");
    auto *titles=new QVBoxLayout;titles->setSpacing(2);titles->addWidget(heading);
    session=new QLabel;session->setObjectName("gallerySession");session->setTextFormat(Qt::PlainText);
    session->setWordWrap(true);session->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);titles->addWidget(session);
    auto *back=button("Continuar desenho","galleryClose");
    newDrawing=button("+ Novo desenho","galleryNew");
    header->addLayout(titles,1);header->addWidget(back);header->addWidget(newDrawing);layout->addWidget(masthead);
    auto *nav=new QHBoxLayout;
    up=button("↑ Pasta anterior","galleryUp");
    breadcrumb=new QLabel;breadcrumb->setObjectName("galleryBreadcrumb");breadcrumb->setTextFormat(Qt::PlainText);breadcrumb->setWordWrap(true);
    newFolder=button("+ Pasta","galleryNewFolder");
    move=button("Mover seleção","galleryMove");
    nav->addWidget(up);nav->addWidget(breadcrumb,1);nav->addWidget(newFolder);layout->addLayout(nav);
    empty=new QLabel("Nenhum desenho nesta pasta. Crie ou abra um projeto.");empty->setObjectName("galleryEmpty");
    empty->setAlignment(Qt::AlignCenter);empty->setWordWrap(true);layout->addWidget(empty,1);
    list=new QListWidget;list->setObjectName("galleryList");
    list->setViewMode(QListView::IconMode);list->setResizeMode(QListView::Adjust);list->setMovement(QListView::Static);
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);list->setIconSize(QSize(184,172));list->setGridSize(QSize(204,214));list->setWordWrap(true);
    layout->addWidget(list,1);

    // Keep the full gallery width for artwork and folders. Selection actions
    // appear below the grid, never in a permanent, empty right-hand column.
    auto *detail=new QFrame;selectionBar=detail;detail->setObjectName("gallerySelectionBar");
    auto *side=new QHBoxLayout(detail);side->setContentsMargins(10,7,10,7);side->setSpacing(7);
    preview=new QLabel;preview->setObjectName("galleryPreview");preview->setAlignment(Qt::AlignCenter);
    preview->setFixedSize(84,62);side->addWidget(preview);
    details=new QLabel;details->setObjectName("galleryDetails");details->setTextFormat(Qt::PlainText);details->setWordWrap(true);
    details->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);details->setTextInteractionFlags(Qt::TextSelectableByMouse);side->addWidget(details,1);
    open=button("Editar desenho","galleryOpenSelected");side->addWidget(open);
    view=button("Visualizar","galleryView");view->setToolTip("Visualizar a última versão salva");
    exportButton=button("Exportar","galleryExport");exportButton->setToolTip("Exportar a última versão salva, sem alterar a sessão");
    side->addWidget(view);side->addWidget(exportButton);side->addWidget(move);
    options=button("Organizar…","galleryOptions");
    auto *menu=new QMenu(options);
    renameAction=menu->addAction("Renomear");renameAction->setObjectName("galleryRename");
    duplicateAction=menu->addAction("Duplicar");duplicateAction->setObjectName("galleryDuplicate");duplicateAction->setToolTip("Copiar a versão salva para um arquivo independente");
    trashAction=menu->addAction("Mover para a lixeira");trashAction->setObjectName("galleryTrash");
    restoreAction=menu->addAction("Restaurar seleção");restoreAction->setObjectName("galleryRestore");
    options->setMenu(menu);side->addWidget(options);
    layout->addWidget(detail);detail->hide();
    auto *footer=new QHBoxLayout;
    openFile=button("Abrir projeto…","galleryOpen");
    importFile=button("Importar imagem…","galleryImport");
    trashToggle=button("Lixeira","galleryTrashToggle");
    footer->addWidget(openFile);footer->addWidget(importFile);footer->addStretch();footer->addWidget(trashToggle);layout->addLayout(footer);
    connect(homeButton,&QPushButton::clicked,this,&GalleryPage::showHome);
    connect(enter,&QPushButton::clicked,this,[this]{screens->setCurrentIndex(0);list->setFocus();});
    connect(start,&QPushButton::clicked,newDrawing,&QPushButton::click);
    connect(load,&QPushButton::clicked,openFile,&QPushButton::click);
    auto openRecent=[this](QListWidgetItem *item){
        if(item&&edit)edit(item->data(pathRole).toString());
    };
    connect(recent,&QListWidget::itemClicked,this,openRecent);

    connect(trashToggle,&QPushButton::clicked,this,[this]{trashMode=!trashMode;refresh();});
    connect(renameAction,&QAction::triggered,this,[this]{renameSelected();});
    connect(duplicateAction,&QAction::triggered,this,[this]{duplicateSelected();});
    connect(trashAction,&QAction::triggered,this,[this]{trashSelected();});
    connect(restoreAction,&QAction::triggered,this,[this]{restoreSelected();});
    connect(view,&QPushButton::clicked,this,[this]{previewSelected();});
    connect(exportButton,&QPushButton::clicked,this,[this]{exportSelected();});
    connect(back,&QPushButton::clicked,this,[this]{if(resume)resume();});
    connect(newDrawing,&QPushButton::clicked,this,[this]{if(create)create();});
    connect(openFile,&QPushButton::clicked,this,[this]{if(browse)browse();});
    connect(importFile,&QPushButton::clicked,this,[this]{if(importImage)importImage();});
    connect(up,&QPushButton::clicked,this,[this]{currentFolder=parentFolder(currentFolder);refresh();});
    connect(newFolder,&QPushButton::clicked,this,[this]{makeFolder();});
    connect(move,&QPushButton::clicked,this,[this]{moveSelected();});
    connect(list,&QListWidget::itemSelectionChanged,this,[this]{updateSelection();});
    connect(list,&QListWidget::itemActivated,this,[this](QListWidgetItem*){activate();});
    connect(open,&QPushButton::clicked,this,[this]{activate();});
    QSettings settings;
    currentFolder=settings.value("gallery/currentFolder").toString();
    if(!folders(settings).contains(currentFolder))currentFolder.clear();
    refresh();
}
void GalleryPage::showHome() {
    trashMode=false;refresh();
    recent->clear();
    QSettings settings;
    const auto hidden=trashed(settings);
    for(const auto &path:settings.value("gallery/paths").toStringList()){
        if(hidden.contains(path)||!QFileInfo(path).isFile())continue;
        auto *item=new QListWidgetItem(QIcon(cardIcon(thumbnail(settings,path),false)),projectName(settings,path),recent);
        item->setData(pathRole,path);item->setToolTip(path);
        if(recent->count()==12)break;
    }
    recent->setVisible(recent->count()>0);
    findChild<QLabel*>("recentCaption")->setVisible(recent->count()>0);
    screens->setCurrentIndex(1);
    findChild<QPushButton*>("enterGallery")->setFocus();
}
void GalleryPage::reload(const QString &sessionLabel,const QString &sessionPath) {
    screens->setCurrentIndex(0);
    activePath=sessionPath.isEmpty()?QString():QFileInfo(sessionPath).absoluteFilePath();
    trashMode=false;session->setText(sessionLabel);refresh();
}
void GalleryPage::refresh() {
    QSettings settings;const auto allFolders=folders(settings);
    const auto paths=settings.value("gallery/paths").toStringList();
    const auto trash=trashed(settings);
    settings.setValue("gallery/currentFolder",currentFolder);
    breadcrumb->setText(trashMode?QStringLiteral("Lixeira — projetos ocultos, arquivos preservados"):(currentFolder.isEmpty()?QStringLiteral("Pastas e obras"):"Minha galeria / "+currentFolder));
    up->setEnabled(!trashMode&&!currentFolder.isEmpty());
    trashToggle->setText(trashMode?QStringLiteral("Voltar à biblioteca"):QString("Lixeira (%1)").arg(trash.size()));
    for(auto *b:{newFolder,newDrawing,openFile,importFile})b->setEnabled(!trashMode);
    list->clear();
    if(!trashMode)for(const auto &folder:allFolders) {
        if(parentFolder(folder)!=currentFolder)continue;
        QImage cover;
        for(const auto &path:paths){
            if(trash.contains(path))continue;
            const auto owner=folderOf(settings,path);
            if(owner==folder||owner.startsWith(folder+"/")){cover=thumbnail(settings,path);if(!cover.isNull())break;}
        }
        auto *entry=new QListWidgetItem(QIcon(cardIcon(cover,true)),folderName(folder),list);
        entry->setData(folderRole,folder);
    }
    for(const auto &path:paths){
        if(trashMode?!trash.contains(path):(trash.contains(path)||folderOf(settings,path)!=currentFolder))continue;
        const QFileInfo file(path);
        const bool exists=file.isFile();
        auto *entry=new QListWidgetItem(QIcon(cardIcon(thumbnail(settings,path),false)),projectName(settings,path),list);
        if(!exists)entry->setText(entry->text()+" (ausente)");
        entry->setData(pathRole,path);entry->setToolTip(path);
    }
    empty->setText(trashMode?QStringLiteral("Nenhuma obra na lixeira."):QStringLiteral("Nenhum desenho nesta pasta. Crie ou abra um projeto."));
    breadcrumb->setText(breadcrumb->text()+QString("  (%1)").arg(list->count()));
    empty->setVisible(list->count()==0);list->setVisible(list->count()>0);
    updateSelection();
}
void GalleryPage::updateSelection() {
    const auto items=list->selectedItems();
    bool projects=!items.isEmpty();
    for(const auto *item:items)projects=projects&&!item->data(pathRole).toString().isEmpty();
    const auto paths=selectedPaths();
    bool files=projects;
    for(const auto &path:paths)files=files&&QFileInfo(path).isFile();
    move->setEnabled(!trashMode&&projects);
    renameAction->setEnabled(!trashMode&&items.size()==1);
    duplicateAction->setEnabled(!trashMode&&files);
    trashAction->setEnabled(!trashMode&&projects&&!paths.contains(activePath));
    restoreAction->setEnabled(trashMode&&projects);
    restoreAction->setVisible(trashMode);
    for(auto *a:{renameAction,duplicateAction,trashAction})a->setVisible(!trashMode);
    options->setEnabled(!items.isEmpty());
    view->setEnabled(!trashMode&&files&&items.size()==1);
    exportButton->setEnabled(!trashMode&&files&&items.size()==1);
    const bool one=items.size()==1;
    // Show only relevant actions; keep selection controls out of the gallery
    // when no artwork is selected, including in multi-select/trash states.
    open->setVisible(!trashMode&&one);
    view->setVisible(!trashMode&&projects&&one);
    exportButton->setVisible(!trashMode&&projects&&one);
    move->setVisible(!trashMode&&projects);
    selectionBar->setVisible(!items.isEmpty());
    preview->clear();details->clear();details->setToolTip({});open->setEnabled(false);
    open->setText("Editar desenho");
    if(items.size()!=1){
        details->setText(items.isEmpty()?"Selecione uma obra ou pasta.":QString("%1 itens selecionados").arg(items.size()));return;
    }
    const auto *item=items.first();
    if(!item->data(folderRole).toString().isEmpty()){
        details->setText(item->text());preview->setPixmap(item->icon().pixmap(84,62));
        open->setText("Abrir pasta");open->setEnabled(true);return;
    }
    const auto path=item->data(pathRole).toString();QSettings settings;
    const QFileInfo info(path);const auto image=thumbnail(settings,path);
    if(!image.isNull()) preview->setPixmap(artworkPreview(image,QSize(84,62)));
    details->setTextFormat(Qt::PlainText);
    const QString metadata=info.isFile()?QString("%1 KiB").arg((info.size()+1023)/1024):QStringLiteral("Arquivo não encontrado.");
    const QSize size=settings.value(key("size",path)).toSize();
    const QString dimensions=size.isValid()?QString("\n%1 × %2 px").arg(size.width()).arg(size.height()):QString();
    details->setText(projectName(settings,path)+dimensions+" · "+metadata);
    details->setToolTip(QDir::toNativeSeparators(path));
    open->setEnabled(!trashMode&&info.isFile());
}
void GalleryPage::activate() {
    if(trashMode)return;
    const auto items=list->selectedItems();if(items.size()!=1)return;
    const auto folder=items.first()->data(folderRole).toString();
    if(!folder.isEmpty()){currentFolder=folder;refresh();return;}
    const auto path=items.first()->data(pathRole).toString();
    if(QFileInfo(path).isFile()&&edit)edit(path);
}
void GalleryPage::makeFolder() {
    bool ok=false;const QString name=QInputDialog::getText(this,"Nova pasta","Nome da pasta",QLineEdit::Normal,{},&ok).trimmed();
    if(!ok||name.isEmpty())return;
    if(name.size()>80||name.contains('/')||name.contains('\\')||name=="."||name==".."||name=="Biblioteca (raiz)"){
        QMessageBox::warning(this,"Nome inválido","Escolha um nome de até 80 caracteres, sem barras.");return;
    }
    const auto folder=currentFolder.isEmpty()?name:currentFolder+"/"+name;
    QSettings settings;auto all=folders(settings);
    if(all.contains(folder)){QMessageBox::warning(this,"Pasta existente","Escolha outro nome.");return;}
    all.append(folder);settings.setValue("gallery/folders",all);settings.sync();
    refresh();
}
void GalleryPage::moveSelected() {
    const auto items=list->selectedItems();if(items.isEmpty())return;
    QStringList paths;for(const auto *item:items){const auto p=item->data(pathRole).toString();if(p.isEmpty())return;paths.append(p);}
    QSettings settings;auto destinations=folders(settings);
    destinations.prepend(QStringLiteral("Biblioteca (raiz)"));
    bool ok=false;const auto choice=QInputDialog::getItem(this,"Mover projetos","Pasta de destino",destinations,0,false,&ok);
    if(!ok)return;
    const QString target=choice==destinations.first()?QString():choice;
    for(const auto &path:paths)settings.setValue(key("folder",path),target);
    settings.sync();refresh();
}
QStringList GalleryPage::selectedPaths() const {
    QStringList result;
    for(const auto *item:list->selectedItems()) {
        const auto path=item->data(pathRole).toString();
        if(path.isEmpty())return {};
        result.append(path);
    }
    return result;
}
void GalleryPage::renameSelected() {
    const auto items=list->selectedItems();if(trashMode||items.size()!=1)return;
    const auto path=items.first()->data(pathRole).toString();
    const auto folder=items.first()->data(folderRole).toString();
    QSettings settings;
    const auto old=path.isEmpty()?folderName(folder):projectName(settings,path);
    bool ok=false;const auto name=QInputDialog::getText(this,"Renomear","Novo nome",QLineEdit::Normal,old,&ok).trimmed();
    if(!ok||name.isEmpty()||name==old)return;
    if(name.size()>80||name.contains('/')||name.contains('\\')||name=="."||name==".."||name=="Biblioteca (raiz)"){
        QMessageBox::warning(this,"Nome inválido","Escolha um nome de até 80 caracteres, sem barras.");return;
    }
    if(!path.isEmpty()){
        settings.setValue(key("name",path),name);
        if(path==activePath)session->setText(session->text().replace("Sessão aberta: "+old,"Sessão aberta: "+name));
    }else{
        auto all=folders(settings);const auto target=currentFolder.isEmpty()?name:currentFolder+"/"+name;
        if(all.contains(target)){QMessageBox::warning(this,"Pasta existente","Escolha outro nome.");return;}
        auto renamePath=[&](const QString &value){return (value==folder||value.startsWith(folder+"/"))?target+value.mid(folder.size()):value;};
        for(auto &value:all)value=renamePath(value);
        settings.setValue("gallery/folders",all);
        for(const auto &project:settings.value("gallery/paths").toStringList()){
            const auto owner=folderOf(settings,project);const auto renamed=renamePath(owner);
            if(renamed!=owner)settings.setValue(key("folder",project),renamed);
        }
    }
    settings.sync();refresh();
}
void GalleryPage::duplicateSelected() {
    const auto paths=selectedPaths();if(trashMode||paths.isEmpty())return;
    QSettings settings;auto all=settings.value("gallery/paths").toStringList();QStringList failed;
    // Byte-for-byte copy of the last saved editable project. No projection
    // conversion, no source modification and no sharing of a recovery file.
    for(const auto &source:paths){
        const auto target=newManagedPath();
        if(target.isEmpty()||!QFile::copy(source,target)){failed.append(projectName(settings,source));continue;}
        const auto base=projectName(settings,source)+" — cópia";
        QString title=base;int suffix=2;
        auto used=[&](const QString &candidate){
            for(const auto &path:all)if(folderOf(settings,path)==currentFolder&&projectName(settings,path)==candidate)return true;
            return false;
        };
        while(used(title))title=base+QString(" %1").arg(suffix++);
        settings.setValue(key("name",target),title);
        settings.setValue(key("folder",target),currentFolder);
        settings.setValue(key("thumb",target),thumbnail(settings,source));
        settings.setValue(key("size",target),settings.value(key("size",source)));
        all.prepend(target);
    }
    settings.setValue("gallery/paths",all);settings.sync();refresh();
    if(!failed.isEmpty())QMessageBox::warning(this,"Falha ao duplicar","Não foi possível copiar: "+failed.join(", "));
}
void GalleryPage::trashSelected() {
    const auto paths=selectedPaths();if(trashMode||paths.isEmpty()||paths.contains(activePath))return;
    if(QMessageBox::question(this,"Mover para a lixeira",
        QString("Ocultar %1 projeto(s) na biblioteca? Os arquivos originais e as recuperações são preservados.").arg(paths.size()),
        QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
    QSettings settings;auto trash=trashed(settings);
    for(const auto &path:paths)if(!trash.contains(path))trash.append(path);
    settings.setValue("gallery/trash",trash);settings.sync();refresh();
}
void GalleryPage::restoreSelected() {
    const auto paths=selectedPaths();if(!trashMode||paths.isEmpty())return;
    QSettings settings;auto trash=trashed(settings);
    for(const auto &path:paths)trash.removeAll(path);
    settings.setValue("gallery/trash",trash);settings.sync();refresh();
}
void GalleryPage::exportSelected() {
    const auto paths=selectedPaths();if(trashMode||paths.size()!=1)return;
    QString error;auto document=rebuild::Document::openProject(paths.first(),&error);
    if(!document){QMessageBox::warning(this,"Falha ao abrir",error);return;}
    if(editor::exportDrawing(this,*document,displayName(paths.first())))details->setText(details->text()+"\n\nImagem exportada.");
}
namespace {
class PreviewScroll final : public QScrollArea {
public:
    using QScrollArea::QScrollArea;
    std::function<void()> resized;
protected:
    void resizeEvent(QResizeEvent *event) override {QScrollArea::resizeEvent(event);if(resized)resized();}
};
}
void GalleryPage::previewSelected() {
    const auto selection=selectedPaths();if(trashMode||selection.size()!=1)return;
    QStringList paths;
    for(int i=0;i<list->count();++i){
        const auto path=list->item(i)->data(pathRole).toString();
        if(!path.isEmpty()&&QFileInfo(path).isFile())paths.append(path);
    }
    int index=paths.indexOf(selection.first());if(index<0)return;
    QDialog dialog(this);dialog.setObjectName("galleryViewer");
    dialog.setWindowTitle("Visualizar obra salva");dialog.resize(900,660);
    dialog.setStyleSheet("QDialog#galleryViewer{background:#f5f4f0;} QLabel#galleryViewerTitle,QLabel#galleryViewerInfo,QLabel#galleryViewerArt{color:#293f4d;} QScrollArea#galleryViewerScroll{background:#b8c4cb;border:1px solid #9bafbc;}");
    auto *layout=new QVBoxLayout(&dialog);
    auto *header=new QHBoxLayout;auto *title=new QLabel;title->setTextFormat(Qt::PlainText);title->setObjectName("galleryViewerTitle");
    auto *previous=button("←","galleryPrevious"),*next=button("→","galleryNext");
    header->addWidget(previous);header->addWidget(title,1);header->addWidget(next);layout->addLayout(header);
    auto *scroll=new PreviewScroll;scroll->setObjectName("galleryViewerScroll");
    scroll->setAlignment(Qt::AlignCenter);scroll->setWidgetResizable(false);
    auto *art=new QLabel;art->setTextFormat(Qt::PlainText);art->setObjectName("galleryViewerArt");art->setAlignment(Qt::AlignCenter);scroll->setWidget(art);
    layout->addWidget(scroll,1);
    auto *bar=new QHBoxLayout;
    auto *metadata=new QLabel;metadata->setTextFormat(Qt::PlainText);metadata->setObjectName("galleryViewerInfo");
    auto *zoom=button("Tamanho real","galleryViewerZoom");zoom->setCheckable(true);
    auto *exportPic=button("Exportar","galleryViewerExport"),*editPic=button("Editar","galleryViewerEdit"),*close=button("Voltar","galleryViewerClose");
    bar->addWidget(metadata,1);bar->addWidget(zoom);bar->addWidget(exportPic);bar->addWidget(editPic);bar->addWidget(close);layout->addLayout(bar);
    std::unique_ptr<rebuild::Document> document;QImage projection;
    auto render=[&]{
        if(projection.isNull())return;
        const QSize extent=zoom->isChecked()?projection.size():scroll->viewport()->size()-QSize(4,4);
        if(extent.width()<1||extent.height()<1)return;
        const auto pix=artworkPreview(projection,extent);art->setPixmap(pix);art->resize(pix.size());
    };
    auto load=[&]{
        QString error;auto opened=rebuild::Document::openProject(paths.at(index),&error);
        document=std::move(opened);projection=document?document->projection():QImage();
        title->setText(QString("%1  •  %2 / %3").arg(displayName(paths.at(index))).arg(index+1).arg(paths.size()));
        previous->setEnabled(index>0);next->setEnabled(index+1<paths.size());
        editPic->setEnabled(bool(document));exportPic->setEnabled(bool(document));zoom->setEnabled(bool(document));
        if(!document){art->clear();art->setText("Falha ao abrir: "+error);art->adjustSize();metadata->clear();return;}
        metadata->setText(QString("%1 × %2 px  •  %3 camadas").arg(document->size().width()).arg(document->size().height()).arg(document->layers().size()));
        render();
    };
    scroll->resized=render;
    connect(previous,&QPushButton::clicked,&dialog,[&]{if(index>0){--index;load();}});
    connect(next,&QPushButton::clicked,&dialog,[&]{if(index+1<paths.size()){++index;load();}});
    connect(zoom,&QPushButton::toggled,&dialog,[&](bool actual){zoom->setText(actual?"Ajustar à janela":"Tamanho real");render();});
    connect(exportPic,&QPushButton::clicked,&dialog,[&]{if(document&&editor::exportDrawing(&dialog,*document,displayName(paths.at(index))))metadata->setText(metadata->text()+"  •  Exportado");});
    connect(editPic,&QPushButton::clicked,&dialog,&QDialog::accept);
    connect(close,&QPushButton::clicked,&dialog,&QDialog::reject);
    load();QTimer::singleShot(0,&dialog,render);
    const bool goToEditor=dialog.exec()==QDialog::Accepted;
    scroll->resized={}; // callbacks reference locals; clear before destroying the dialog.
    if(goToEditor&&document&&edit){document.reset();edit(paths.at(index));}
}
void GalleryPage::remember(const QString &file,const QImage &image,const QString &folder) {
    if(file.isEmpty())return;
    QSettings settings;const auto path=QFileInfo(file).absoluteFilePath();
    auto paths=settings.value("gallery/paths").toStringList();
    auto trash=trashed(settings);trash.removeAll(path);settings.setValue("gallery/trash",trash);
    if(!paths.contains(path))settings.setValue(key("folder",path),folders(settings).contains(folder)?folder:QString());
    paths.removeAll(path);paths.prepend(path);
    settings.setValue("gallery/paths",paths);
    if(!image.isNull()){
        settings.setValue(key("size",path),image.size());
        settings.setValue(key("thumb",path),image.scaled(480,360,Qt::KeepAspectRatio,Qt::SmoothTransformation));
    }
    settings.sync();
}
QString GalleryPage::displayName(const QString &path) {
    QSettings settings;return projectName(settings,QFileInfo(path).absoluteFilePath());
}
QString GalleryPage::newManagedPath() {
    const auto root=QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if(root.isEmpty())return {};
    QDir dir(root+"/Projects");
    if(!dir.mkpath("."))return {};
    for(int i=1;i<=1000000;++i){
        const auto candidate=dir.filePath(QString("Desenho %1.rebuild").arg(i));
        if(!QFileInfo::exists(candidate)&&!QFileInfo::exists(candidate+".recovery"))return candidate;
    }
    return {};
}
}
