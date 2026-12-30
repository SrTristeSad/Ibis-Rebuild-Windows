// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "TextSpanEditor.h"
#include <algorithm>
#include <QColorDialog>
#include <QDialog>
#include <QFontComboBox>
#include <QFormLayout>
#include <QVBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QTextEdit>

namespace textEditor {
// Merge only fields edited in the dialog. Mixed selections keep all other
// properties, including the original boundaries between styled fragments.
inline bool editDetails(QTextEdit *input,const rebuild::TextSettings &base){
    auto cursor=input->textCursor();
    if(!cursor.hasSelection())return false;
    auto first=cursor;
    first.setPosition(cursor.selectionStart());
    first.movePosition(QTextCursor::NextCharacter,QTextCursor::KeepAnchor);
    const auto format=first.charFormat();
    const auto family=format.stringProperty(SpanFamily);
    QColor stroke=format.property(SpanOutlineColor).value<QColor>();
    const QColor fill=format.hasProperty(SpanColor)?format.property(SpanColor).value<QColor>():base.color;
    QDialog dialog(input);
    dialog.setObjectName("spanDetailsDialog");dialog.setWindowTitle("Estilo do trecho");
    dialog.setMinimumWidth(410);
    auto *layout=new QVBoxLayout(&dialog);layout->setSpacing(10);
    auto *sample=new QLabel;sample->setAlignment(Qt::AlignCenter);sample->setFixedHeight(90);
    layout->addWidget(sample);
    auto *form=new QFormLayout;layout->addLayout(form);
    auto *font=new QFontComboBox;font->setObjectName("spanFamily");
    font->setCurrentFont(QFont(family.isEmpty()?base.fontFamily:family));
    font->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    auto *baseFont=new QPushButton("Do texto");baseFont->setObjectName("spanBaseFont");
    auto *fontRow=new QHBoxLayout;fontRow->addWidget(font,1);fontRow->addWidget(baseFont);
    form->addRow("Fonte",fontRow);
    auto number=[&](QString id,int minimum,int maximum,int value,qreal inherited){
        auto *spin=new QSpinBox;spin->setObjectName(id);spin->setRange(minimum,maximum);
        spin->setSuffix(" px");spin->setSpecialValueText(QString("Do texto (%1 px)").arg(inherited));
        spin->setValue(value);return spin;
    };
    auto *size=number("spanSize",0,512,format.intProperty(SpanSize),base.fontSize);
    auto *width=number("spanOutlineWidth",-1,64,format.hasProperty(SpanOutline)?
        format.intProperty(SpanOutline):-1,base.outlineWidth);
    form->addRow("Tamanho",size);form->addRow("Contorno",width);
    auto *color=new QPushButton;color->setObjectName("spanOutlineColor");
    auto *baseColor=new QPushButton("Do texto");baseColor->setObjectName("spanBaseColor");
    auto *colors=new QHBoxLayout;colors->addWidget(color,1);colors->addWidget(baseColor);
    form->addRow("Cor do contorno",colors);
    auto *note=new QLabel("Apenas os campos alterados serão aplicados. Use 0 px para retirar o contorno.");
    note->setWordWrap(true);layout->addWidget(note);
    auto *actions=new QHBoxLayout;layout->addLayout(actions);actions->addStretch();
    auto *cancel=new QPushButton("Cancelar");auto *apply=new QPushButton("Aplicar");
    apply->setObjectName("spanApply");apply->setDefault(true);actions->addWidget(cancel);actions->addWidget(apply);
    QObject::connect(apply,&QPushButton::clicked,&dialog,&QDialog::accept);
    QObject::connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    QTextCharFormat patch;
    const QString text=cursor.selectedText().simplified().left(80);
    auto preview=[&]{
        const auto edge=stroke.isValid()?stroke:base.outlineColor;
        color->setText(edge.name(QColor::HexArgb).toUpper());
        QPixmap chip(18,18);chip.fill(edge);color->setIcon(QIcon(chip));
        QFont face=font->currentFont();
        face.setWeight(QFont::Weight(format.hasProperty(SpanWeight)?format.intProperty(SpanWeight):base.fontWeight));
        face.setItalic(format.hasProperty(SpanItalic)?format.intProperty(SpanItalic)!=0:base.italic);
        face.setPixelSize(size->value()>0?size->value():qRound(base.fontSize));
        const qreal thickness=width->value()<0?base.outlineWidth:width->value();
        QPainterPath path;path.addText(QPointF(),face,text);
        const auto rect=path.boundingRect().adjusted(-thickness,-thickness,thickness,thickness);
        QPixmap pix(372,88);pix.fill(fill.lightness()<140?QColor("#f5f7fa"):QColor("#29384d"));
        QPainter p(&pix);p.setRenderHint(QPainter::Antialiasing);
        const auto scale=std::min({1.,354./std::max(1.,rect.width()),74./std::max(1.,rect.height())});
        p.translate(186,44);p.scale(scale,scale);p.translate(-rect.center());
        p.fillPath(path,fill);
        if(thickness>0)p.strokePath(path,QPen(edge,thickness,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.end();sample->setPixmap(pix);
    };
    QObject::connect(font,&QFontComboBox::currentFontChanged,&dialog,[&](const QFont &f){
        patch.setProperty(SpanFamily,f.family());preview();
    });
    QObject::connect(baseFont,&QPushButton::clicked,&dialog,[&]{
        font->setCurrentFont(QFont(base.fontFamily));patch.setProperty(SpanFamily,QString());preview();
    });
    QObject::connect(size,&QSpinBox::valueChanged,&dialog,[&](int n){patch.setProperty(SpanSize,n);preview();});
    QObject::connect(width,&QSpinBox::valueChanged,&dialog,[&](int n){patch.setProperty(SpanOutline,n);preview();});
    QObject::connect(color,&QPushButton::clicked,&dialog,[&]{
        const auto chosen=QColorDialog::getColor(stroke.isValid()?stroke:base.outlineColor,&dialog,
            "Cor do contorno",QColorDialog::ShowAlphaChannel|QColorDialog::DontUseNativeDialog);
        if(!chosen.isValid())return;
        stroke=chosen;patch.setProperty(SpanOutlineColor,stroke);preview();
    });
    QObject::connect(baseColor,&QPushButton::clicked,&dialog,[&]{
        stroke=QColor();patch.setProperty(SpanOutlineColor,stroke);preview();
    });
    preview();
    if(dialog.exec()!=QDialog::Accepted||patch.properties().isEmpty())return false;
    cursor.mergeCharFormat(patch);input->setTextCursor(cursor);input->setFocus();
    return true;
}
}
