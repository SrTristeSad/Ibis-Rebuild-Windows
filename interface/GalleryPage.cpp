// SPDX-License-Identifier: GPL-3.0-only
#include "GalleryPage.h"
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
    constexpr int tile=8;
    for(int y=0;y<scaled.height();y+=tile)
        for(int x=0;x<scaled.width();x+=tile)
            if(((x/tile+y/tile)&1)!=0)p.fillRect(x,y,tile,tile,QColor("#dedee1"));
    p.drawImage(0,0,scaled);return result;
}
QPixmap cardIcon(const QImage &image,bool folder) {
    QPixmap pix(160,116);pix.fill(Qt::transparent);
    QPainter p(&pix);p.setRenderHint(QPainter::Antialiasing);
    const QRectF body(4,folder?14:4,152,108-(folder?4:0));
    p.setPen(QPen(QColor("#536d83"),1));p.setBrush(QColor(folder?"#385269":"#253441"));
    if(folder)p.drawRoundedRect(QRectF(4,4,65,20),5,5);
    p.drawRoundedRect(body,6,6);
    if(!image.isNull()){
        const auto scaled=artworkPreview(image,QSize(144,folder?91:100));
        const QPoint pos((160-scaled.width())/2,int(body.center().y()-scaled.height()/2.));
        p.drawPixmap(pos,scaled);
    }else{
        p.setPen(QColor("#bacbd8"));p.drawText(body,Qt::AlignCenter,folder?QStringLiteral("Pasta"):QStringLiteral("Projeto"));
    }
    return pix;
}
}
GalleryPage::GalleryPage(QWidget *parent):QWidget(parent) {
    setObjectName("projectLibrary");
    setStyleSheet(R"(
        QWidget#projectLibrary {background:#1e2933;}
        QLabel {color:#e8eff5;}
        QLabel#libraryHeading {font-size:25px;font-weight:600;color:#f0f5f9;}
        QLabel#galleryBreadcrumb {font-size:16px;font-weight:600;color:#bdd8e6;}
        QLabel#gallerySession {color:#b5c6d2;}
        QListWidget#galleryList {background:#253440;border:1px solid #435565;padding:8px;}
        QListWidget#galleryList::item {padding:6px;}
        QListWidget#galleryList::item:selected {background:#32657a;border:1px solid #7fb6cb;border-radius:6px;}
        QFrame#galleryDetail {background:#293b49;border:1px solid #435565;border-radius:8px;}
        QPushButton#galleryNew {background:#197b8b;font-weight:600;padding:10px 16px;}
    )");
    auto *layout=new QVBoxLayout(this);layout->setContentsMargins(20,18,20,14);layout->setSpacing(12);
    auto *header=new QHBoxLayout;
    auto *heading=new QLabel("Biblioteca de desenhos");heading->setObjectName("libraryHeading");
    auto *back=button("Continuar desenho","galleryClose");
    auto *newDrawing=button("+ Novo desenho","galleryNew");
    header->addWidget(heading,1);header->addWidget(back);header->addWidget(newDrawing);layout->addLayout(header);
    session=new QLabel;session->setObjectName("gallerySession");session->setTextFormat(Qt::PlainText);layout->addWidget(session);
    auto *nav=new QHBoxLayout;
    up=button("↑ Pasta anterior","galleryUp");
    breadcrumb=new QLabel;breadcrumb->setObjectName("galleryBreadcrumb");breadcrumb->setTextFormat(Qt::PlainText);breadcrumb->setWordWrap(true);
    auto *newFolder=button("+ Pasta","galleryNewFolder");
    move=button("Mover seleção","galleryMove");
    nav->addWidget(up);nav->addWidget(breadcrumb,1);nav->addWidget(newFolder);nav->addWidget(move);layout->addLayout(nav);
    auto *content=new QHBoxLayout;content->setSpacing(12);
    auto *grid=new QVBoxLayout;
    empty=new QLabel("Nenhum desenho nesta pasta. Crie ou abra um projeto.");
    empty->setAlignment(Qt::AlignCenter);empty->setWordWrap(true);grid->addWidget(empty);
    list=new QListWidget;list->setObjectName("galleryList");
    list->setViewMode(QListView::IconMode);list->setResizeMode(QListView::Adjust);list->setMovement(QListView::Static);
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);list->setIconSize(QSize(160,116));list->setGridSize(QSize(181,162));list->setWordWrap(true);
    grid->addWidget(list,1);content->addLayout(grid,1);
    auto *detail=new QFrame;detail->setObjectName("galleryDetail");detail->setFixedWidth(224);
    auto *side=new QVBoxLayout(detail);side->setContentsMargins(12,12,12,12);
    preview=new QLabel;preview->setObjectName("galleryPreview");preview->setAlignment(Qt::AlignCenter);preview->setMinimumHeight(176);side->addWidget(preview);
    details=new QLabel;details->setObjectName("galleryDetails");details->setTextFormat(Qt::PlainText);details->setWordWrap(true);details->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::MinimumExpanding);details->setTextInteractionFlags(Qt::TextSelectableByMouse);side->addWidget(details);
    side->addStretch();
    open=button("Editar desenho","galleryOpenSelected");side->addWidget(open);
    content->addWidget(detail);layout->addLayout(content,1);
    auto *footer=new QHBoxLayout;
    auto *openFile=button("Abrir projeto…","galleryOpen");
    auto *importFile=button("Importar imagem…","galleryImport");
    footer->addWidget(openFile);footer->addWidget(importFile);footer->addStretch();layout->addLayout(footer);
    connect(back,&QPushButton::clicked,this,[this]{if(resume)resume();});
    connect(newDrawing,&QPushButton::clicked,this,[this]{if(create)create();});
    connect(openFile,&QPushButton::clicked,this,[this]{if(browse)browse();});
    connect(importFile,&QPushButton::clicked,this,[this]{if(importImage)importImage();});
    connect(up,&QPushButton::clicked,this,[this]{currentFolder=parentFolder(currentFolder);refresh();});
    connect(newFolder,&QPushButton::clicked,this,[this]{makeFolder();});
    connect(move,&QPushButton::clicked,this,[this]{moveSelected();});
    connect(list,&QListWidget::itemSelectionChanged,this,[this]{updateSelection();});
    connect(list,&QListWidget::itemDoubleClicked,this,[this](QListWidgetItem*){activate();});
    connect(open,&QPushButton::clicked,this,[this]{activate();});
    QSettings settings;
    currentFolder=settings.value("gallery/currentFolder").toString();
    if(!folders(settings).contains(currentFolder))currentFolder.clear();
    refresh();
}
void GalleryPage::reload(const QString &sessionLabel) {
    session->setText(sessionLabel);refresh();
}
void GalleryPage::refresh() {
    QSettings settings;const auto allFolders=folders(settings);
    const auto paths=settings.value("gallery/paths").toStringList();
    settings.setValue("gallery/currentFolder",currentFolder);
    breadcrumb->setText(currentFolder.isEmpty()?QStringLiteral("Todos os projetos"):"Biblioteca / "+currentFolder);
    up->setEnabled(!currentFolder.isEmpty());
    list->clear();
    for(const auto &folder:allFolders) {
        if(parentFolder(folder)!=currentFolder)continue;
        QImage cover;
        for(const auto &path:paths){
            const auto owner=folderOf(settings,path);
            if(owner==folder||owner.startsWith(folder+"/")){cover=thumbnail(settings,path);if(!cover.isNull())break;}
        }
        auto *entry=new QListWidgetItem(QIcon(cardIcon(cover,true)),folderName(folder),list);
        entry->setData(folderRole,folder);
    }
    for(const auto &path:paths){
        if(folderOf(settings,path)!=currentFolder)continue;
        const QFileInfo file(path);
        const bool exists=file.isFile();
        auto *entry=new QListWidgetItem(QIcon(cardIcon(thumbnail(settings,path),false)),file.completeBaseName(),list);
        if(!exists)entry->setText(entry->text()+" (ausente)");
        entry->setData(pathRole,path);entry->setToolTip(path);
    }
    empty->setVisible(list->count()==0);
    updateSelection();
}
void GalleryPage::updateSelection() {
    const auto items=list->selectedItems();
    bool projects=!items.isEmpty();
    for(const auto *item:items)projects=projects&&!item->data(pathRole).toString().isEmpty();
    move->setEnabled(projects);
    preview->clear();details->clear();open->setEnabled(false);
    open->setText("Editar desenho");
    if(items.size()!=1){
        details->setText(items.isEmpty()?"Selecione uma obra ou pasta.":QString("%1 itens selecionados").arg(items.size()));return;
    }
    const auto *item=items.first();
    if(!item->data(folderRole).toString().isEmpty()){
        details->setText(item->text());preview->setPixmap(item->icon().pixmap(160,116));
        open->setText("Abrir pasta");open->setEnabled(true);return;
    }
    const auto path=item->data(pathRole).toString();QSettings settings;
    const QFileInfo info(path);const auto image=thumbnail(settings,path);
    if(!image.isNull()) preview->setPixmap(artworkPreview(image,QSize(198,190)));
    details->setTextFormat(Qt::PlainText);
    const QString metadata=info.isFile()?QString("%1 KiB").arg((info.size()+1023)/1024):QStringLiteral("Arquivo não encontrado.");
    const QSize size=settings.value(key("size",path)).toSize();
    const QString dimensions=size.isValid()?QString("\n%1 × %2 px").arg(size.width()).arg(size.height()):QString();
    details->setText(info.completeBaseName()+dimensions+"\n"+metadata+"\n\n"+QDir::toNativeSeparators(path));
    open->setEnabled(info.isFile());
}
void GalleryPage::activate() {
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
void GalleryPage::remember(const QString &file,const QImage &image,const QString &folder) {
    if(file.isEmpty())return;
    QSettings settings;const auto path=QFileInfo(file).absoluteFilePath();
    auto paths=settings.value("gallery/paths").toStringList();
    if(!paths.contains(path))settings.setValue(key("folder",path),folders(settings).contains(folder)?folder:QString());
    paths.removeAll(path);paths.prepend(path);
    settings.setValue("gallery/paths",paths);
    if(!image.isNull()){
        settings.setValue(key("size",path),image.size());
        settings.setValue(key("thumb",path),image.scaled(480,360,Qt::KeepAspectRatio,Qt::SmoothTransformation));
    }
    settings.sync();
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
