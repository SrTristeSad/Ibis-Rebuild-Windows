// SPDX-License-Identifier: GPL-3.0-only
#include "EditorWindow.h"
#include "CanvasView.h"
#include "GalleryPage.h"
#include "LayerList.h"
#include <QMessageBox>
#include <QMenu>
#include <QMenuBar>
#include <QFileDialog>
#include <QIcon>
#include <QDir>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QEventLoop>
#include <QDialog>
#include <QDialogButtonBox>
#include <QInputDialog>
#include <QListWidget>
#include <QLineEdit>
#include <QLabel>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QLineF>
#include <QPushButton>
#include <QToolButton>
#include <QSlider>
#include <QScrollArea>
#include <QScrollBar>
#include <QClipboard>
#include <QMimeData>
#include <QAction>
#include <QSettings>
#include <QTemporaryDir>
#include <QFile>
#include <QFileInfo>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QTextEdit>
#include <QTextCursor>
#include <QTabWidget>
#include <QTimer>
#include <QStandardPaths>
#include <cstdio>
#include <cstring>

#define CHECK(x) do { if(!(x)){std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);return 1;} } while(0)

static void mouse(CanvasView *canvas,QEvent::Type type,QPointF position,Qt::MouseButton button,Qt::MouseButtons buttons){
    QMouseEvent e(type,position,canvas->mapToGlobal(position.toPoint()),button,buttons,Qt::NoModifier);
    QApplication::sendEvent(canvas,&e);
}
static void stroke(CanvasView *canvas,QPointF from,QPointF to){
    auto map=[canvas](QPointF point){return canvas->canvasRect().topLeft()+point*canvas->zoom();};
    mouse(canvas,QEvent::MouseButtonPress,map(from),Qt::LeftButton,Qt::LeftButton);
    mouse(canvas,QEvent::MouseMove,map(to),Qt::NoButton,Qt::LeftButton);
    mouse(canvas,QEvent::MouseButtonRelease,map(to),Qt::LeftButton,Qt::NoButton);
    QApplication::processEvents();
}
static int galleryTest(){
    QTemporaryDir temp;CHECK(temp.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
    // Existing recent projects must migrate without rewriting their source.
    const auto first=temp.filePath("Quadrinho.rebuild"),second=temp.filePath("Estudo.rebuild");
    {
        rebuild::Document doc(192,144);
        rebuild::TextSettings text;text.content="Primeiro balão";
        CHECK(doc.addTextLayer("Vetorial",text));
        text.content="Segundo balão";text.position={32,80};
        CHECK(doc.addTextObject(doc.activeLayer(),text));
        QString error;CHECK(doc.saveProject(first,&error));
        CHECK(doc.saveProject(second,&error));
        QSettings().setValue("gallery/paths",QStringList{first,second});
        editor::GalleryPage::remember(first,doc.projection(),{});
        editor::GalleryPage::remember(second,doc.projection(),{});
    }
    auto settle=[](){QEventLoop loop;QTimer::singleShot(80,&loop,&QEventLoop::quit);loop.exec();QApplication::processEvents();};
    auto window=std::make_unique<EditorWindow>();
    window->show();settle();
    auto *home=window->findChild<QWidget*>("studioHome");
    auto *recentArt=window->findChild<QListWidget*>("recentArt");
    auto *enter=window->findChild<QPushButton*>("enterGallery");
    auto *backHome=window->findChild<QPushButton*>("galleryHome");
    CHECK(home&&home->isVisible()&&recentArt&&recentArt->count()==2&&enter&&backHome);
    const auto homeCapture=qEnvironmentVariable("REBUILD_UI_SCREENSHOT");
    if(!homeCapture.isEmpty())CHECK(window->grab().save(QFileInfo(homeCapture).absolutePath()+"/gallery-home.png","PNG"));
    enter->click();settle();CHECK(!home->isVisible());
    backHome->click();settle();CHECK(home->isVisible());
    enter->click();settle();
    auto *library=window->findChild<QWidget*>("projectLibrary");
    auto *list=window->findChild<QListWidget*>("galleryList");
    auto *up=window->findChild<QPushButton*>("galleryUp");
    auto *make=window->findChild<QPushButton*>("galleryNewFolder");
    auto *move=window->findChild<QPushButton*>("galleryMove");
    auto *open=window->findChild<QPushButton*>("galleryOpenSelected");
    auto *create=window->findChild<QPushButton*>("galleryNew");
    auto *resume=window->findChild<QPushButton*>("galleryClose");
    auto *canvas=static_cast<CanvasView*>(window->findChild<QWidget*>("drawingCanvas"));
    CHECK(library&&list&&up&&make&&move&&open&&create&&resume&&canvas);
    CHECK(library->isVisible()&&!canvas->isVisible()&&list->count()==2);
    auto *selectionBar=window->findChild<QWidget*>("gallerySelectionBar");
    CHECK(selectionBar);
    list->clearSelection();settle();
    const int galleryWidth=list->width();
    CHECK(!selectionBar->isVisible()&&galleryWidth>library->width()-60);
    list->setCurrentRow(0);settle();
    CHECK(selectionBar->isVisible()&&open->isVisible()&&move->isVisible()&&list->width()==galleryWidth);
    const auto *viewButton=window->findChild<QPushButton*>("galleryView");
    CHECK(viewButton&&viewButton->isVisible());
    list->clearSelection();settle();CHECK(!selectionBar->isVisible()&&!move->isVisible());
    const auto entries=[&](const QString &name){return list->findItems(name,Qt::MatchExactly);};
    const auto createFolder=[&](const QString &name){
        bool handled=false;
        QTimer::singleShot(0,window.get(),[&]{
            if(auto *dialog=qobject_cast<QInputDialog*>(QApplication::activeModalWidget())){
                dialog->setTextValue(name);handled=true;dialog->accept();
            }
        });
        make->click();return handled;
    };
    // Three nested levels with real navigation and multi-selection moves.
    for(const auto &name:QStringList{"Quadrinhos","Capítulo 1","Página 1"}){
        CHECK(createFolder(name));const auto items=entries(name);CHECK(items.size()==1);
        list->setCurrentItem(items.first());open->click();
    }
    CHECK(list->count()==0);
    for(int k=0;k<3;++k)up->click();
    CHECK(!up->isEnabled()&&list->count()==3);
    list->clearSelection();
    for(const auto &name:QStringList{"Quadrinho","Estudo"}){
        const auto found=entries(name);CHECK(found.size()==1);found.first()->setSelected(true);
    }
    CHECK(move->isEnabled()&&move->isVisible()&&list->selectedItems().size()==2&&!viewButton->isVisible()&&!open->isVisible());
    bool choseFolder=false;
    QTimer::singleShot(0,window.get(),[&]{
        if(auto *dialog=qobject_cast<QInputDialog*>(QApplication::activeModalWidget())){
            dialog->setTextValue("Quadrinhos/Capítulo 1/Página 1");choseFolder=true;dialog->accept();
        }
    });
    move->click();CHECK(choseFolder&&list->count()==1);
    for(const auto &name:QStringList{"Quadrinhos","Capítulo 1","Página 1"}){
        const auto found=entries(name);CHECK(found.size()==1);list->setCurrentItem(found.first());open->click();
    }
    CHECK(list->count()==2&&QFileInfo::exists(first)&&QFileInfo::exists(second));
    // A transparent corner must be visibly light, rather than black text
    // composited directly over the dark library background.
    const auto thumbnail=list->item(0)->icon().pixmap(160,116).toImage();
    CHECK(!thumbnail.isNull()&&thumbnail.pixelColor(20,15).lightness()>180);
    const QString capture=qEnvironmentVariable("REBUILD_UI_SCREENSHOT");
    if(!capture.isEmpty()){
        settle();CHECK(window->grab().save(QFileInfo(capture).absolutePath()+"/gallery-library.png","PNG"));
        list->setCurrentRow(0);settle();
        CHECK(window->grab().save(QFileInfo(capture).absolutePath()+"/gallery-selection.png","PNG"));
        list->clearSelection();settle();
    }
    window->resize(800,540);settle();
    CHECK(window->width()<=820&&list->viewport()->width()>240&&list->viewport()->height()>180);
    window->resize(1280,850);settle();
    // Cancel the new-canvas flow without touching the catalogue or session.
    bool cancelledCreation=false;
    QTimer::singleShot(0,window.get(),[&]{
        if(auto *dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget())){
            cancelledCreation=dialog->objectName()=="newCanvasDialog";dialog->reject();
        }
    });
    create->click();settle();CHECK(cancelledCreation&&library->isVisible()&&list->count()==2);
    // Create by a real preset and orientation, saved in the chosen folder.
    bool chosePreset=false;
    QTimer::singleShot(0,window.get(),[&]{
        auto *dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog)return;
        auto *preset=dialog->findChild<QListWidget*>("canvasSizePreset");
        auto *swap=dialog->findChild<QPushButton*>("canvasSwapOrientation");
        auto *w=dialog->findChild<QSpinBox*>("canvasWidth"),*h=dialog->findChild<QSpinBox*>("canvasHeight");
        auto *preview=dialog->findChild<QWidget*>("canvasSizePreview");
        auto *dimensions=dialog->findChild<QLabel*>("canvasPreviewDimensions");
        auto *confirm=dialog->findChild<QPushButton*>("canvasCreate");
        if(preset&&swap&&w&&h&&preview&&dimensions&&confirm){
            auto choose=[&](QSize size){
                for(int row=0;row<preset->count();++row)
                    if(preset->item(row)->data(Qt::UserRole).toSize()==size){preset->setCurrentRow(row);return true;}
                return false;
            };
            bool valid=preview->isVisible()&&choose({2480,3508})&&w->value()==2480&&h->value()==3508;
            valid=valid&&choose({690,4096})&&dimensions->text().contains("690 × 4096");
            w->setValue(800);
            valid=valid&&preset->currentRow()==0&&dimensions->text().contains("800 × 4096");
            valid=valid&&choose({1024,768});
            swap->click();
            chosePreset=valid&&w->value()==768&&h->value()==1024&&dimensions->text().contains("768 × 1024");
            if(!capture.isEmpty()){settle();dialog->grab().save(QFileInfo(capture).absolutePath()+"/gallery-new-canvas.png","PNG");}
            confirm->click();
        }else dialog->reject();
    });
    create->click();settle();
    CHECK(chosePreset&&canvas->isVisible()&&!library->isVisible());
    CHECK(qAbs(canvas->canvasRect().width()/canvas->zoom()-768)<1&&qAbs(canvas->canvasRect().height()/canvas->zoom()-1024)<1);
    const auto managed=QSettings().value("gallery/paths").toStringList().first();
    CHECK(QFileInfo(managed).isFile()&&managed!=first&&managed!=second);
    auto *gallery=window->findChild<QPushButton*>("projectGallery");
    auto *history=window->findChild<QListWidget*>("historyList");
    CHECK(gallery&&history);
    stroke(canvas,{20,30},{120,130});CHECK(history->currentRow()==1);
    const int oldHistory=history->currentRow();const qreal oldZoom=canvas->zoom();
    gallery->click();settle();CHECK(library->isVisible()&&list->count()==3);
    CHECK(window->findChild<QLabel*>("gallerySession")->text().contains("não salvas"));
    const auto found=entries("Quadrinho");CHECK(found.size()==1);
    list->setCurrentItem(found.first());
    // Cancel switching works without losing a single stroke.
    bool cancelled=false;
    QTimer::singleShot(0,window.get(),[&]{
        if(auto *dialog=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())){
            cancelled=true;dialog->button(QMessageBox::Cancel)->click();
        }
    });
    open->click();CHECK(cancelled&&library->isVisible());
    resume->click();settle();CHECK(canvas->isVisible()&&history->currentRow()==oldHistory&&qAbs(canvas->zoom()-oldZoom)<.01);
    // Save through the editor, return and reopen the same project.
    auto *save=window->findChild<QAction*>("saveProjectAction");
    CHECK(save);save->trigger();gallery->click();settle();
    CHECK(!window->findChild<QLabel*>("gallerySession")->text().contains("não salvas"));
    list->setCurrentItem(entries("Quadrinho").first());open->click();settle();
    CHECK(canvas->isVisible()&&window->findChild<QListWidget*>("layerList")->count()==2);
    gallery->click();settle();CHECK(list->count()==3);
    // Reopen a new window: folder, original files, native editable objects
    // and newly created project are persistent, not an in-memory list.
    window.reset();
    window=std::make_unique<EditorWindow>();window->show();settle();
    CHECK(window->findChild<QPushButton*>("enterGallery"));
    window->findChild<QPushButton*>("enterGallery")->click();settle();
    list=window->findChild<QListWidget*>("galleryList");
    CHECK(list&&list->count()==3&&window->findChild<QLabel*>("galleryBreadcrumb")->text().contains("Página 1"));
    const auto a=rebuild::Document::openProject(first);CHECK(a&&a->isTextLayer(1)&&a->textObjectCount(1)==2);
    CHECK(a->textObject(1,0)->content=="Primeiro balão"&&a->textObject(1,1)->content=="Segundo balão");
    const auto b=rebuild::Document::openProject(managed);CHECK(b&&b->size()==QSize(768,1024));
    CHECK(QFile::remove(managed));
    std::fprintf(stderr,"PASS gallery\n");return 0;
}
static int galleryManagementTest(){
    QTemporaryDir temp;CHECK(temp.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
    const QString original=temp.filePath("Original.rebuild"),other=temp.filePath("Outra.rebuild");
    {
        rebuild::Document doc(192,144);rebuild::TextSettings text;text.content="Primeiro";
        CHECK(doc.addTextLayer("Vetorial",text));text.content="Segundo";text.position={18,80};
        CHECK(doc.addTextObject(1,text));QString error;CHECK(doc.saveProject(original,&error));CHECK(doc.saveRecovery(original,&error));
        editor::GalleryPage::remember(original,doc.projection(),{});
        rebuild::Document second(128,96);CHECK(second.saveProject(other,&error));editor::GalleryPage::remember(other,second.projection(),{});
    }
    auto bytes=[](const QString &path){QFile file(path);if(!file.open(QIODevice::ReadOnly))return QByteArray();return file.readAll();};
    const auto saved=bytes(original);CHECK(!saved.isEmpty());
    auto settle=[](){QEventLoop loop;QTimer::singleShot(80,&loop,&QEventLoop::quit);loop.exec();QApplication::processEvents();};
    auto window=std::make_unique<EditorWindow>();window->show();settle();
    CHECK(window->findChild<QPushButton*>("enterGallery"));
    window->findChild<QPushButton*>("enterGallery")->click();settle();
    auto *list=window->findChild<QListWidget*>("galleryList");
    auto *rename=window->findChild<QAction*>("galleryRename"),*duplicate=window->findChild<QAction*>("galleryDuplicate");
    auto *trash=window->findChild<QAction*>("galleryTrash"),*restore=window->findChild<QAction*>("galleryRestore");
    auto *toggle=window->findChild<QPushButton*>("galleryTrashToggle");
    auto *view=window->findChild<QPushButton*>("galleryView"),*exportButton=window->findChild<QPushButton*>("galleryExport");
    auto *resume=window->findChild<QPushButton*>("galleryClose"),*gallery=window->findChild<QPushButton*>("projectGallery");
    auto *canvas=static_cast<CanvasView*>(window->findChild<QWidget*>("drawingCanvas"));
    auto *history=window->findChild<QListWidget*>("historyList");
    CHECK(list&&rename&&duplicate&&trash&&restore&&toggle&&view&&exportButton&&resume&&gallery&&canvas&&history);
    auto pick=[&](const QString &name){auto found=list->findItems(name,Qt::MatchExactly);if(found.size()!=1)return false;list->clearSelection();list->setCurrentItem(found.first());return true;};
    auto textInput=[&](const QString &value){
        QTimer::singleShot(0,window.get(),[value]{
            auto *dialog=qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            if(dialog){dialog->setTextValue(value);dialog->accept();}
        });
    };
    CHECK(pick("Original")&&rename->isEnabled());textInput("Capítulo final");rename->trigger();
    CHECK(pick("Capítulo final")&&QFileInfo::exists(original)&&bytes(original)==saved);
    duplicate->trigger();
    CHECK(list->count()==3&&pick("Capítulo final — cópia"));
    const auto copied=list->currentItem()->data(Qt::UserRole).toString();
    CHECK(copied!=original&&QFileInfo(copied).isFile()&&bytes(copied)==saved&&!rebuild::Document::hasRecovery(copied));
    {
        auto doc=rebuild::Document::openProject(copied);CHECK(doc&&doc->textObjectCount(1)==2);
        auto text=doc->textObject(1,0).value();text.content="Cópia independente";
        CHECK(doc->selectTextObject(1,0)&&doc->setTextLayer(1,text)&&doc->saveProject(copied));
        CHECK(bytes(original)==saved);
    }
    // The library is reversible: neither source nor recovery is deleted.
    const auto selectAlso=list->findItems("Capítulo final",Qt::MatchExactly);
    CHECK(selectAlso.size()==1);selectAlso.first()->setSelected(true);
    CHECK(trash->isEnabled()&&list->selectedItems().size()==2);
    bool confirmed=false;
    QTimer::singleShot(0,window.get(),[&]{if(auto *box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())){confirmed=true;box->button(QMessageBox::Yes)->click();}});
    trash->trigger();CHECK(confirmed&&list->count()==1&&QFileInfo::exists(copied)&&bytes(original)==saved&&rebuild::Document::hasRecovery(original));
    toggle->click();CHECK(list->count()==2&&!view->isEnabled());
    window.reset();window=std::make_unique<EditorWindow>();window->show();settle();
    CHECK(window->findChild<QPushButton*>("enterGallery"));
    window->findChild<QPushButton*>("enterGallery")->click();settle();
    list=window->findChild<QListWidget*>("galleryList");
    toggle=window->findChild<QPushButton*>("galleryTrashToggle");restore=window->findChild<QAction*>("galleryRestore");
    CHECK(list->count()==1);toggle->click();CHECK(list->count()==2);
    list->selectAll();CHECK(restore->isEnabled());restore->trigger();CHECK(list->count()==0);
    toggle->click();CHECK(list->count()==3&&pick("Capítulo final"));
    // Rename a virtual folder including descendants and project membership.
    auto *make=window->findChild<QPushButton*>("galleryNewFolder"),*move=window->findChild<QPushButton*>("galleryMove"),*open=window->findChild<QPushButton*>("galleryOpenSelected"),*up=window->findChild<QPushButton*>("galleryUp");
    rename=window->findChild<QAction*>("galleryRename");
    CHECK(make&&move&&open&&up&&rename);
    textInput("Coleção");make->click();CHECK(pick("Coleção"));open->click();
    textInput("Páginas");make->click();up->click();CHECK(pick("Capítulo final"));
    textInput("Coleção/Páginas");move->click();CHECK(pick("Coleção"));
    textInput("Quadrinhos");rename->trigger();CHECK(pick("Quadrinhos"));open->click();
    CHECK(pick("Páginas"));open->click();CHECK(list->count()==1&&pick("Capítulo final"));
    up->click();up->click();
    // Preview/exchange/export operate on the saved document and never replace
    // an unsaved editor session or change the original project byte stream.
    resume=window->findChild<QPushButton*>("galleryClose");gallery=window->findChild<QPushButton*>("projectGallery");
    canvas=static_cast<CanvasView*>(window->findChild<QWidget*>("drawingCanvas"));history=window->findChild<QListWidget*>("historyList");
    view=window->findChild<QPushButton*>("galleryView");exportButton=window->findChild<QPushButton*>("galleryExport");
    CHECK(resume&&gallery&&canvas&&history&&view&&exportButton);
    resume->click();settle();stroke(canvas,{20,30},{120,130});const int undo=history->currentRow();CHECK(undo==1);
    gallery->click();settle();CHECK(window->findChild<QLabel*>("gallerySession")->text().contains("não salvas"));
    CHECK(pick("Outra")&&view->isEnabled());
    const QString exported=temp.filePath("visualizacao.png"),direct=temp.filePath("direto.png");
    const QString capture=qEnvironmentVariable("REBUILD_UI_SCREENSHOT");
    bool navigation=false,realSize=false,exportDialog=false,closed=false;
    QTimer::singleShot(0,window.get(),[&]{
        auto *viewer=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!viewer||viewer->objectName()!="galleryViewer"){if(viewer)viewer->reject();return;}
        auto *prev=viewer->findChild<QPushButton*>("galleryPrevious"),*next=viewer->findChild<QPushButton*>("galleryNext"),*zoom=viewer->findChild<QPushButton*>("galleryViewerZoom");
        auto *art=viewer->findChild<QLabel*>("galleryViewerArt"),*title=viewer->findChild<QLabel*>("galleryViewerTitle");
        auto *exportPic=viewer->findChild<QPushButton*>("galleryViewerExport"),*back=viewer->findChild<QPushButton*>("galleryViewerClose");
        if(prev&&next&&zoom&&art&&title&&exportPic&&back){
            // Both visible projects are in the root; navigation changes the loaded source.
            const QString before=title->text();
            if(prev->isEnabled())prev->click();else next->click();
            navigation=title->text()!=before;
            settle();if(!capture.isEmpty())viewer->grab().save(QFileInfo(capture).absolutePath()+"/gallery-viewer.png","PNG");
            if(prev->isEnabled())prev->click();else next->click();
            // Return specifically to Outra (128×96).
            if(!title->text().contains("Outra")){
                if(next->isEnabled())next->click();else if(prev->isEnabled())prev->click();
            }
            zoom->click();realSize=art->pixmap().size()==QSize(128,96);
            zoom->click();settle();
            QTimer::singleShot(0,viewer,[&]{
                if(auto *dialog=qobject_cast<QFileDialog*>(QApplication::activeModalWidget())){
                    dialog->selectNameFilter("PNG (*.png)");dialog->selectFile(exported);exportDialog=true;static_cast<QDialog*>(dialog)->accept();
                }
            });
            exportPic->click();back->click();closed=true;
        }else viewer->reject();
    });
    view->click();CHECK(navigation&&realSize&&exportDialog&&closed&&QImage(exported).size()==QSize(128,96));
    CHECK(pick("Outra")&&exportButton->isEnabled());
    bool directDialog=false;
    QTimer::singleShot(0,window.get(),[&]{if(auto *dialog=qobject_cast<QFileDialog*>(QApplication::activeModalWidget())){dialog->selectNameFilter("PNG (*.png)");dialog->selectFile(direct);directDialog=true;static_cast<QDialog*>(dialog)->accept();}});
    exportButton->click();CHECK(directDialog&&QImage(direct).size()==QSize(128,96));
    CHECK(bytes(original)==saved&&rebuild::Document::hasRecovery(original));
    resume->click();settle();CHECK(history->currentRow()==undo&&canvas->isVisible());
    CHECK(QFile::remove(copied));
    std::fprintf(stderr,"PASS gallery_management\n");return 0;
}
static int layerPanelTest(){
    EditorWindow window(false);window.show();
    auto settle=[](){QEventLoop loop;QTimer::singleShot(80,&loop,&QEventLoop::quit);loop.exec();QApplication::processEvents();};
    settle();
    auto *canvas=static_cast<CanvasView*>(window.findChild<QWidget*>("drawingCanvas"));
    auto *layers=static_cast<LayerList*>(window.findChild<QListWidget*>("layerList"));
    auto *history=window.findChild<QListWidget*>("historyList");
    auto *show=window.findChild<QPushButton*>("toggleLayers"),*add=window.findChild<QPushButton*>("addLayer");
    auto *vector=window.findChild<QPushButton*>("addVectorLayer"),*undo=window.findChild<QPushButton*>("undoButton");
    auto *slider=window.findChild<QSlider*>("layerOpacitySlider");auto *spin=window.findChild<QSpinBox*>("layerOpacity");
    auto *mode=window.findChild<QComboBox*>("blendMode");auto *alpha=window.findChild<QCheckBox*>("alphaLock"),*clip=window.findChild<QCheckBox*>("layerClip");
    auto *duplicate=window.findChild<QAction*>("layerDuplicateAction"),*clear=window.findChild<QAction*>("layerClearAction");
    auto *rasterize=window.findChild<QAction*>("layerRasterizeAction");
    CHECK(canvas&&layers&&history&&show&&add&&vector&&undo&&slider&&spin&&mode&&alpha&&clip&&duplicate&&clear&&rasterize);
    show->click();settle();CHECK(layers->isVisible()&&slider->isVisible());
    const auto base=layers->item(0)->data(LayerList::NameRole).toString();
    auto sample=[&](QPointF doc){
        const auto position=(canvas->canvasRect().topLeft()+doc*canvas->zoom()).toPoint();
        return canvas->grab().toImage().pixelColor(position);
    };
    canvas->brush.color=Qt::black;stroke(canvas,{80,100},{180,100});
    CHECK(sample({130,100}).lightness()<40);
    add->click();const auto paint=layers->item(0)->data(LayerList::NameRole).toString();
    canvas->brush.color=Qt::red;stroke(canvas,{260,260},{360,260});
    vector->click();settle();CHECK(layers->count()==3&&layers->currentRow()==0);
    const auto vectorName=layers->item(0)->data(LayerList::NameRole).toString();
    CHECK(layers->item(0)->data(LayerList::FlagsRole).toString().contains("Vetor")&&rasterize->isEnabled()&&!clear->isEnabled());
    auto pointer=[&](QEvent::Type type,QPoint pos,Qt::MouseButton button,Qt::MouseButtons buttons){
        QMouseEvent e(type,QPointF(pos),QPointF(layers->viewport()->mapToGlobal(pos)),button,buttons,Qt::NoModifier);
        QApplication::sendEvent(layers->viewport(),&e);
    };
    auto clickRow=[&](QPoint pos){
        pointer(QEvent::MouseButtonPress,pos,Qt::LeftButton,Qt::LeftButton);
        pointer(QEvent::MouseButtonRelease,pos,Qt::LeftButton,Qt::NoButton);settle();
    };
    auto eye=[&](int row){return LayerList::visibilityRect(layers->visualItemRect(layers->item(row))).center();};
    auto grip=[&](int row){return LayerList::gripRect(layers->visualItemRect(layers->item(row))).center();};
    auto name=[&](int row){return layers->item(row)->data(LayerList::NameRole).toString();};
    auto visible=[&](int row){return layers->item(row)->data(LayerList::VisibleRole).toBool();};
    auto flags=[&](int row){return layers->item(row)->data(LayerList::FlagsRole).toString();};
    int before=history->currentRow();const auto oldCanvas=canvas->canvasRect();
    const QPoint hide=eye(2);CHECK(layers->viewport()->rect().contains(hide));
    clickRow(hide);
    CHECK(!visible(2)&&layers->currentRow()==0&&history->currentRow()==before+1);
    CHECK(sample({130,100}).lightness()>120&&canvas->canvasRect()==oldCanvas);
    undo->click();settle();CHECK(visible(2)&&sample({130,100}).lightness()<40);
    // Move an unselected layer through the actual grip. Native order and
    // active layer identity must agree; escape cancels without an edit.
    before=history->currentRow();
    auto from=grip(2),to=grip(0);
    pointer(QEvent::MouseButtonPress,from,Qt::LeftButton,Qt::LeftButton);
    pointer(QEvent::MouseMove,to,Qt::NoButton,Qt::LeftButton);
    QKeyEvent escape(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);QApplication::sendEvent(layers,&escape);
    pointer(QEvent::MouseButtonRelease,to,Qt::LeftButton,Qt::NoButton);
    CHECK(history->currentRow()==before&&name(2)==base);
    pointer(QEvent::MouseButtonPress,from,Qt::LeftButton,Qt::LeftButton);
    pointer(QEvent::MouseMove,to,Qt::NoButton,Qt::LeftButton);
    pointer(QEvent::MouseButtonRelease,to,Qt::LeftButton,Qt::NoButton);settle();
    CHECK(name(0)==base&&name(1)==vectorName&&name(2)==paint&&layers->currentRow()==1&&history->currentRow()==before+1);
    undo->click();settle();CHECK(name(0)==vectorName&&name(2)==base&&layers->currentRow()==0);
    // Selection itself does not enter the history.
    before=history->currentRow();
    clickRow(layers->visualItemRect(layers->item(1)).center());
    CHECK(layers->currentRow()==1&&history->currentRow()==before&&!rasterize->isEnabled()&&clear->isEnabled());
    slider->setSliderDown(true);slider->setValue(80);slider->setValue(60);slider->setValue(37);
    CHECK(spin->value()==37&&history->currentRow()==before);
    slider->setSliderDown(false);settle();
    CHECK(history->currentRow()==before+1&&layers->item(1)->data(LayerList::SummaryRole).toString().startsWith("37%"));
    undo->click();settle();CHECK(spin->value()==100&&slider->value()==100);
    mode->setCurrentIndex(mode->findData("multiply"));settle();
    CHECK(layers->item(1)->data(LayerList::SummaryRole).toString().contains("Multiplicar"));
    alpha->setChecked(true);clip->setChecked(true);settle();
    CHECK(flags(1).contains("Alfa")&&flags(1).contains("Recorte")&&!clear->isEnabled());
    const QString capture=qEnvironmentVariable("REBUILD_UI_SCREENSHOT");
    if(!capture.isEmpty())CHECK(window.grab().save(QFileInfo(capture).absolutePath()+"/workspace-layers.png","PNG"));
    before=layers->count();duplicate->trigger();settle();CHECK(layers->count()==before+1);
    undo->click();settle();CHECK(layers->count()==before);
    // Scroll a longer stack and toggle a lower row without jumping to the
    // active layer or changing selection.
    for(int i=0;i<9;++i)add->click();
    settle();CHECK(layers->count()==12);
    layers->scrollToBottom();settle();const int scrollbar=layers->verticalScrollBar()->value();
    CHECK(scrollbar>0&&layers->viewport()->rect().contains(eye(11)));
    const auto selected=layers->currentItem()->data(LayerList::NameRole).toString();
    const bool wasVisible=visible(11);before=history->currentRow();clickRow(eye(11));
    CHECK(visible(11)!=wasVisible&&layers->currentItem()->data(LayerList::NameRole).toString()==selected&&history->currentRow()==before+1);
    CHECK(layers->verticalScrollBar()->value()==scrollbar);
    window.resize(800,540);settle();
    CHECK(window.width()<=820&&layers->width()>170);
    if(!capture.isEmpty())CHECK(window.grab().save(QFileInfo(capture).absolutePath()+"/workspace-layers-small.png","PNG"));
    std::fprintf(stderr,"PASS layer_panel\n");return 0;
}
static int textWorkflowTest(){
    QTemporaryDir temp;CHECK(temp.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
    const QString path=temp.filePath("Balões.rebuild");
    {
        rebuild::Document initial(1024,768);
        CHECK(initial.saveProject(path));editor::GalleryPage::remember(path,initial.projection(),{});
    }
    EditorWindow window;window.show();
    auto settle=[](int ms=80){QEventLoop loop;QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec();QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);QApplication::processEvents();};
    settle();
    CHECK(window.findChild<QPushButton*>("enterGallery"));
    window.findChild<QPushButton*>("enterGallery")->click();settle();
    auto *gallery=window.findChild<QListWidget*>("galleryList");
    auto *open=window.findChild<QPushButton*>("galleryOpenSelected");
    CHECK(gallery&&open&&gallery->count()==1);gallery->setCurrentRow(0);open->click();settle();
    auto *canvas=static_cast<CanvasView*>(window.findChild<QWidget*>("drawingCanvas"));
    auto *layers=window.findChild<QListWidget*>("layerList"),*history=window.findChild<QListWidget*>("historyList");
    auto *tool=window.findChild<QToolButton*>("toolText"),*move=window.findChild<QToolButton*>("toolMove"),*brush=window.findChild<QToolButton*>("toolBrush");
    auto *insert=window.findChild<QPushButton*>("newTextObject"),*edit=window.findChild<QPushButton*>("contextEditText");
    auto *copy=window.findChild<QPushButton*>("contextDuplicateText"),*remove=window.findChild<QPushButton*>("contextDeleteText");
    auto *transform=window.findChild<QPushButton*>("contextMoveText"),*undo=window.findChild<QPushButton*>("undoButton"),*redo=window.findChild<QPushButton*>("redoButton");
    auto *objects=window.findChild<QComboBox*>("textContextObjects");
    CHECK(canvas&&layers&&history&&tool&&move&&brush&&insert&&edit&&copy&&remove&&transform&&undo&&redo&&objects);
    CHECK(canvas->isVisible()&&layers->count()==1&&!layers->isVisible());
    tool->click();settle();CHECK(insert->isVisible()&&!edit->isEnabled());
    insert->click();CHECK(insert->isChecked()&&history->currentRow()==0);
    QKeyEvent esc(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);QApplication::sendEvent(canvas,&esc);
    CHECK(!insert->isChecked()&&layers->count()==1);
    // Choose a precise insertion point instead of a fixed default.
    insert->click();stroke(canvas,{140,180},{140,180});settle();
    auto input=[&]{return window.findChild<QTextEdit*>("canvasTextInput");};
    auto apply=[&]{return window.findChild<QPushButton*>("applyTextObject");};
    auto cancel=[&]{return window.findChild<QPushButton*>("cancelTextObject");};
    CHECK(input()&&apply()&&cancel()&&!insert->isChecked()&&!copy->isEnabled());
    const QImage before=canvas->grab().toImage();
    input()->setPlainText("Primeiro balão");
    auto *size=window.findChild<QDoubleSpinBox*>("textSize");
    auto *weight=window.findChild<QComboBox*>("textWeight");
    CHECK(size&&weight);size->setValue(36);weight->setCurrentIndex(weight->findData(600));settle(300);
    CHECK(canvas->grab().toImage()!=before&&history->currentRow()==0&&layers->count()==1);
    brush->click();CHECK(tool->isChecked()&&input()->isVisible());
    apply()->click();settle();CHECK(!input()&&layers->count()==2&&objects->count()==1&&history->currentRow()==1);
    const auto firstBounds=canvas->transformBounds();CHECK(!firstBounds.isEmpty());
    // Force a new object even when the pointer intersects another object.
    insert->click();stroke(canvas,firstBounds.center(),firstBounds.center());settle();
    CHECK(input()&&input()->toPlainText().isEmpty());input()->setPlainText("Sobreposto");
    apply()->click();settle();CHECK(objects->count()==2&&layers->count()==2&&history->currentRow()==2);
    auto choose=[&](int index){objects->setCurrentIndex(index);QMetaObject::invokeMethod(objects,"activated",Qt::DirectConnection,Q_ARG(int,index));settle();};
    choose(0);CHECK(objects->currentIndex()==0&&canvas->transformBounds()==firstBounds&&history->currentRow()==2);
    copy->click();settle();CHECK(objects->count()==3&&objects->currentIndex()==2&&history->currentRow()==3);
    CHECK(canvas->transformBounds()!=firstBounds);
    edit->click();settle();CHECK(input()&&input()->toPlainText()=="Primeiro balão");
    CHECK(window.findChild<QDoubleSpinBox*>("textSize")->value()==36&&window.findChild<QComboBox*>("textWeight")->currentData().toInt()==600);
    input()->setPlainText("Não confirmar");settle(300);
    cancel()->click();settle();CHECK(!input()&&objects->itemText(2).contains("Primeiro balão")&&history->currentRow()==3);
    edit->click();settle();CHECK(input());
    input()->setPlainText("Terceiro balão");
    auto cursor=input()->textCursor();cursor.setPosition(0);cursor.setPosition(8,QTextCursor::KeepAnchor);input()->setTextCursor(cursor);
    auto *bold=window.findChild<QPushButton*>("textSpanBold"),*italic=window.findChild<QPushButton*>("textSpanItalic"),
         *clear=window.findChild<QPushButton*>("textSpanClear");
    CHECK(bold&&italic&&clear&&bold->isEnabled());bold->click();italic->click();clear->click();bold->click();italic->click();
    auto *tabs=window.findChild<QTabWidget*>("textStyleTabs");CHECK(tabs&&tabs->count()==4);
    tabs->setCurrentIndex(1);
    window.findChild<QDoubleSpinBox*>("textOutlineWidth")->setValue(2.5);
    tabs->setCurrentIndex(2);
    window.findChild<QComboBox*>("textAlignment")->setCurrentIndex(1);
    window.findChild<QDoubleSpinBox*>("textLetterSpacing")->setValue(2.5);
    tabs->setCurrentIndex(3);
    auto *back=window.findChild<QCheckBox*>("textBackgroundEnabled");
    auto *marginX=window.findChild<QDoubleSpinBox*>("textMarginX"),*marginY=window.findChild<QDoubleSpinBox*>("textMarginY");
    CHECK(back&&marginX&&marginY);back->setChecked(true);marginX->setValue(14);marginY->setValue(10);
    settle(300);
    const QString capture=qEnvironmentVariable("REBUILD_UI_SCREENSHOT");
    if(!capture.isEmpty())CHECK(window.grab().save(QFileInfo(capture).absolutePath()+"/workspace-text.png","PNG"));
    window.resize(800,540);settle();
    auto *panel=window.findChild<QWidget*>("canvasTextEditor");
    CHECK(panel&&canvas->geometry().contains(panel->geometry())&&apply()->isVisible());
    if(!capture.isEmpty())CHECK(window.grab().save(QFileInfo(capture).absolutePath()+"/workspace-text-small.png","PNG"));
    apply()->click();settle();CHECK(objects->count()==3&&objects->itemText(2).contains("Terceiro balão")&&history->currentRow()==4);
    window.resize(1280,850);settle();
    transform->click();settle();CHECK(move->isChecked());
    const auto bounds=canvas->transformBounds();CHECK(!bounds.isEmpty());
    stroke(canvas,bounds.center(),bounds.center()+QPointF(90,50));settle();
    CHECK(history->currentRow()==5&&QLineF(canvas->transformBounds().center(),bounds.center()+QPointF(90,50)).length()<3);
    tool->click();settle();CHECK(objects->currentIndex()==2);
    remove->click();settle();CHECK(objects->count()==2&&history->currentRow()==6);
    undo->click();settle();CHECK(objects->count()==3&&history->currentRow()==5);
    redo->click();settle();CHECK(objects->count()==2);undo->click();settle();CHECK(objects->count()==3);
    auto *sendBack=window.findChild<QAction*>("objectSendBack"),*bringFront=window.findChild<QAction*>("objectBringFront");
    CHECK(sendBack&&bringFront&&objects->currentIndex()==2&&sendBack->isEnabled());
    sendBack->trigger();settle();CHECK(objects->currentIndex()==0&&objects->itemText(0).contains("Terceiro balão")&&history->currentRow()==6&&bringFront->isEnabled()&&!sendBack->isEnabled());
    bringFront->trigger();settle();CHECK(objects->currentIndex()==2&&objects->itemText(2).contains("Terceiro balão")&&history->currentRow()==7);
    undo->click();settle();CHECK(objects->currentIndex()==0&&history->currentRow()==6);
    redo->click();settle();CHECK(objects->currentIndex()==2&&history->currentRow()==7);
    auto *save=window.findChild<QAction*>("saveProjectAction");
    CHECK(save);save->trigger();settle();
    auto doc=rebuild::Document::openProject(path);CHECK(doc&&doc->layers().size()==2&&doc->textObjectCount(1)==3);
    const auto one=doc->textObject(1,0),two=doc->textObject(1,1),three=doc->textObject(1,2);
    CHECK(one&&two&&three&&one->content=="Primeiro balão"&&two->content=="Sobreposto"&&three->content=="Terceiro balão");
    CHECK(one->fontWeight==600&&one->fontSize==36&&one->outlineWidth==0&&one->alignment==rebuild::TextAlignment::Left);
    CHECK(three->fontWeight==600&&three->fontSize==36&&three->outlineWidth==2.5&&three->letterSpacing==2.5&&three->alignment==rebuild::TextAlignment::Center);
    CHECK(one->backgroundColor.alpha()==0&&two->backgroundColor.alpha()==0&&three->backgroundColor==QColor(Qt::white)&&three->marginX==14&&three->marginY==10);
    CHECK(QLineF(one->position,QPointF(140,180)).length()<2&&QLineF(one->position,three->position).length()>30);
    CHECK(one->spans.isEmpty()&&two->spans.isEmpty()&&three->spans.size()==1);
    CHECK(three->spans[0].start==0&&three->spans[0].length==8&&three->spans[0].weight==700&&three->spans[0].italic==1);
    // Re-edit a committed span, change direction and save again.
    edit->click();settle();CHECK(input()&&input()->toPlainText()=="Terceiro balão");
    auto *writing=window.findChild<QComboBox*>("textWritingMode");CHECK(writing&&writing->currentIndex()==0);
    writing->setCurrentIndex(1);settle(300);apply()->click();settle();CHECK(!input());
    save->trigger();settle();doc=rebuild::Document::openProject(path);CHECK(doc);
    const auto vertical=doc->textObject(1,2);
    CHECK(vertical&&vertical->writingMode==rebuild::TextWritingMode::VerticalRightToLeft&&vertical->spans.size()==1);
    CHECK(vertical->spans[0].length==8&&vertical->spans[0].weight==700&&vertical->spans[0].italic==1);
    std::fprintf(stderr,"PASS text_workflow\n");return 0;
}
int main(int argc,char **argv){
    std::fprintf(stderr,"REBUILD_SMOKE_ENTERED_MAIN\n");std::fflush(stderr);
    if(argc==2&&std::strcmp(argv[1],"--list")==0){std::puts("workspace gallery gallery_management layer_panel text_workflow");return 0;}
    QApplication app(argc,argv);app.setOrganizationName("RebuildStudio");app.setApplicationName("RebuildStudioUiTest");
    QStandardPaths::setTestModeEnabled(true);
    if(argc==2&&std::strcmp(argv[1],"gallery")==0)return galleryTest();
    if(argc==2&&std::strcmp(argv[1],"gallery_management")==0)return galleryManagementTest();
    if(argc==2&&std::strcmp(argv[1],"layer_panel")==0)return layerPanelTest();
    if(argc==2&&std::strcmp(argv[1],"text_workflow")==0)return textWorkflowTest();
    EditorWindow window(false);window.show();QApplication::processEvents();
    auto *canvas=static_cast<CanvasView*>(window.findChild<QWidget*>("drawingCanvas"));
    auto *layers=window.findChild<QListWidget*>("layerList");auto *history=window.findChild<QListWidget*>("historyList");
    auto *add=window.findChild<QPushButton*>("addLayer");auto *undo=window.findChild<QPushButton*>("undoButton");auto *redo=window.findChild<QPushButton*>("redoButton");
    auto *select=window.findChild<QToolButton*>("toolSelect");auto *brush=window.findChild<QToolButton*>("toolBrush");
    auto *text=window.findChild<QToolButton*>("toolText");auto *size=window.findChild<QSpinBox*>("brushSize");
    auto *clip=window.findChild<QCheckBox*>("layerClip");
    CHECK(canvas&&layers&&history&&add&&undo&&redo&&select&&brush&&text&&size&&clip);
    CHECK(layers->count()==1&&history->count()==1&&!undo->isEnabled());
    CHECK(canvas->canvasRect().isValid());
    auto *toggleLayers=window.findChild<QPushButton*>("toggleLayers");
    auto *panel=window.findChild<QWidget*>("sidePanel");
    auto *workspace=window.findChild<QWidget*>("canvasWorkspace");
    auto *closePanel=window.findChild<QPushButton*>("closeLayerPanel");
    auto *optionsStrip=window.findChild<QScrollArea*>("toolOptionsStrip");
    auto *rail=window.findChild<QScrollArea*>("toolRailScroll");
    auto *actions=window.findChild<QScrollArea*>("actionStrip");
    auto *commands=window.findChild<QScrollArea*>("commandStrip");
    auto *documentMenu=window.findChild<QPushButton*>("workspaceMenu");
    auto *colorButton=window.findChild<QPushButton*>("colorButton");
    auto *title=window.findChild<QLabel*>("documentTitle");
    CHECK(toggleLayers&&panel&&workspace&&closePanel&&optionsStrip&&rail&&actions&&commands&&documentMenu&&colorButton&&title);
    CHECK(documentMenu->menu()&&documentMenu->menu()->actions().size()==3&&!window.menuBar()->isVisible());
    auto *saveAction=window.findChild<QAction*>("saveProjectAction");
    auto *root=window.findChild<QWidget*>("workspace");
    CHECK(saveAction&&root&&root->actions().contains(saveAction)&&saveAction->shortcut()==QKeySequence::Save);
    CHECK(commands->isAncestorOf(documentMenu)&&commands->isAncestorOf(title));
    CHECK(actions->isAncestorOf(undo)&&actions->isAncestorOf(redo)&&actions->isAncestorOf(colorButton)&&actions->isAncestorOf(toggleLayers));
    CHECK(rail->width()<=70&&brush->toolButtonStyle()==Qt::ToolButtonTextUnderIcon);
    auto *quickSwap=window.findChild<QPushButton*>("swapBrushEraser");
    auto *sizeUp=window.findChild<QPushButton*>("brushSizePlus");
    auto *sizeDown=window.findChild<QPushButton*>("brushSizeMinus");
    CHECK(quickSwap&&sizeUp&&sizeDown&&actions->isAncestorOf(quickSwap));
    const int baseSize=size->value();
    sizeUp->click();CHECK(size->value()==baseSize+1);sizeDown->click();CHECK(size->value()==baseSize);
    quickSwap->click();CHECK(!brush->isChecked());quickSwap->click();CHECK(brush->isChecked());
    CHECK(history->count()==1);
    CHECK(!toggleLayers->isChecked()&&!panel->isVisible()&&canvas->isVisible());
    // First show/resize can post successive layout and scrollbar events.
    // Compare settled frames, not a half-completed initial relayout.
    auto settleLayout=[](){
        QEventLoop loop;QTimer::singleShot(60,&loop,&QEventLoop::quit);loop.exec();
        QApplication::processEvents();
    };
    auto verifyOverlay=[&]() {
        settleLayout();
        const auto before=canvas->canvasRect();
        const auto beforeSize=canvas->size();
        const auto oldHistory=history->currentRow();
        toggleLayers->click();settleLayout();
        const auto geometryOk=workspace->rect().contains(panel->geometry());
        if(!panel->isVisible()||panel->parentWidget()!=workspace||
           !geometryOk||workspace!=canvas->parentWidget()||canvas->size()!=beforeSize||
           canvas->canvasRect()!=before||history->currentRow()!=oldHistory){
            std::fprintf(stderr,"Overlay open: visible=%d contained=%d workspace=%dx%d overlay=(%d,%d,%d,%d) canvas=%dx%d -> %dx%d zoom=%g -> %g history=%d -> %d\n",
                panel->isVisible(),geometryOk,workspace->width(),workspace->height(),
                panel->x(),panel->y(),panel->width(),panel->height(),
                beforeSize.width(),beforeSize.height(),canvas->width(),canvas->height(),
                before.width()/1024.,canvas->zoom(),oldHistory,history->currentRow());
            return false;
        }
        auto *covered=workspace->childAt(panel->geometry().center());
        const auto outside=workspace->childAt(canvas->geometry().topLeft()+QPoint(2,2));
        if(!covered||(covered!=panel&&!panel->isAncestorOf(covered))||outside!=canvas){
            std::fprintf(stderr,"Overlay hit test: covered=%s outside=%s\n",
                covered?qPrintable(covered->objectName()):"null",outside?qPrintable(outside->objectName()):"null");
            return false;
        }
        closePanel->click();settleLayout();
        const bool closed=!toggleLayers->isChecked()&&!panel->isVisible()&&canvas->size()==beforeSize&&
            canvas->canvasRect()==before&&history->currentRow()==oldHistory;
        if(!closed)std::fprintf(stderr,"Overlay close: visible=%d checked=%d sameSize=%d sameRect=%d history=%d\n",
            panel->isVisible(),toggleLayers->isChecked(),canvas->size()==beforeSize,canvas->canvasRect()==before,history->currentRow());
        return closed;
    };
    CHECK(verifyOverlay());
    CHECK(canvas->width()>window.width()-110);
    CHECK(commands->mapToGlobal(QPoint()).y()<canvas->mapToGlobal(QPoint()).y());
    CHECK(rail->parentWidget()==workspace&&optionsStrip->parentWidget()==workspace&&actions->parentWidget()==workspace);
    CHECK(workspace->rect().contains(rail->geometry())&&workspace->rect().contains(optionsStrip->geometry())&&workspace->rect().contains(actions->geometry()));
    CHECK(canvas->geometry()==workspace->rect()&&rail->geometry().right()<canvas->contentsRect().left());
    CHECK(actions->geometry().top()>optionsStrip->geometry().bottom()&&actions->width()<workspace->width()-100);
    CHECK(canvas->geometry().topLeft().y()+canvas->canvasRect().bottom()<optionsStrip->geometry().top());
    window.resize(800,540);settleLayout();
    CHECK(window.width()<=820&&canvas->width()>650&&canvas->height()>200);
    CHECK(actions->viewport()->rect().contains(QRect(toggleLayers->mapTo(actions->viewport(),QPoint()),toggleLayers->size())));
    const QString compactCapture=qEnvironmentVariable("REBUILD_UI_SCREENSHOT");
    if(!compactCapture.isEmpty())CHECK(window.grab().save(QFileInfo(compactCapture).absolutePath()+"/workspace-compact.png","PNG"));
    CHECK(verifyOverlay());
    const QRectF beforeContext=canvas->canvasRect();const QRect beforeGeometry=canvas->geometry();
    const int beforeContextHistory=history->currentRow();
    select->click();settleLayout();
    CHECK(!size->isVisible()&&optionsStrip->isVisible());
    CHECK(canvas->canvasRect()==beforeContext&&canvas->geometry()==beforeGeometry&&history->currentRow()==beforeContextHistory);
    auto *smallSelection=window.findChild<QPushButton*>("selectionClipboard");
    CHECK(smallSelection&&smallSelection->isVisible());
    optionsStrip->ensureWidgetVisible(smallSelection);
    CHECK(optionsStrip->viewport()->rect().intersects(QRect(smallSelection->mapTo(optionsStrip->viewport(),QPoint()),smallSelection->size())));
    if(!compactCapture.isEmpty())CHECK(window.grab().save(QFileInfo(compactCapture).absolutePath()+"/workspace-selection-small.png","PNG"));
    brush->click();settleLayout();
    CHECK(canvas->canvasRect()==beforeContext&&canvas->geometry()==beforeGeometry);
    window.resize(1280,850);settleLayout();
    const QString initialCapture=qEnvironmentVariable("REBUILD_UI_SCREENSHOT");
    if(!initialCapture.isEmpty()){
        const QString folder=QFileInfo(initialCapture).absolutePath();
        CHECK(window.grab().save(folder+"/workspace-default.png","PNG"));
    }
    // Keep layer controls open for the existing detailed layer/object tests.
    toggleLayers->click();QApplication::processEvents();
    CHECK(layers->isVisible()&&toggleLayers->isChecked());
    if(!initialCapture.isEmpty())
        CHECK(window.grab().save(QFileInfo(initialCapture).absolutePath()+"/workspace-inspector.png","PNG"));
    // A real native preview must exist before release, and escape must
    // discard it without recording a stroke.
    const auto livePoint=canvas->canvasRect().topLeft()+QPointF(150,150)*canvas->zoom();
    mouse(canvas,QEvent::MouseButtonPress,livePoint,Qt::LeftButton,Qt::LeftButton);
    mouse(canvas,QEvent::MouseMove,livePoint+QPointF(30,0),Qt::NoButton,Qt::LeftButton);
    QEventLoop previewLoop;QTimer::singleShot(150,&previewLoop,&QEventLoop::quit);previewLoop.exec();
    CHECK(canvas->hasStrokePreview() && history->currentRow()==0);
    QKeyEvent liveEscape(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
    QApplication::sendEvent(canvas,&liveEscape);
    mouse(canvas,QEvent::MouseButtonRelease,livePoint,Qt::LeftButton,Qt::NoButton);
    CHECK(!canvas->hasStrokePreview() && history->currentRow()==0);
    auto *eraser=window.findChild<QToolButton*>("toolEraser");
    auto *opacity=window.findChild<QSpinBox*>("brushOpacity");
    auto *stabilization=window.findChild<QSpinBox*>("brushStabilization");
    CHECK(eraser&&opacity&&stabilization);
    size->setValue(20);opacity->setValue(85);stabilization->setValue(30);
    eraser->click();CHECK(size->value()==12&&opacity->value()==100&&stabilization->value()==0);
    size->setValue(32);opacity->setValue(50);stabilization->setValue(10);
    brush->click();CHECK(size->value()==20&&opacity->value()==85&&stabilization->value()==30);
    eraser->click();CHECK(size->value()==32&&opacity->value()==50&&stabilization->value()==10);
    brush->click();size->setValue(12);opacity->setValue(100);stabilization->setValue(0);
    stroke(canvas,{100,100},{180,100});
    CHECK(history->count()==2&&undo->isEnabled()&&window.windowTitle().contains("*"));
    // The temporary eyedropper uses the native sampled color and preserves
    // the active brush, size, history and layer.
    const int layerBeforePick=layers->currentRow();
    canvas->brush.color=Qt::red;
    const QPointF pickPoint=canvas->canvasRect().topLeft()+QPointF(140,100)*canvas->zoom();
    mouse(canvas,QEvent::MouseButtonPress,pickPoint,Qt::RightButton,Qt::RightButton);
    mouse(canvas,QEvent::MouseButtonRelease,pickPoint,Qt::RightButton,Qt::NoButton);
    CHECK(canvas->brush.color.name()==QColor(Qt::black).name()&&brush->isChecked()&&size->value()==12);
    CHECK(history->currentRow()==1&&layers->currentRow()==layerBeforePick);
    undo->click();CHECK(history->currentRow()==0&&redo->isEnabled());
    redo->click();CHECK(history->currentRow()==1);
    add->click();CHECK(layers->count()==2&&layers->currentRow()==0&&clip->isEnabled());
    clip->click();CHECK(clip->isChecked());
    select->click();CHECK(select->isChecked()&&!size->isVisible());
    stroke(canvas,{200,200},{300,300});CHECK(history->currentRow()==4);
    auto *invert=window.findChild<QPushButton*>("invertSelection");CHECK(invert&&invert->isVisible());invert->click();CHECK(history->currentRow()==5);
    brush->click();CHECK(brush->isChecked()&&size->isVisible()&&!invert->isVisible());
    size->setValue(24);CHECK(canvas->brush.size==24);
    text->click();
    // Actual UI: two text objects, entered in the canvas editor, in one
    // vector layer. Select the first by clicking its glyph bounds and edit it.
    auto *addVector=window.findChild<QPushButton*>("addVectorLayer");CHECK(addVector);
    addVector->click();CHECK(layers->count()==3 && layers->item(0)->text().startsWith("V"));
    auto enterText=[&](QPointF point,const QString &value){
        stroke(canvas,point,point);
        auto *input=window.findChild<QTextEdit*>("canvasTextInput");
        auto *apply=window.findChild<QPushButton*>("applyTextObject");
        if(!input||!apply||!input->isVisible())return false;
        if(value=="Texto de teste"){
            QKeyEvent key(QEvent::KeyPress,Qt::Key_B,Qt::NoModifier,"b");
            QApplication::sendEvent(input,&key);
            if(!text->isChecked()||!input->toPlainText().contains("b"))return false;
        }
        input->setPlainText(value);apply->click();QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);QApplication::processEvents();return true;
    };
    CHECK(enterText({320,180},"Texto de teste"));
    const QRectF firstBounds=canvas->transformBounds();CHECK(!firstBounds.isEmpty());
    CHECK(enterText({580,275},"Outro texto"));
    auto *objects=window.findChild<QComboBox*>("textObjects");
    CHECK(objects&&objects->count()==2&&layers->count()==3&&objects->currentIndex()==1);
    CHECK(enterText(firstBounds.center(),"Texto editado"));
    CHECK(objects->count()==2 && objects->currentIndex()==0);
    CHECK(objects->itemText(0).contains("Texto editado")&&objects->itemText(1).contains("Outro texto"));
    CHECK(window.findChild<QPushButton*>("editText")->isVisible());
    QTimer dialogWatchdog;dialogWatchdog.setSingleShot(true);
    QObject::connect(&dialogWatchdog,&QTimer::timeout,&window,[&]{if(auto *d=qobject_cast<QDialog*>(QApplication::activeModalWidget()))d->reject();});
    auto *move=window.findChild<QToolButton*>("toolMove");
    auto *focus=window.findChild<QPushButton*>("focusMode");
    CHECK(move&&focus);
    move->click();QApplication::processEvents();
    auto bounds=canvas->transformBounds();
    CHECK(!bounds.isEmpty());
    const int beforeMove=history->currentRow();
    const QPointF translation(40,30);
    stroke(canvas,bounds.center(),bounds.center()+translation);
    CHECK(history->currentRow()==beforeMove+1);
    CHECK(QLineF(canvas->transformBounds().center(),bounds.center()+translation).length()<3);
    bounds=canvas->transformBounds();
    stroke(canvas,bounds.bottomRight(),bounds.center()+(bounds.bottomRight()-bounds.center())*1.5);
    CHECK(history->currentRow()==beforeMove+2);
    CHECK(canvas->transformBounds().width()>bounds.width()*1.3);
    bounds=canvas->transformBounds();
    const QPointF rotate=canvas->rotationHandle();
    const QPointF offset=rotate-bounds.center();
    stroke(canvas,rotate,bounds.center()+QPointF(-offset.y(),offset.x()));
    CHECK(history->currentRow()==beforeMove+3);
    CHECK(canvas->transformBounds().height()>canvas->transformBounds().width());
    undo->click();CHECK(history->currentRow()==beforeMove+2);
    CHECK(canvas->transformBounds().width()>canvas->transformBounds().height());
    redo->click();CHECK(history->currentRow()==beforeMove+3);
    auto *proportions=window.findChild<QCheckBox*>("keepTransformProportions");
    auto *flipH=window.findChild<QPushButton*>("flipHorizontal");
    auto *flipV=window.findChild<QPushButton*>("flipVertical");
    CHECK(proportions&&flipH&&flipV&&proportions->isVisible());
    // Native text preview before committing the drag.
    bounds=canvas->transformBounds();
    const auto textScreen=canvas->canvasRect().topLeft()+bounds.center()*canvas->zoom();
    mouse(canvas,QEvent::MouseButtonPress,textScreen,Qt::LeftButton,Qt::LeftButton);
    mouse(canvas,QEvent::MouseMove,textScreen+QPointF(20,15),Qt::NoButton,Qt::LeftButton);
    QEventLoop textWait;QTimer::singleShot(160,&textWait,&QEventLoop::quit);textWait.exec();
    CHECK(canvas->hasTransformPreview() && history->currentRow()==beforeMove+3);
    mouse(canvas,QEvent::MouseButtonRelease,textScreen+QPointF(20,15),Qt::LeftButton,Qt::NoButton);
    CHECK(history->currentRow()==beforeMove+4 && !canvas->hasTransformPreview());
    flipH->click();CHECK(history->currentRow()==beforeMove+5);
    flipV->click();CHECK(history->currentRow()==beforeMove+6);
    CHECK(layers->item(0)->text().startsWith("V"));
    undo->click();undo->click();undo->click();
    CHECK(history->currentRow()==beforeMove+3);
    const QString screenshot=qEnvironmentVariable("REBUILD_UI_SCREENSHOT");
    if(!screenshot.isEmpty()){QApplication::processEvents();CHECK(window.grab().save(screenshot,"PNG"));}

    // Move and resize an existing native raster selection.
    layers->setCurrentRow(2);select->click();stroke(canvas,{90,85},{195,115});move->click();
    bounds=canvas->transformBounds();CHECK(bounds.width()>90&&bounds.height()>25);
    const int rasterHistory=history->currentRow();
    stroke(canvas,bounds.center(),bounds.center()+QPointF(35,45));
    CHECK(history->currentRow()==rasterHistory+1);
    CHECK(QLineF(canvas->transformBounds().center(),bounds.center()+QPointF(35,45)).length()<3);
    bounds=canvas->transformBounds();stroke(canvas,bounds.bottomRight(),bounds.center()+(bounds.bottomRight()-bounds.center())*1.4);
    CHECK(history->currentRow()==rasterHistory+2);
    CHECK(canvas->transformBounds().width()>bounds.width()*1.2);
    // Escape cancels a pending drag without a history entry.
    bounds=canvas->transformBounds();
    const auto screen=canvas->canvasRect().topLeft()+bounds.center()*canvas->zoom();
    mouse(canvas,QEvent::MouseButtonPress,screen,Qt::LeftButton,Qt::LeftButton);
    mouse(canvas,QEvent::MouseMove,screen+QPointF(30,30),Qt::NoButton,Qt::LeftButton);
    // Wait for a native preview while the pointer is still held.
    QEventLoop wait;QTimer::singleShot(160,&wait,&QEventLoop::quit);wait.exec();
    CHECK(canvas->hasTransformPreview());
    CHECK(history->currentRow()==rasterHistory+2);
    QKeyEvent escape(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);QApplication::sendEvent(canvas,&escape);
    mouse(canvas,QEvent::MouseButtonRelease,screen+QPointF(30,30),Qt::LeftButton,Qt::NoButton);
    CHECK(history->currentRow()==rasterHistory+2&&canvas->transformBounds()==bounds&&!canvas->hasTransformPreview());
    const auto normalGeometry=canvas->contentsRect();
    focus->click();QApplication::processEvents();CHECK(!layers->isVisible()&&!brush->isVisible()&&!actions->isVisible()&&!optionsStrip->isVisible());
    CHECK(canvas->isVisible()&&commands->isVisible()&&canvas->contentsRect().width()>normalGeometry.width()&&canvas->contentsRect().height()>normalGeometry.height());
    focus->click();QApplication::processEvents();CHECK(layers->isVisible()&&brush->isVisible()&&actions->isVisible()&&optionsStrip->isVisible());
    CHECK(canvas->contentsRect()==normalGeometry);
    // Holding Space pans instead of applying the active tool.
    brush->click();canvas->setFocus();QApplication::processEvents();
    QKeyEvent spaceDown(QEvent::KeyPress,Qt::Key_Space,Qt::NoModifier);QApplication::sendEvent(canvas,&spaceDown);
    auto beforePan=canvas->canvasRect().topLeft();const QPointF p=canvas->canvasRect().center();
    mouse(canvas,QEvent::MouseButtonPress,p,Qt::LeftButton,Qt::LeftButton);
    mouse(canvas,QEvent::MouseMove,p+QPointF(36,24),Qt::NoButton,Qt::LeftButton);
    mouse(canvas,QEvent::MouseButtonRelease,p+QPointF(36,24),Qt::LeftButton,Qt::NoButton);
    QKeyEvent spaceUp(QEvent::KeyRelease,Qt::Key_Space,Qt::NoModifier);QApplication::sendEvent(canvas,&spaceUp);
    CHECK(QLineF(canvas->canvasRect().topLeft(),beforePan+QPointF(36,24)).length()<1);
    CHECK(history->currentRow()==rasterHistory+2);
    select->click();
    auto *shape=window.findChild<QComboBox*>("selectionShape");CHECK(shape&&shape->isVisible());
    shape->setCurrentIndex(1);
    stroke(canvas,{220,220},{320,300});
    CHECK(history->currentRow()==rasterHistory+3);
    shape->setCurrentIndex(2);
    auto map=[canvas](QPointF point){return canvas->canvasRect().topLeft()+point*canvas->zoom();};
    mouse(canvas,QEvent::MouseButtonPress,map({200,200}),Qt::LeftButton,Qt::LeftButton);
    mouse(canvas,QEvent::MouseMove,map({300,200}),Qt::NoButton,Qt::LeftButton);
    mouse(canvas,QEvent::MouseMove,map({220,290}),Qt::NoButton,Qt::LeftButton);
    mouse(canvas,QEvent::MouseButtonRelease,map({200,200}),Qt::LeftButton,Qt::NoButton);
    CHECK(history->currentRow()==rasterHistory+4);
    auto *combine=window.findChild<QComboBox*>("selectionCombine");
    auto *aa=window.findChild<QCheckBox*>("selectionAntialias");
    auto *radius=window.findChild<QSpinBox*>("selectionFeather");
    auto *tolerance=window.findChild<QSpinBox*>("selectionTolerance");
    auto *merged=window.findChild<QCheckBox*>("selectionSampleMerged");
    auto *clear=window.findChild<QPushButton*>("clearSelection");
    auto *soften=window.findChild<QPushButton*>("featherCurrentSelection");
    CHECK(combine&&aa&&radius&&tolerance&&merged&&clear&&soften);
    CHECK(combine->isVisible()&&aa->isVisible()&&radius->isVisible()&&!tolerance->isVisible());
    shape->setCurrentIndex(0);aa->setChecked(false);
    stroke(canvas,{180,180},{220,220});
    CHECK(canvas->transformBounds().contains(QPointF(200,200)));
    combine->setCurrentIndex(1);
    stroke(canvas,{380,180},{420,220});
    CHECK(canvas->transformBounds().contains(QPointF(200,200)));
    CHECK(canvas->transformBounds().contains(QPointF(400,200)));
    combine->setCurrentIndex(2);
    stroke(canvas,{170,170},{230,230});
    CHECK(!canvas->transformBounds().contains(QPointF(200,200)));
    CHECK(canvas->transformBounds().contains(QPointF(400,200)));
    undo->click();CHECK(canvas->transformBounds().contains(QPointF(200,200)));
    redo->click();CHECK(!canvas->transformBounds().contains(QPointF(200,200)));
    combine->setCurrentIndex(0);radius->setValue(6);
    stroke(canvas,{180,180},{220,220});
    CHECK(canvas->transformBounds().left()<180);
    CHECK(canvas->transformBounds().right()>221);
    radius->setValue(0);
    bool softened=false;
    QTimer::singleShot(0,&window,[&]{
        auto *dialog=qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        if(dialog){softened=true;dialog->setIntValue(3);dialog->accept();}
    });
    dialogWatchdog.start(2500);
    const int beforeSoftening=history->currentRow();soften->click();dialogWatchdog.stop();
    CHECK(softened&&history->currentRow()==beforeSoftening+1);

    clear->click();add->click();brush->click();size->setValue(24);
    stroke(canvas,{180,180},{200,180});
    stroke(canvas,{380,180},{400,180});
    select->click();shape->setCurrentIndex(3);
    CHECK(tolerance->isVisible()&&merged->isVisible());
    auto *gap=window.findChild<QSpinBox*>("wandGap");
    CHECK(gap&&gap->isVisible()&&gap->value()==0);
    gap->setValue(2);CHECK(canvas->wandGap==2);
    tolerance->setValue(0);merged->setChecked(false);
    stroke(canvas,{190,180},{190,180});
    CHECK(canvas->transformBounds().contains(QPointF(190,180)));
    CHECK(!canvas->transformBounds().contains(QPointF(390,180)));
    shape->setCurrentIndex(4);
    CHECK(!gap->isVisible());
    stroke(canvas,{190,180},{190,180});
    CHECK(canvas->transformBounds().contains(QPointF(190,180)));
    CHECK(canvas->transformBounds().contains(QPointF(390,180)));
    // Polygon points are transient until explicitly closed.
    shape->setCurrentIndex(5);
    CHECK(!tolerance->isVisible());
    const int beforePolygon=history->currentRow();
    stroke(canvas,{180,170},{180,170});
    stroke(canvas,{430,170},{430,170});
    stroke(canvas,{430,250},{430,250});
    CHECK(history->currentRow()==beforePolygon);
    QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
    QApplication::sendEvent(canvas,&enter);
    CHECK(history->currentRow()==beforePolygon+1);
    CHECK(canvas->transformBounds().contains(QPointF(300,200)));
    stroke(canvas,{180,170},{180,170});
    stroke(canvas,{430,170},{430,170});
    QApplication::sendEvent(canvas,&escape);
    QApplication::sendEvent(canvas,&enter);
    CHECK(history->currentRow()==beforePolygon+1);
    move->click();bounds=canvas->transformBounds();
    const QPointF right(bounds.right(),bounds.center().y());
    stroke(canvas,right,bounds.center()+QPointF((right.x()-bounds.center().x())*1.3,0));
    CHECK(history->currentRow()==beforePolygon+2);
    CHECK(canvas->transformBounds().width()>bounds.width()*1.2);
    CHECK(qAbs(canvas->transformBounds().height()-bounds.height())<3);
    proportions->setChecked(false);
    bounds=canvas->transformBounds();
    const auto corner=bounds.bottomRight()-bounds.center();
    stroke(canvas,bounds.bottomRight(),bounds.center()+QPointF(corner.x()*0.8,corner.y()*1.3));
    CHECK(history->currentRow()==beforePolygon+3);
    CHECK(canvas->transformBounds().width()<bounds.width()*0.9);
    CHECK(canvas->transformBounds().height()>bounds.height()*1.2);
    flipH->click();CHECK(history->currentRow()==beforePolygon+4);
    flipV->click();CHECK(history->currentRow()==beforePolygon+5);
    auto *numeric=window.findChild<QPushButton*>("transformNumeric");CHECK(numeric);
    bool numericEdited=false;
    QTimer::singleShot(0,&window,[&]{
        auto *dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog)return;
        auto *sx=dialog->findChild<QDoubleSpinBox*>("transformScaleX");
        auto *sy=dialog->findChild<QDoubleSpinBox*>("transformScaleY");
        if(sx&&sy){sx->setValue(1.25);sy->setValue(0.75);numericEdited=true;dialog->accept();}
        else dialog->reject();
    });
    dialogWatchdog.start(2500);
    numeric->click();dialogWatchdog.stop();CHECK(numericEdited&&history->currentRow()==beforePolygon+6);
    auto *mode=window.findChild<QComboBox*>("moveMode");
    auto *applyDeform=window.findChild<QPushButton*>("applyDeformation");
    auto *cancelDeform=window.findChild<QPushButton*>("cancelDeformation");
    CHECK(mode&&applyDeform&&cancelDeform);
    const int deformationHistory=history->currentRow();
    mode->setCurrentIndex(1);QApplication::processEvents();
    CHECK(applyDeform->isVisible()&&!flipH->isVisible());
    bounds=canvas->transformBounds();
    const auto topLeft=bounds.topLeft(),topRight=bounds.topRight();
    stroke(canvas,topLeft,topLeft+QPointF(bounds.width()*0.12,bounds.height()*0.05));
    CHECK(canvas->hasTransformPreview()&&history->currentRow()==deformationHistory);
    stroke(canvas,topRight,topRight+QPointF(-bounds.width()*0.1,bounds.height()*0.07));
    CHECK(canvas->hasTransformPreview()&&history->currentRow()==deformationHistory);
    applyDeform->setFocus();applyDeform->click();
    CHECK(history->currentRow()==deformationHistory+1&&!canvas->hasTransformPreview());
    undo->click();CHECK(history->currentRow()==deformationHistory&&canvas->transformBounds()==bounds);
    redo->click();CHECK(history->currentRow()==deformationHistory+1);
    mode->setCurrentIndex(2);QApplication::processEvents();
    bounds=canvas->transformBounds();
    stroke(canvas,bounds.center(),bounds.center()+QPointF(bounds.width()*0.10,0));
    CHECK(canvas->hasTransformPreview()&&history->currentRow()==deformationHistory+1);
    cancelDeform->setFocus();cancelDeform->click();
    CHECK(!canvas->hasTransformPreview()&&history->currentRow()==deformationHistory+1);
    stroke(canvas,bounds.center(),bounds.center()+QPointF(-bounds.width()*0.10,0));
    CHECK(canvas->hasTransformPreview());
    QApplication::sendEvent(canvas,&enter);
    CHECK(history->currentRow()==deformationHistory+2&&!canvas->hasTransformPreview());
    mode->setCurrentIndex(0);CHECK(flipH->isVisible()&&!applyDeform->isVisible());
    brush->click();CHECK(!combine->isVisible()&&!tolerance->isVisible()&&!flipH->isVisible());
    auto *presetButton=window.findChild<QPushButton*>("presetButton");CHECK(presetButton);
    bool editorChecked=false,editorSeen=false,variantSelected=false;
    QString variantId;
    QTimer editorTimer;editorTimer.setInterval(25);
    QTimer previewTimer;previewTimer.setInterval(25);
    int editorTicks=0,previewTicks=0;
    // Offscreen Qt platforms need not update the application's active modal
    // widget synchronously. Find the actual, visible dialog in its QObject
    // hierarchy instead of assuming native-window activation.
    auto currentCatalog=[&]{return window.findChild<QDialog*>("brushCatalog");};
    auto currentEditor=[&]{return window.findChild<QDialog*>("brushEditor");};
    QObject::connect(&previewTimer,&QTimer::timeout,&window,[&]{
        auto *editor=currentEditor();
        if(!editor||!editor->isVisible())return;
        auto *buttons=editor->findChild<QDialogButtonBox*>("brushVariantButtons");
        auto *preview=editor->findChild<QLabel*>("brushVariantPreview");
        if(buttons&&preview&&buttons->button(QDialogButtonBox::Save)->isEnabled()&&!preview->pixmap().isNull()){
            previewTimer.stop();editorChecked=true;
            buttons->button(QDialogButtonBox::Save)->click();
        } else if(++previewTicks>200){
            previewTimer.stop();std::fprintf(stderr,"Brush variant preview did not become ready\n");editor->reject();
        }
    });
    QObject::connect(&editorTimer,&QTimer::timeout,&window,[&]{
        auto *editor=currentEditor();
        if(!editor||!editor->isVisible()){
            if(++editorTicks>200){editorTimer.stop();std::fprintf(stderr,"Brush editor never became visible\n");if(editor)editor->reject();else if(auto *catalog=currentCatalog())catalog->reject();}
            return;
        }
        editorTimer.stop();editorSeen=true;
        auto *spacing=editor->findChild<QDoubleSpinBox*>("brushSpacing");
        auto *flow=editor->findChild<QDoubleSpinBox*>("brushFlow");
        auto *automatic=editor->findChild<QCheckBox*>("brushAutoSpacing");
        auto *name=editor->findChild<QLineEdit*>("brushVariantName");
        auto *buttons=editor->findChild<QDialogButtonBox*>("brushVariantButtons");
        auto *sizeCurve=editor->findChild<QWidget*>("brushSizeCurve");
        auto *opacityCurve=editor->findChild<QWidget*>("brushOpacityCurve");
        auto *tipPicker=editor->findChild<QComboBox*>("brushPngTip");
        auto *importTip=editor->findChild<QPushButton*>("importBrushTip");
        if(!spacing||!flow||!automatic||!name||!buttons||!sizeCurve||!opacityCurve||!tipPicker||!importTip){
            std::fprintf(stderr,"Brush editor controls are missing\n");editor->reject();return;
        }
        automatic->setChecked(false);spacing->setValue(0.5);flow->setValue(0.75);name->setText("UI custom brush");
        const auto curvePoint=QPointF(sizeCurve->width()*0.58,sizeCurve->height()*0.70);
        QMouseEvent curvePress(QEvent::MouseButtonPress,curvePoint,sizeCurve->mapToGlobal(curvePoint.toPoint()),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(sizeCurve,&curvePress);
        QMouseEvent curveRelease(QEvent::MouseButtonRelease,curvePoint,sizeCurve->mapToGlobal(curvePoint.toPoint()),Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(sizeCurve,&curveRelease);
        previewTimer.start();
    });
    bool catalogChecked=false;
    QTimer catalogTimer;catalogTimer.setInterval(30);
    QObject::connect(&catalogTimer,&QTimer::timeout,&window,[&]{
        auto *dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog||dialog->objectName()!="brushCatalog")return;
        catalogTimer.stop();
        auto *search=dialog->findChild<QLineEdit*>("brushSearch");
        auto *scope=dialog->findChild<QComboBox*>("brushScope");
        auto *list=dialog->findChild<QListWidget*>("brushList");
        auto *favorite=dialog->findChild<QPushButton*>("brushFavorite");
        auto *buttons=dialog->findChild<QDialogButtonBox*>();
        if(!search||!scope||!list||!favorite||!buttons){dialog->reject();return;}
        search->setText("zzzz_no_brush_in_catalog");
        if(list->count()!=0||buttons->button(QDialogButtonBox::Ok)->isEnabled()){dialog->reject();return;}
        search->setText("Basic-5 Size");
        if(!list->currentItem()){dialog->reject();return;}
        const QString id=list->currentItem()->data(Qt::UserRole).toString();
        if(id.isEmpty()){dialog->reject();return;}
        if(!list->currentItem()->data(Qt::UserRole+1).toBool())favorite->click();
        scope->setCurrentIndex(1);
        if(!list->currentItem()||list->currentItem()->data(Qt::UserRole).toString()!=id){dialog->reject();return;}
        // Exercise the actual nested editor during the first catalog session.
        // Opening another modal immediately after rejection can leave the
        // offscreen parent's button temporarily disabled.
        auto *customize=dialog->findChild<QPushButton*>("customizeBrush");
        auto *engine=dialog->findChild<QComboBox*>("brushEngine");
        if(!customize||!engine||!customize->isEnabled()){
            std::fprintf(stderr,"Brush customization controls unavailable\n");dialog->reject();return;
        }
        catalogChecked=true;
        editorTimer.start();customize->click();editorTimer.stop();previewTimer.stop();
        if(!editorSeen)std::fprintf(stderr,"Customize returned without a visible brush editor\n");
        if(editorChecked&&list->currentItem()){
            variantId=list->currentItem()->data(Qt::UserRole).toString();
            variantSelected=!variantId.isEmpty()&&variantId!=id&&list->currentItem()->data(Qt::UserRole+2).toString()=="UI custom brush";
        }
        if(variantSelected)buttons->button(QDialogButtonBox::Ok)->click();else dialog->reject();
    });
    catalogTimer.start();presetButton->click();catalogTimer.stop();
    CHECK(catalogChecked);
    CHECK(editorSeen);
    CHECK(editorChecked);
    CHECK(variantSelected);
    CHECK(canvas->preset==variantId);
    QApplication::processEvents();
    const auto selectedPreset=canvas->preset;
    eraser->click();CHECK(canvas->preset.isEmpty());
    brush->click();CHECK(canvas->preset==selectedPreset);
    bool recentChecked=false;
    QApplication::processEvents();
    QTimer::singleShot(0,&window,[&]{
        auto *dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog)return;
        auto *scope=dialog->findChild<QComboBox*>("brushScope");
        auto *list=dialog->findChild<QListWidget*>("brushList");
        if(scope&&list){scope->setCurrentIndex(2);recentChecked=list->count()>0&&list->item(0)->data(Qt::UserRole).toString()==selectedPreset;}
        dialog->reject();
    });
    presetButton->click();CHECK(recentChecked);
    QApplication::processEvents();
    select->click();
    auto *clearSelection=window.findChild<QPushButton*>("clearSelection");CHECK(clearSelection);
    clearSelection->click();brush->click();
    const int nativeHistory=history->currentRow();
    const auto nativePoint=canvas->canvasRect().topLeft()+QPointF(240,240)*canvas->zoom();
    mouse(canvas,QEvent::MouseButtonPress,nativePoint,Qt::LeftButton,Qt::LeftButton);
    mouse(canvas,QEvent::MouseMove,nativePoint+QPointF(40,0),Qt::NoButton,Qt::LeftButton);
    QTimer::singleShot(150,&previewLoop,&QEventLoop::quit);previewLoop.exec();
    CHECK(canvas->hasStrokePreview()&&history->currentRow()==nativeHistory);
    mouse(canvas,QEvent::MouseButtonRelease,nativePoint+QPointF(40,0),Qt::LeftButton,Qt::NoButton);
    CHECK(!canvas->hasStrokePreview()&&history->currentRow()==nativeHistory+1);
    undo->click();CHECK(history->currentRow()==nativeHistory);
    QApplication::processEvents();
    // Choose the native clone from its engine category. The contextual
    // origin button must appear, and setting the source is not an edit.
    bool cloneSelected=false;
    QTimer::singleShot(0,&window,[&]{
        auto *dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog)return;
        auto *engine=dialog->findChild<QComboBox*>("brushEngine");
        auto *list=dialog->findChild<QListWidget*>("brushList");
        auto *buttons=dialog->findChild<QDialogButtonBox*>();
        if(engine&&list&&buttons) {
            engine->setCurrentIndex(engine->findData("duplicate"));
            if(list->currentItem()&&!list->currentItem()->data(Qt::UserRole).toString().isEmpty()) {
                cloneSelected=true;buttons->button(QDialogButtonBox::Ok)->click();return;
            }
        }
        dialog->reject();
    });
    presetButton->click();CHECK(cloneSelected);
    QApplication::processEvents();
    auto *origin=window.findChild<QPushButton*>("cloneOriginButton");
    auto *cloneMerged=window.findChild<QCheckBox*>("cloneMerged");
    CHECK(origin&&origin->isVisible()&&cloneMerged&&cloneMerged->isVisible());
    cloneMerged->setChecked(true);
    const int beforeOrigin=history->currentRow();
    origin->click();
    mouse(canvas,QEvent::MouseButtonPress,nativePoint,Qt::LeftButton,Qt::LeftButton);
    mouse(canvas,QEvent::MouseButtonRelease,nativePoint,Qt::LeftButton,Qt::NoButton);
    CHECK(history->currentRow()==beforeOrigin&&!canvas->hasStrokePreview());
    eraser->click();CHECK(!origin->isVisible()&&!cloneMerged->isVisible());
    brush->click();CHECK(origin->isVisible()&&cloneMerged->isVisible()&&cloneMerged->isChecked());
    // Native effect brush shortcuts are distinct from the regular brush.
    auto *smudge=window.findChild<QToolButton*>("toolSmudge");
    auto *blur=window.findChild<QToolButton*>("toolBlur");
    CHECK(smudge&&blur);
    smudge->click();const QString smudgePreset=canvas->preset;CHECK(!smudgePreset.isEmpty());
    blur->click();CHECK(!canvas->preset.isEmpty()&&canvas->preset!=smudgePreset);
    // Direct shortcuts go to the corresponding selection mode.
    auto *lasso=window.findChild<QToolButton*>("toolLasso"),*wand=window.findChild<QToolButton*>("toolMagicWand");
    CHECK(lasso&&wand);lasso->click();CHECK(shape->currentIndex()==int(CanvasView::SelectionShape::Lasso));
    wand->click();CHECK(shape->currentIndex()==int(CanvasView::SelectionShape::MagicWand));
    auto *geometry=window.findChild<QToolButton*>("toolShape");
    auto *geometryType=window.findChild<QComboBox*>("drawingShape");
    CHECK(geometry&&geometryType);geometry->click();CHECK(geometryType->isVisible());
    auto *special=window.findChild<QToolButton*>("toolSpecial");CHECK(special);
    special->click();CHECK(!canvas->preset.isEmpty()&&canvas->preset!=smudgePreset);
    auto *sizeSlider=window.findChild<QSlider*>("brushSizeSlider"),*opacitySlider=window.findChild<QSlider*>("brushOpacitySlider");
    CHECK(sizeSlider&&opacitySlider&&sizeSlider->isVisible());
    sizeSlider->setValue(43);opacitySlider->setValue(65);
    CHECK(size->value()==43&&opacity->value()==65&&canvas->brush.size==43&&canvas->brush.opacity==65);
    brush->click();CHECK(sizeSlider->value()==size->value()&&opacitySlider->value()==opacity->value());
    const auto beforeToggle=canvas->canvasRect();
    toggleLayers->click();QApplication::processEvents();CHECK(!layers->isVisible()&&canvas->isVisible());
    CHECK(canvas->canvasRect()==beforeToggle);
    toggleLayers->click();QApplication::processEvents();CHECK(layers->isVisible()&&canvas->canvasRect()==beforeToggle);
    const int count=layers->count();
    auto *duplicate=window.findChild<QPushButton*>("duplicateLayer");
    CHECK(duplicate);duplicate->click();CHECK(layers->count()==count+1);
    undo->click();CHECK(layers->count()==count);
    auto *blendModes=window.findChild<QComboBox*>("blendMode");
    CHECK(blendModes&&blendModes->count()>=15&&blendModes->findData("diff")>=0);
    // Native gradient from actual canvas drag, including temporary preview.
    auto *gradient=window.findChild<QToolButton*>("toolGradient");
    auto *gradientShape=window.findChild<QComboBox*>("gradientShape");
    CHECK(gradient&&gradientShape);
    add->click();select->click();
    window.findChild<QPushButton*>("clearSelection")->click();
    gradient->click();CHECK(gradientShape->isVisible());
    const int beforeGradient=history->currentRow();
    mouse(canvas,QEvent::MouseButtonPress,map({220,200}),Qt::LeftButton,Qt::LeftButton);
    mouse(canvas,QEvent::MouseMove,map({620,450}),Qt::NoButton,Qt::LeftButton);
    QEventLoop gradientWait;QTimer::singleShot(180,&gradientWait,&QEventLoop::quit);gradientWait.exec();
    CHECK(canvas->hasTransformPreview()&&history->currentRow()==beforeGradient);
    mouse(canvas,QEvent::MouseButtonRelease,map({620,450}),Qt::LeftButton,Qt::NoButton);
    CHECK(history->currentRow()==beforeGradient+1&&!canvas->hasTransformPreview());
    auto *cloneTool=window.findChild<QToolButton*>("toolClone");
    CHECK(cloneTool);cloneTool->click();CHECK(!canvas->preset.isEmpty()&&origin->isVisible());
    // System clipboard image paste creates a selected independent layer.
    QImage copied(32,24,QImage::Format_ARGB32);copied.fill(Qt::magenta);
    QApplication::clipboard()->setImage(copied);
    auto *paste=window.findChild<QAction*>("pastePixelsAction");
    CHECK(paste);const int beforePaste=layers->count();canvas->setFocus();paste->trigger();
    CHECK(layers->count()==beforePaste+1&&move->isChecked()&&canvas->transformBounds().size()==QSizeF(32,24));
    select->click();window.findChild<QPushButton*>("clearSelection")->click();move->click();
    const auto unselectedBounds=canvas->transformBounds();CHECK(unselectedBounds.size()==QSizeF(32,24));
    const int beforeLayerMove=history->currentRow();
    stroke(canvas,unselectedBounds.center(),unselectedBounds.center()+QPointF(40,24));
    CHECK(history->currentRow()==beforeLayerMove+1&&QLineF(canvas->transformBounds().center(),unselectedBounds.center()+QPointF(40,24)).length()<3);
    undo->click();undo->click();undo->click();CHECK(layers->count()==beforePaste);
    auto *gallery=window.findChild<QPushButton*>("projectGallery");CHECK(gallery);
    gallery->click();QApplication::processEvents();
    auto *projectLibrary=window.findChild<QWidget*>("projectLibrary");
    auto *resumeDrawing=window.findChild<QPushButton*>("galleryClose");
    CHECK(projectLibrary&&projectLibrary->isVisible()&&!canvas->isVisible()&&resumeDrawing);
    resumeDrawing->click();QApplication::processEvents();
    CHECK(canvas->isVisible()&&!projectLibrary->isVisible()&&layers->count()==beforePaste);
    // Comic frame grid creates independent, editable native path objects.
    auto *comic=window.findChild<QToolButton*>("toolComicPanel");
    auto *rows=window.findChild<QSpinBox*>("panelRows"),*columns=window.findChild<QSpinBox*>("panelColumns");
    CHECK(comic&&rows&&columns);comic->click();CHECK(rows->isVisible()&&columns->isVisible());
    rows->setValue(2);columns->setValue(2);
    const int beforePanels=layers->count(),panelHistory=history->currentRow();
    mouse(canvas,QEvent::MouseButtonPress,map({80,80}),Qt::LeftButton,Qt::LeftButton);
    mouse(canvas,QEvent::MouseMove,map({700,550}),Qt::NoButton,Qt::LeftButton);
    QApplication::sendEvent(canvas,&liveEscape);
    mouse(canvas,QEvent::MouseButtonRelease,map({700,550}),Qt::LeftButton,Qt::NoButton);
    CHECK(layers->count()==beforePanels&&history->currentRow()==panelHistory);
    stroke(canvas,{80,80},{700,550});
    CHECK(layers->count()==beforePanels+1&&objects->count()==4&&history->currentRow()==panelHistory+1);
    auto *cutMode=window.findChild<QComboBox*>("panelMode");CHECK(cutMode);
    cutMode->setCurrentIndex(1);
    stroke(canvas,{550,365},{550,535});
    CHECK(objects->count()==5&&history->currentRow()==panelHistory+2&&objects->currentText().contains("Polígono"));
    auto *nodes=window.findChild<QToolButton*>("toolVectorNodes");CHECK(nodes);nodes->click();
    const auto nodeBounds=canvas->transformBounds();CHECK(!nodeBounds.isEmpty());
    const QPointF handle=nodeBounds.topLeft()+QPointF(2,2);
    stroke(canvas,handle,handle+QPointF(12,10));
    CHECK(history->currentRow()==panelHistory+3&&objects->count()==5);
    auto *inside=window.findChild<QPushButton*>("selectShapeInterior");CHECK(inside&&inside->isVisible());
    inside->click();CHECK(history->currentRow()==panelHistory+4);
    undo->click();undo->click();undo->click();CHECK(objects->count()==4&&history->currentRow()==panelHistory+1);
    comic->click();cutMode->setCurrentIndex(0);
    move->click();const auto panelBounds=canvas->transformBounds();CHECK(!panelBounds.isEmpty());
    stroke(canvas,panelBounds.center(),panelBounds.center()+QPointF(15,10));
    CHECK(history->currentRow()==panelHistory+2&&objects->count()==4);
    undo->click();undo->click();CHECK(layers->count()==beforePanels);
    // Shapes can be raster or native editable vectors.
    auto *vectorTool=window.findChild<QToolButton*>("toolShape");
    auto *vectorMode=window.findChild<QCheckBox*>("vectorShape");
    auto *vectorType=window.findChild<QComboBox*>("drawingShape");
    CHECK(vectorTool&&vectorMode&&vectorType);
    vectorTool->click();vectorMode->setChecked(true);vectorType->setCurrentIndex(int(rebuild::DrawingShape::Star));
    stroke(canvas,{120,150},{250,300});
    CHECK(layers->count()==beforePanels+1&&objects->count()==1&&objects->currentText().contains("Estrela"));
    undo->click();CHECK(layers->count()==beforePanels);
    // Cubic curve draft remains temporary until Apply, and supports tangent edits.
    auto *curveTool=window.findChild<QToolButton*>("toolBezier");
    auto *applyCurve=window.findChild<QPushButton*>("applyBezier");
    auto *curveTangentMode=window.findChild<QCheckBox*>("nodeTangents");
    CHECK(curveTool&&applyCurve&&curveTangentMode);curveTool->click();CHECK(applyCurve->isVisible());
    const int beforeCurve=history->currentRow();
    stroke(canvas,{100,400},{160,340});stroke(canvas,{350,400},{400,460});
    QApplication::sendEvent(canvas,&liveEscape);
    CHECK(history->currentRow()==beforeCurve&&layers->count()==beforePanels);
    stroke(canvas,{100,400},{160,340});stroke(canvas,{350,400},{400,460});
    stroke(canvas,{650,400},{650,400});
    CHECK(history->currentRow()==beforeCurve&&layers->count()==beforePanels);
    applyCurve->setFocus();QApplication::processEvents();applyCurve->click();
    CHECK(history->currentRow()==beforeCurve+1&&layers->count()==beforePanels+1&&objects->count()==1&&objects->currentText().contains("Bézier"));
    nodes->click();curveTangentMode->setChecked(true);
    stroke(canvas,{160,340},{170,320});
    CHECK(history->currentRow()==beforeCurve+2&&objects->count()==1);
    undo->click();undo->click();CHECK(layers->count()==beforePanels);
    const QString uiCapture=qEnvironmentVariable("REBUILD_UI_SCREENSHOT");
    if(!uiCapture.isEmpty()){QApplication::processEvents();CHECK(window.grab().save(uiCapture,"PNG"));}
    std::fprintf(stderr,"PASS workspace\n");return 0;
}
