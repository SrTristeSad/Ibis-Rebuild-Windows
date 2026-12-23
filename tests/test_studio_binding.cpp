// SPDX-License-Identifier: GPL-3.0-only
#include "KisStudioCommandBinding.h"
#include <QApplication>
#include <QKeySequence>
#include <iostream>
#include <cstdlib>

#define CHECK(condition) do { if (!(condition)) { \
    std::cerr << "Failed at line " << __LINE__ << ": " << #condition << '\n'; \
    return EXIT_FAILURE; } } while (false)

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    bool allowed = false;
    int calls = 0;
    auto *native = new QAction("Native");
    native->setCheckable(true);
    native->setShortcut(QKeySequence("E"));
    QObject::connect(native, &QAction::triggered, [&calls] { ++calls; });

    KisStudioCommandBinding a(native, "Eraser", [&allowed] { return allowed; });
    KisStudioCommandBinding b(native, "Eraser menu", [] { return true; });
    CHECK(!a.action()->isEnabled());
    CHECK(b.action()->isEnabled());
    CHECK(a.action()->shortcut().isEmpty());
    CHECK(native->shortcut() == QKeySequence("E"));
    allowed = true;
    a.refresh();
    a.action()->trigger();
    CHECK(calls == 1);
    CHECK(native->isChecked() && a.action()->isChecked() && b.action()->isChecked());
    native->trigger();
    CHECK(calls == 2);
    CHECK(!native->isChecked() && !a.action()->isChecked() && !b.action()->isChecked());
    native->setEnabled(false);
    CHECK(!a.action()->isEnabled() && !b.action()->isEnabled());
    native->setEnabled(true);
    CHECK(a.action()->isEnabled());
    // A stale UI state must not bypass a guard that changed before click.
    allowed = false;
    a.action()->trigger();
    CHECK(calls == 2);
    CHECK(!a.action()->isEnabled());
    CHECK(a.action()->isChecked() == native->isChecked());
    // Custom dispatch is used only after the shared guard succeeds and is
    // responsible for invoking the native action once (or cancelling).
    bool accept = false;
    bool dispatchAllowed = true;
    int dispatches = 0;
    KisStudioCommandBinding custom(native, "Edit text", [&dispatchAllowed] { return dispatchAllowed; },
        nullptr, [&](QAction *source) {
            ++dispatches;
            if (accept) source->trigger();
        });
    custom.action()->trigger();
    CHECK(dispatches == 1 && calls == 2);
    CHECK(custom.action()->isChecked() == native->isChecked());
    accept = true;
    custom.action()->trigger();
    CHECK(dispatches == 2 && calls == 3);
    CHECK(custom.action()->isChecked() == native->isChecked());
    dispatchAllowed = false;
    custom.action()->trigger();
    CHECK(dispatches == 2 && calls == 3 && !custom.action()->isEnabled());
    delete native;
    CHECK(!custom.action()->isEnabled());
    CHECK(!a.action()->isEnabled() && !b.action()->isEnabled());
    KisStudioCommandBinding missing(nullptr, "Unavailable", [] { return true; });
    CHECK(!missing.action()->isEnabled());
    std::cout << "OK: command dispatch, shared state, stale context, missing and destroyed sources.\n";
    return EXIT_SUCCESS;
}
