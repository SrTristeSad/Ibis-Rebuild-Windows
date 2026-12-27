// SPDX-License-Identifier: GPL-3.0-only
#ifndef KIS_STUDIO_COMMAND_BINDING_H
#define KIS_STUDIO_COMMAND_BINDING_H

#include <QAction>
#include <QIcon>
#include <QObject>
#include <QPointer>
#include <functional>
#include <utility>

// One presentation action, one real engine action. No painting or document
// state lives here. The original QAction owns the operation and its shortcut.
class KisStudioCommandBinding : public QObject
{
public:
    using Guard = std::function<bool()>;
    using Dispatch = std::function<void(QAction *)>;

    KisStudioCommandBinding(QAction *source, const QString &label, Guard guard, QObject *parent = nullptr,
                            Dispatch dispatch = {})
        : QObject(parent)
        , m_source(source)
        , m_proxy(new QAction(label, this))
        , m_guard(std::move(guard))
        , m_dispatch(std::move(dispatch))
    {
        m_proxy->setIconText(label);
        if (source) {
            connect(source, &QAction::changed, this, &KisStudioCommandBinding::refresh);
            connect(source, &QObject::destroyed, this, [this] {
                m_source = nullptr;
                refresh();
            });
        }
        connect(m_proxy.data(), &QAction::triggered, this, [this] {
            // Revalidate even if the context changed between rendering and click.
            QPointer<KisStudioCommandBinding> self(this);
            if (canInvoke()) {
                // Keep the dispatcher alive if a native modal operation closes
                // the owning window. The default path is unchanged.
                const Dispatch dispatch = m_dispatch;
                if (dispatch) {
                    dispatch(m_source.data());
                } else {
                    m_source->trigger();
                }
            }
            if (self) {
                self->refresh();
            }
        });
        refresh();
    }

    QAction *action() const { return m_proxy.data(); }

    void refresh()
    {
        if (!m_proxy) {
            return;
        }
        m_proxy->setEnabled(canInvoke());
        m_proxy->setCheckable(m_source && m_source->isCheckable());
        m_proxy->setChecked(m_source && m_source->isChecked());
        if (m_source) {
            m_proxy->setIcon(m_source->icon());
            const QString nativeTip = m_source->toolTip();
            const QString label = m_proxy->text();
            m_proxy->setToolTip(nativeTip.isEmpty() || nativeTip == label
                ? label : label + QStringLiteral(" — ") + nativeTip);
            m_proxy->setStatusTip(m_source->statusTip());
        } else {
            m_proxy->setIcon(QIcon());
        }
    }

private:
    bool canInvoke() const
    {
        return m_source && m_source->isEnabled() && (!m_guard || m_guard());
    }

    QPointer<QAction> m_source;
    QPointer<QAction> m_proxy;
    Guard m_guard;
    Dispatch m_dispatch;
};

#endif
