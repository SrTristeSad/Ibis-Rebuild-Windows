// SPDX-License-Identifier: GPL-3.0-only
#include "EditorDialogs.h"
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QMessageBox>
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
}
namespace editor {
bool exportDrawing(QWidget *parent,const rebuild::Document &document,const QString &suggestedName){
    QString filter;
    const auto path=QFileDialog::getSaveFileName(parent,"Exportar imagem",suggestedName,"PNG (*.png);;JPEG (*.jpg);;WebP (*.webp);;PSD (*.psd)",&filter,QFileDialog::DontUseNativeDialog);
    if(path.isEmpty())return false;
    rebuild::ImageExportOptions options;QString extension=".png";
    if(filter.startsWith("JPEG")){options.format=rebuild::ImageFormat::Jpeg;extension=".jpg";}
    else if(filter.startsWith("WebP")){options.format=rebuild::ImageFormat::WebP;extension=".webp";}
    else if(filter.startsWith("PSD")){options.format=rebuild::ImageFormat::Psd;extension=".psd";}
    if(options.format==rebuild::ImageFormat::Jpeg){bool ok=false;options.quality=QInputDialog::getInt(parent,"JPEG","Qualidade",90,1,100,1,&ok);if(!ok)return false;}
    const QString target=path.endsWith(extension,Qt::CaseInsensitive)?path:path+extension;
    if(target!=path&&QFileInfo::exists(target)&&QMessageBox::question(parent,"Substituir imagem","Já existe um arquivo com este nome. Substituir?",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return false;
    QString error;QStringList warnings;
    if(!document.exportImage(target,options,&error,&warnings)){QMessageBox::warning(parent,"Falha ao exportar",error);return false;}
    if(!warnings.isEmpty())QMessageBox::information(parent,"Exportação concluída",warnings.join("\n"));
    return true;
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
