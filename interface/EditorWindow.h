// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QMainWindow>
#include <memory>

namespace rebuild { class Document; }
class EditorWindow final : public QMainWindow {
public:
    EditorWindow();
    ~EditorWindow() override;
private:
    struct Ui;
    std::unique_ptr<Ui> ui;
    void refresh();
};
