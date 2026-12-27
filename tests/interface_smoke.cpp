// SPDX-License-Identifier: GPL-3.0-only
#include "EditorWindow.h"
#include "CanvasView.h"
#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QMouseEvent>
#include <QPushButton>
#include <QSpinBox>
#include <QTextEdit>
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
int main(int argc,char **argv){
    std::fprintf(stderr,"REBUILD_SMOKE_ENTERED_MAIN\n");std::fflush(stderr);
    if(argc==2&&std::strcmp(argv[1],"--list")==0){std::puts("workspace");return 0;}
    QApplication app(argc,argv);app.setOrganizationName("RebuildStudio");app.setApplicationName("RebuildStudioUiTest");
    QStandardPaths::setTestModeEnabled(true);
    EditorWindow window;window.show();QApplication::processEvents();
    auto *canvas=static_cast<CanvasView*>(window.findChild<QWidget*>("drawingCanvas"));
    auto *layers=window.findChild<QListWidget*>("layerList");auto *history=window.findChild<QListWidget*>("historyList");
    auto *add=window.findChild<QPushButton*>("addLayer");auto *undo=window.findChild<QPushButton*>("undoButton");auto *redo=window.findChild<QPushButton*>("redoButton");
    auto *select=window.findChild<QPushButton*>("toolSelect");auto *brush=window.findChild<QPushButton*>("toolBrush");
    auto *text=window.findChild<QPushButton*>("toolText");auto *size=window.findChild<QSpinBox*>("brushSize");
    auto *clip=window.findChild<QCheckBox*>("layerClip");
    CHECK(canvas&&layers&&history&&add&&undo&&redo&&select&&brush&&text&&size&&clip);
    CHECK(layers->count()==1&&history->count()==1&&!undo->isEnabled());
    CHECK(canvas->canvasRect().isValid());
    stroke(canvas,{100,100},{180,100});
    CHECK(history->count()==2&&undo->isEnabled()&&window.windowTitle().contains("*"));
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
    // Enter the text through the actual modal editor, not the adapter directly.
    bool dialogEdited=false;
    QTimer::singleShot(0,&window,[&]{
        auto *dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog)return;
        auto *input=dialog->findChild<QTextEdit*>();auto *buttons=dialog->findChild<QDialogButtonBox*>();
        if(input&&buttons){input->setPlainText("Texto de teste");dialogEdited=true;buttons->button(QDialogButtonBox::Ok)->click();}
        else dialog->reject();
    });
    QTimer::singleShot(2500,&window,[&]{if(auto *d=qobject_cast<QDialog*>(QApplication::activeModalWidget()))d->reject();});
    stroke(canvas,{320,180},{320,180});
    CHECK(dialogEdited&&layers->count()==3&&layers->item(0)->text().startsWith("T"));
    CHECK(window.findChild<QPushButton*>("editText")->isVisible());
    std::fprintf(stderr,"PASS workspace\n");return 0;
}
