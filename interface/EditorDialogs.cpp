// SPDX-License-Identifier: GPL-3.0-only
#include "EditorDialogs.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QCheckBox>
#include <QTextEdit>
#include <QColorDialog>
#include <QPushButton>
#include <QLabel>
#include <QSlider>
#include <QScrollArea>
#include <QTimer>

namespace {
QDoubleSpinBox *number(double minimum,double maximum,double value,int decimals=1) {
    auto *w=new QDoubleSpinBox; w->setDecimals(decimals); w->setRange(minimum,maximum); w->setValue(value); return w;
}
QDialogButtonBox *buttons(QDialog &dialog) {
    auto *box=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    QObject::connect(box,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    QObject::connect(box,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    return box;
}
QPushButton *colorButton(QWidget *parent,QColor &color) {
    auto *button=new QPushButton(color.name(),parent);
    auto update=[button,&color]{button->setText(color.name());button->setStyleSheet("border-bottom: 4px solid "+color.name());};
    update();
    QObject::connect(button,&QPushButton::clicked,parent,[parent,&color,update]{
        const auto picked=QColorDialog::getColor(color,parent,QStringLiteral("Cor"),QColorDialog::ShowAlphaChannel);
        if(picked.isValid()){color=picked;update();}
    });
    return button;
}
}
namespace editor {
std::optional<rebuild::TextSettings> editText(QWidget *parent,const QStringList &fonts,rebuild::TextSettings s) {
    QDialog dialog(parent); dialog.setWindowTitle("Texto editável"); dialog.resize(460,640);
    auto *outer=new QVBoxLayout(&dialog);
    auto *content=new QTextEdit; content->setPlainText(s.content); content->setMinimumHeight(100); outer->addWidget(content,1);
    auto *formPage=new QWidget;auto *form=new QFormLayout(formPage);
    auto *scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setWidget(formPage);outer->addWidget(scroll,3);
    auto *font=new QComboBox; font->setEditable(true); font->addItems(fonts); font->setCurrentText(s.fontFamily); form->addRow("Fonte",font);
    auto *size=number(1,512,s.fontSize); form->addRow("Tamanho (px)",size);
    auto *weight=new QComboBox;
    weight->addItem("Normal",400);weight->addItem("Negrito",700);weight->setCurrentIndex(s.fontWeight>=600?1:0);form->addRow("Peso",weight);
    auto *italic=new QCheckBox;italic->setChecked(s.italic);form->addRow("Itálico",italic);
    form->addRow("Cor",colorButton(&dialog,s.color)); form->addRow("Contorno",colorButton(&dialog,s.outlineColor));
    auto *outline=number(0,64,s.outlineWidth);form->addRow("Espessura do contorno",outline);
    auto *align=new QComboBox;align->addItems({"Esquerda","Centro","Direita"});align->setCurrentIndex(int(s.alignment));form->addRow("Alinhamento",align);
    auto *letter=number(-20,100,s.letterSpacing);form->addRow("Espaçamento",letter);
    auto *line=number(0.5,4,s.lineSpacing,2);form->addRow("Entrelinhas",line);
    auto *x=number(-65536,65536,s.position.x(),4),*y=number(-65536,65536,s.position.y(),4);
    form->addRow("Posição X",x);form->addRow("Posição Y",y);
    auto *rotation=number(-36000,36000,s.rotation,4);form->addRow("Rotação (°)",rotation);
    auto *sx=number(0.05,8,s.scaleX,4),*sy=number(0.05,8,s.scaleY,4);form->addRow("Escala X",sx);form->addRow("Escala Y",sy);
    auto *shear=number(-16,16,s.shearX,4);form->addRow("Inclinação horizontal",shear);
    auto *mirX=new QCheckBox("Horizontal"),*mirY=new QCheckBox("Vertical");
    mirX->setChecked(s.mirrorX);mirY->setChecked(s.mirrorY);
    auto *mirrors=new QWidget;auto *mirrorLayout=new QHBoxLayout(mirrors);mirrorLayout->setContentsMargins(0,0,0,0);
    mirrorLayout->addWidget(mirX);mirrorLayout->addWidget(mirY);form->addRow("Espelhamento",mirrors);
    const qreal initialX=x->value(),initialY=y->value(),initialRotation=rotation->value(),
        initialSX=sx->value(),initialSY=sy->value(),initialShear=shear->value();
    outer->addWidget(buttons(dialog));
    if(dialog.exec()!=QDialog::Accepted)return {};
    s.content=content->toPlainText();s.fontFamily=font->currentText();s.fontSize=size->value();
    s.fontWeight=weight->currentData().toInt();s.italic=italic->isChecked();
    s.outlineWidth=outline->value();s.alignment=static_cast<rebuild::TextAlignment>(align->currentIndex());
    s.letterSpacing=letter->value();s.lineSpacing=line->value();
    if(x->value()!=initialX)s.position.setX(x->value());if(y->value()!=initialY)s.position.setY(y->value());
    if(rotation->value()!=initialRotation)s.rotation=rotation->value();
    if(sx->value()!=initialSX)s.scaleX=sx->value();if(sy->value()!=initialSY)s.scaleY=sy->value();
    if(shear->value()!=initialShear)s.shearX=shear->value();
    s.mirrorX=mirX->isChecked();s.mirrorY=mirY->isChecked();return s;
}
std::optional<rebuild::FilterRequest> chooseFilter(QWidget *parent,rebuild::Document &doc,const std::function<void(const QImage&)> &preview) {
    const auto filters=doc.filters();if(filters.isEmpty())return {};
    QDialog dialog(parent);dialog.setWindowTitle("Filtros e efeitos");dialog.resize(350,300);
    auto *outer=new QVBoxLayout(&dialog); auto *form=new QFormLayout;outer->addLayout(form);
    auto *catalog=new QComboBox;for(const auto &f:filters)catalog->addItem(f.name,f.id);form->addRow("Efeito",catalog);
    auto *strength=new QSlider(Qt::Horizontal);strength->setRange(0,100);strength->setValue(100);form->addRow("Intensidade",strength);
    auto *parameters=new QWidget;auto *fields=new QFormLayout(parameters);outer->addWidget(parameters);
    auto *notice=new QLabel;notice->setWordWrap(true);outer->addWidget(notice);
    QMap<QString,QDoubleSpinBox*> controls;
    QTimer timer(&dialog);timer.setSingleShot(true);timer.setInterval(150);
    auto request=[&]{rebuild::FilterRequest r{catalog->currentData().toString(),strength->value(),{}};
        for(auto it=controls.cbegin();it!=controls.cend();++it)r.parameters.insert(it.key(),it.value()->value());
        return r;};
    auto *actions=buttons(dialog);outer->addWidget(actions);
    auto refresh=[&]{const auto image=doc.previewFilter(request());notice->setText(image.isNull()?"Efeito indisponível para esta camada.":"Prévia temporária na tela.");
        actions->button(QDialogButtonBox::Ok)->setEnabled(!image.isNull());preview(image);};
    QObject::connect(&timer,&QTimer::timeout,&dialog,refresh);
    auto rebuildFields=[&]{
        controls.clear();while(fields->rowCount())fields->removeRow(0);
        for(const auto &parameter:filters[catalog->currentIndex()].parameters){
            auto *w=number(parameter.minimum,parameter.maximum,parameter.defaultValue,parameter.integer?0:2);
            controls.insert(parameter.key,w);fields->addRow(parameter.key,w);
            QObject::connect(w,qOverload<double>(&QDoubleSpinBox::valueChanged),&dialog,[&]{actions->button(QDialogButtonBox::Ok)->setEnabled(false);timer.start();});
        }refresh();
    };
    QObject::connect(catalog,qOverload<int>(&QComboBox::currentIndexChanged),&dialog,[&]{timer.stop();rebuildFields();});
    QObject::connect(strength,&QSlider::valueChanged,&dialog,[&]{actions->button(QDialogButtonBox::Ok)->setEnabled(false);timer.start();});
    rebuildFields();
    const bool accepted=dialog.exec()==QDialog::Accepted;timer.stop();preview({});
    if(!accepted)return {};return request();
}
std::optional<rebuild::GuideSettings> editGuide(QWidget *parent,QSize size,rebuild::GuideSettings g) {
    QDialog dialog(parent);dialog.setWindowTitle("Réguas e perspectiva");auto *form=new QFormLayout(&dialog);
    auto *type=new QComboBox;type->addItems({"Nenhuma","Segmento","Reta infinita","Paralela","Perspectiva"});type->setCurrentIndex(int(g.type));form->addRow("Tipo",type);
    auto *count=new QSpinBox;count->setRange(1,3);count->setValue(qBound(1,int(g.handles.size()),3));form->addRow("Pontos de fuga",count);
    QDoubleSpinBox *xs[3],*ys[3];
    for(int i=0;i<3;++i){const QPointF p=i<g.handles.size()?g.handles[i]:QPointF(size.width()*(i+1)/4.0,size.height()/2.0);
        auto *w=new QWidget;auto *row=new QHBoxLayout(w);row->setContentsMargins(0,0,0,0);
        xs[i]=number(-1000000,1000000,p.x());ys[i]=number(-1000000,1000000,p.y());row->addWidget(xs[i]);row->addWidget(ys[i]);form->addRow(QString("Ponto %1 (X/Y)").arg(i+1),w);}
    auto *visible=new QCheckBox;visible->setChecked(g.visible);form->addRow("Mostrar guia",visible);
    auto *snap=new QCheckBox;snap->setChecked(g.snap);form->addRow("Ajustar traços",snap);form->addRow(buttons(dialog));
    auto enabled=[&]{const int t=type->currentIndex();count->setEnabled(t==4);const int n=t==0?0:t==4?count->value():2;for(int i=0;i<3;++i){xs[i]->setEnabled(i<n);ys[i]->setEnabled(i<n);}};
    QObject::connect(type,qOverload<int>(&QComboBox::currentIndexChanged),&dialog,enabled);
    QObject::connect(count,qOverload<int>(&QSpinBox::valueChanged),&dialog,enabled);enabled();
    if(dialog.exec()!=QDialog::Accepted)return {};
    g.type=static_cast<rebuild::GuideType>(type->currentIndex());g.handles.clear();g.visible=visible->isChecked();g.snap=snap->isChecked();
    const int n=type->currentIndex()==0?0:type->currentIndex()==4?count->value():2;
    for(int i=0;i<n;++i)g.handles.append({xs[i]->value(),ys[i]->value()});return g;
}
std::optional<rebuild::SymmetrySettings> editSymmetry(QWidget *parent,QSize size,rebuild::SymmetrySettings s) {
    QDialog dialog(parent);dialog.setWindowTitle("Simetria");auto *form=new QFormLayout(&dialog);
    auto *x=number(0,size.width(),s.center.x()),*y=number(0,size.height(),s.center.y());form->addRow("Centro X",x);form->addRow("Centro Y",y);
    auto *mx=new QCheckBox;mx->setChecked(s.mirrorX);form->addRow("Espelhar horizontalmente",mx);
    auto *my=new QCheckBox;my->setChecked(s.mirrorY);form->addRow("Espelhar verticalmente",my);
    auto *visible=new QCheckBox;visible->setChecked(s.visible);form->addRow("Mostrar eixos",visible);form->addRow(buttons(dialog));
    if(dialog.exec()!=QDialog::Accepted)return {};
    return rebuild::SymmetrySettings{{x->value(),y->value()},mx->isChecked(),my->isChecked(),visible->isChecked()};
}
}
