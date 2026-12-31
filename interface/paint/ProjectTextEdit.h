// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "TextSpanEditor.h"
#include <algorithm>
#include <rebuild/PaintLimits.h>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMimeData>
#include <QSignalBlocker>
#include <QTextEdit>
#include <QTextCursor>
#include <functional>

namespace paintText {
// Refuse an entire edit before it can replace selected text or split a surrogate.
// A final check also covers direct QTextCursor edits and platform input methods.
class ProjectTextEdit final : public QTextEdit {
    int anchor=0,position=0;
    void rememberCursor(){
        if(document()->characterCount()-1>rebuild::paintLimits::textUnits)return;
        const auto c=textCursor();
        anchor=c.anchor();position=c.position();
    }
    bool accepts(const QString &input,int replaced=0){
        const auto c=textCursor();
        const auto available=rebuild::paintLimits::textUnits-(document()->characterCount()-1)
            +c.selectionEnd()-c.selectionStart()+replaced;
        if(input.size()-input.count(QStringLiteral("\r\n"))<=available)return true;
        if(onLimit)onLimit();
        return false;
    }
public:
    void insertFromMimeData(const QMimeData *source)override{
        if(source&&accepts(source->text()))QTextEdit::insertFromMimeData(source);
    }
protected:
    void keyPressEvent(QKeyEvent *event)override{
        const auto text=event->text();
        if(!text.isEmpty()&&!(event->modifiers()&(Qt::ControlModifier|Qt::MetaModifier))&&
           (text.at(0).isPrint()||text.at(0).isHighSurrogate()||text=="\r"||text=="\t")&&
           !accepts(text)){event->accept();return;}
        QTextEdit::keyPressEvent(event);
    }
    void inputMethodEvent(QInputMethodEvent *event)override{
        if(!event->commitString().isEmpty()&&!accepts(event->commitString(),event->replacementLength())){
            event->accept();return;
        }
        QTextEdit::inputMethodEvent(event);
    }
public:
    std::function<void()> onLimit;
    ProjectTextEdit(){
        setAcceptRichText(false);
        connect(this,&QTextEdit::cursorPositionChanged,this,[this]{rememberCursor();});
        connect(this,&QTextEdit::selectionChanged,this,[this]{rememberCursor();});
    }
    void restore(const QString &text,const QVector<rebuild::TextSpan> &spans){
        const QSignalBlocker guard(this);
        setPlainText(text);
        QTextCursor cursor(document());
        for(const auto &span:spans){
            cursor.setPosition(span.start);
            cursor.setPosition(span.start+span.length,QTextCursor::KeepAnchor);
            cursor.mergeCharFormat(textEditor::spanFormat(span));
        }
        cursor.setPosition(std::min(anchor,int(text.size())));
        cursor.setPosition(std::min(position,int(text.size())),QTextCursor::KeepAnchor);
        setTextCursor(cursor);
        document()->clearUndoRedoStacks();
    }
    bool commitTo(QString &text,QVector<rebuild::TextSpan> &spans){
        if(document()->characterCount()-1>rebuild::paintLimits::textUnits){
            restore(text,spans);
            if(onLimit)onLimit();
            return false;
        }
        text=toPlainText();spans=textEditor::textSpans(document());rememberCursor();
        return true;
    }
};
}
