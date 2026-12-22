#include "KeymapRegistry.hpp"

#include "../core/SettingsStore.hpp"

#include "qcoreapplication.h"
#include "qjsengine.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qnamespace.h"
#include "qpointer.h"
#include "qqmlengine.h"
#include "qstringlist.h"

#include <array>

namespace loaf {

    namespace {

        struct SDefaultKeybind {
            QLatin1StringView id;
            QLatin1StringView seq;
        };

        constexpr std::array<SDefaultKeybind, 41> kDefaultKeybindings = {{
            {QLatin1StringView("undo"), QLatin1StringView("Ctrl+Z")},
            {QLatin1StringView("redo"), QLatin1StringView("Ctrl+Shift+Z")},
            {QLatin1StringView("copy"), QLatin1StringView("Ctrl+C")},
            {QLatin1StringView("cut"), QLatin1StringView("Ctrl+X")},
            {QLatin1StringView("paste"), QLatin1StringView("Ctrl+V")},
            {QLatin1StringView("selectAll"), QLatin1StringView("Ctrl+A")},
            {QLatin1StringView("invertSelection"), QLatin1StringView("Ctrl+Shift+I")},
            {QLatin1StringView("selectPattern"), QLatin1StringView("Ctrl+S")},
            {QLatin1StringView("toggleHidden"), QLatin1StringView("Ctrl+H")},
            {QLatin1StringView("editPath"), QLatin1StringView("Ctrl+L")},
            {QLatin1StringView("search"), QLatin1StringView("Ctrl+F")},
            {QLatin1StringView("rename"), QLatin1StringView("F2")},
            {QLatin1StringView("quickLook"), QLatin1StringView("Space")},
            {QLatin1StringView("cloneQuickLook"), QLatin1StringView("Ctrl+Shift+Space")},
            {QLatin1StringView("closeQuickLook"), QLatin1StringView("Escape")},
            {QLatin1StringView("trash"), QLatin1StringView("Delete")},
            {QLatin1StringView("deletePermanent"), QLatin1StringView("Shift+Delete")},
            {QLatin1StringView("back"), QLatin1StringView("Alt+Left")},
            {QLatin1StringView("forward"), QLatin1StringView("Alt+Right")},
            {QLatin1StringView("up"), QLatin1StringView("Alt+Up")},
            {QLatin1StringView("home"), QLatin1StringView("Alt+Home")},
            {QLatin1StringView("backAlt"), QLatin1StringView("Backspace")},
            {QLatin1StringView("refresh"), QLatin1StringView("F5")},
            {QLatin1StringView("newTab"), QLatin1StringView("Ctrl+T")},
            {QLatin1StringView("closeTab"), QLatin1StringView("Ctrl+W")},
            {QLatin1StringView("nextTab"), QLatin1StringView("Ctrl+Tab")},
            {QLatin1StringView("prevTab"), QLatin1StringView("Ctrl+Shift+Tab")},
            {QLatin1StringView("newWindow"), QLatin1StringView("Ctrl+N")},
            {QLatin1StringView("newFolder"), QLatin1StringView("Ctrl+Shift+N")},
            {QLatin1StringView("toggleSplit"), QLatin1StringView("F3")},
            {QLatin1StringView("toggleTerminal"), QLatin1StringView("F4")},
            {QLatin1StringView("toggleSidebar"), QLatin1StringView("F9")},
            {QLatin1StringView("zoomIn"), QLatin1StringView("Ctrl+=")},
            {QLatin1StringView("zoomOut"), QLatin1StringView("Ctrl+-")},
            {QLatin1StringView("zoomReset"), QLatin1StringView("Ctrl+0")},
            {QLatin1StringView("viewGrid"), QLatin1StringView("Ctrl+1")},
            {QLatin1StringView("viewList"), QLatin1StringView("Ctrl+2")},
            {QLatin1StringView("bookmark"), QLatin1StringView("Ctrl+D")},
            {QLatin1StringView("copyPath"), QLatin1StringView("Ctrl+Shift+C")},
            {QLatin1StringView("properties"), QLatin1StringView("Alt+Return")},
            {QLatin1StringView("quit"), QLatin1StringView("Ctrl+Q")},
        }};

        QLatin1StringView                         lookupDefault(QStringView id) {
            for (const auto& kb : kDefaultKeybindings) {
                if (kb.id == id)
                    return kb.seq;
            }
            return {};
        }

    } // namespace

    CKeymapRegistry::CKeymapRegistry(QObject* parent) : QObject(parent) {
        loadFromStore();
    }

    CKeymapRegistry* CKeymapRegistry::instance() {
        static QPointer<CKeymapRegistry> inst;
        if (!inst)
            inst = new CKeymapRegistry(QCoreApplication::instance());
        return inst;
    }

    CKeymapRegistry* CKeymapRegistry::create(QQmlEngine* qmlEngine, QJSEngine* jsEngine) {
        Q_UNUSED(qmlEngine);
        Q_UNUSED(jsEngine);
        CKeymapRegistry* inst = instance();
        QQmlEngine::setObjectOwnership(inst, QQmlEngine::CppOwnership);
        return inst;
    }

    void CKeymapRegistry::loadFromStore() {
        mOverrides.clear();
        const auto raw = CSettingsStore::get("keybindings");
        if (!raw || raw->empty())
            return;
        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromRawData(raw->data(), static_cast<qsizetype>(raw->size())));
        if (!doc.isObject())
            return;
        const QJsonObject obj = doc.object();
        mOverrides.reserve(obj.size());
        for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
            if (it.value().isString()) {
                const QString val = it.value().toString();
                if (!val.isEmpty())
                    mOverrides.insert(it.key(), val);
            }
        }
    }

    void CKeymapRegistry::saveToStore() const {
        QJsonObject obj;
        for (auto it = mOverrides.cbegin(); it != mOverrides.cend(); ++it)
            obj.insert(it.key(), it.value());
        CSettingsStore::set("keybindings", QJsonDocument(obj).toJson(QJsonDocument::Compact).toStdString());
    }

    void CKeymapRegistry::reload() {
        loadFromStore();
        ++mRevision;
        Q_EMIT changed();
    }

    QString CKeymapRegistry::defaultShortcut(const QString& action) const {
        const QLatin1StringView seq = lookupDefault(action);
        return seq.isEmpty() ? QString{} : QString(seq);
    }

    QString CKeymapRegistry::shortcutFor(const QString& action) const {
        if (const auto it = mOverrides.constFind(action); it != mOverrides.cend() && !it.value().isEmpty())
            return it.value();
        const QLatin1StringView def = lookupDefault(action);
        return def.isEmpty() ? QString{} : QString(def);
    }

    void CKeymapRegistry::setShortcut(const QString& action, const QString& seq) {
        if (seq.isEmpty() || seq == lookupDefault(action)) {
            if (!mOverrides.remove(action))
                return;
        } else {
            if (const auto it = mOverrides.constFind(action); it != mOverrides.cend() && it.value() == seq)
                return;
            mOverrides.insert(action, seq);
        }
        saveToStore();
        ++mRevision;
        Q_EMIT changed();
    }

    void CKeymapRegistry::resetShortcut(const QString& action) {
        setShortcut(action, {});
    }

    void CKeymapRegistry::resetAll() {
        if (mOverrides.isEmpty())
            return;
        mOverrides.clear();
        saveToStore();
        ++mRevision;
        Q_EMIT changed();
    }

    QString CKeymapRegistry::findConflict(const QString& action, const QString& seq) const {
        if (seq.isEmpty())
            return {};
        const bool hasOverrides = !mOverrides.isEmpty();
        for (const auto& kb : kDefaultKeybindings) {
            if (action == kb.id)
                continue;
            if (hasOverrides) {
                const QString id(kb.id);
                if (const auto it = mOverrides.constFind(id); it != mOverrides.cend() && !it.value().isEmpty()) {
                    if (it.value().compare(seq, Qt::CaseInsensitive) == 0)
                        return id;
                    continue;
                }
            }
            if (kb.seq.compare(seq, Qt::CaseInsensitive) == 0)
                return QString(kb.id);
        }
        return {};
    }

    QString CKeymapRegistry::keyEventToSequence(int key, int modifiers, const QString& text) const {
        if (key == Qt::Key_Control || key == Qt::Key_Shift || key == Qt::Key_Alt || key == Qt::Key_Meta || key == Qt::Key_AltGr)
            return {};
        QStringList parts;
        if ((modifiers & Qt::ControlModifier) != 0)
            parts << QStringLiteral("Ctrl");
        if ((modifiers & Qt::AltModifier) != 0)
            parts << QStringLiteral("Alt");
        if ((modifiers & Qt::ShiftModifier) != 0)
            parts << QStringLiteral("Shift");
        if ((modifiers & Qt::MetaModifier) != 0)
            parts << QStringLiteral("Meta");

        QString keyName;
        switch (key) {
            case Qt::Key_Space: keyName = QStringLiteral("Space"); break;
            case Qt::Key_Return: keyName = QStringLiteral("Return"); break;
            case Qt::Key_Enter: keyName = QStringLiteral("Enter"); break;
            case Qt::Key_Delete: keyName = QStringLiteral("Delete"); break;
            case Qt::Key_Backspace: keyName = QStringLiteral("Backspace"); break;
            case Qt::Key_Tab:
            case Qt::Key_Backtab: keyName = QStringLiteral("Tab"); break;
            case Qt::Key_Left: keyName = QStringLiteral("Left"); break;
            case Qt::Key_Right: keyName = QStringLiteral("Right"); break;
            case Qt::Key_Up: keyName = QStringLiteral("Up"); break;
            case Qt::Key_Down: keyName = QStringLiteral("Down"); break;
            case Qt::Key_Home: keyName = QStringLiteral("Home"); break;
            case Qt::Key_End: keyName = QStringLiteral("End"); break;
            case Qt::Key_PageUp: keyName = QStringLiteral("PgUp"); break;
            case Qt::Key_PageDown: keyName = QStringLiteral("PgDown"); break;
            case Qt::Key_Plus: keyName = QStringLiteral("+"); break;
            case Qt::Key_Equal: keyName = QStringLiteral("="); break;
            case Qt::Key_Minus: keyName = QStringLiteral("-"); break;
            default:
                if (key >= Qt::Key_F1 && key <= Qt::Key_F12)
                    keyName = QStringLiteral("F%1").arg(key - Qt::Key_F1 + 1);
                else if (key >= Qt::Key_A && key <= Qt::Key_Z)
                    keyName = QString(QChar(key));
                else if (key >= Qt::Key_0 && key <= Qt::Key_9)
                    keyName = QString(QChar(key));
                else if (text.size() == 1 && text.at(0).unicode() > 32)
                    keyName = text.toUpper();
                break;
        }
        if (keyName.isEmpty())
            return {};
        parts << keyName;
        return parts.join(QLatin1Char('+'));
    }

    QVariantMap CKeymapRegistry::bindingsMap() const {
        QVariantMap map;
        for (auto it = mOverrides.cbegin(); it != mOverrides.cend(); ++it)
            map.insert(it.key(), it.value());
        return map;
    }

    QVariantMap CKeymapRegistry::defaultsMap() const {
        static const QVariantMap kDefaults = []() {
            QVariantMap map;
            for (const auto& kb : kDefaultKeybindings)
                map.insert(QString(kb.id), QString(kb.seq));
            return map;
        }();
        return kDefaults;
    }

} // namespace loaf
