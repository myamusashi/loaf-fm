#include "Location.hpp"

#include "../../core/Util.hpp"
#include "../../network/AdbService.hpp"
#include "../../network/MtpService.hpp"
#include "../../network/NetworkService.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"

#include <array>
#include <format>
#include <meta>

namespace loaf {
    namespace {

        constexpr std::string_view kArchiveScheme = "archive://";

        consteval std::string_view lowerStaticIdentifier(std::string_view ident) {
            std::string out;
            out.reserve(ident.size());
            for (const char ch : ident)
                out.push_back((ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch + ('a' - 'A')) : ch);
            return std::string_view(std::define_static_string(out));
        }

        constexpr std::size_t kLocationKindCount = std::meta::enumerators_of(^^ELocationKind).size();

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
        consteval std::array<std::string_view, kLocationKindCount> buildLocationKindNames() {
            std::array<std::string_view, kLocationKindCount> table{};
            template for (constexpr auto enumerator : std::define_static_array(std::meta::enumerators_of(^^ELocationKind))) {
                constexpr auto idx = static_cast<std::size_t>(std::meta::extract<ELocationKind>(enumerator));
                static_assert(idx < kLocationKindCount);
                table[idx] = lowerStaticIdentifier(std::meta::identifier_of(enumerator));
            }
            return table;
        }
#pragma GCC diagnostic pop

        constexpr auto kLocationKindNames = buildLocationKindNames();

    } // namespace

    std::optional<SPaneLocation> SPaneLocation::parse(std::string_view raw) {
        if (raw == "trash:///")
            return SPaneLocation{ELocationKind::Trash, {}, {}, {}, false};
        if (raw == "recent:///")
            return SPaneLocation{ELocationKind::Recent, {}, {}, {}, false};
        if (raw == "starred:///")
            return SPaneLocation{ELocationKind::Starred, {}, {}, {}, false};
        if (raw.starts_with(kArchiveScheme)) {
            const std::string_view rest = raw.substr(kArchiveScheme.size());
            const std::size_t      hash = rest.find('#');
            const std::string_view file = (hash == std::string_view::npos) ? rest : rest.substr(0, hash);
            const std::string_view in   = (hash == std::string_view::npos) ? std::string_view{} : rest.substr(hash + 1);
            if (!file.starts_with('/'))
                return std::nullopt;
            return SPaneLocation{ELocationKind::Archive, std::filesystem::path(file), std::string(in), {}, false};
        }
        if (raw.starts_with("mtp://"))
            return SPaneLocation{ELocationKind::Mtp, std::filesystem::path(raw), {}, {}, false};
        if (raw.starts_with("adb://")) {
            if (const auto parsed = SAdbLocation::parse(raw))
                return SPaneLocation{ELocationKind::Adb, std::filesystem::path(parsed->url()), {}, {}, false};
            return std::nullopt;
        }
        if (raw.starts_with('/'))
            return SPaneLocation{ELocationKind::Dir, std::filesystem::path(raw), {}, {}, false};
        return std::nullopt;
    }

    std::string SPaneLocation::toString() const {
        switch (kind) {
            case ELocationKind::Trash: return "trash:///";
            case ELocationKind::Recent: return "recent:///";
            case ELocationKind::Starred: return "starred:///";
            case ELocationKind::Archive:
                if (inner.empty())
                    return std::format("{}{}", kArchiveScheme, path.string());
                return std::format("{}{}#{}", kArchiveScheme, path.string(), inner);
            case ELocationKind::Mtp:
            case ELocationKind::Adb:
            case ELocationKind::Dir:
            case ELocationKind::Search: return path.string();
        }
        return {};
    }

    QString SPaneLocation::kindName() const {
        const auto idx = static_cast<std::size_t>(kind);
        if (idx < kLocationKindNames.size()) {
            const std::string_view name = kLocationKindNames[idx];
            return QString::fromLatin1(name.data(), static_cast<qsizetype>(name.size()));
        }
        return QStringLiteral("dir");
    }

    QString SPaneLocation::displayName() const {
        if (kind == ELocationKind::Dir) {
            const std::string fname = path.filename().string();
            return fname.empty() ? QStringLiteral("/") : QString::fromStdString(fname);
        }
        if (kind == ELocationKind::Trash)
            return QStringLiteral("Trash");
        if (kind == ELocationKind::Recent)
            return QStringLiteral("Recent");
        if (kind == ELocationKind::Starred)
            return QStringLiteral("Starred");
        if (kind == ELocationKind::Search)
            return QStringLiteral("Search");
        if (kind == ELocationKind::Archive)
            return inner.empty() ? QString::fromStdString(path.filename().string()) : QString::fromStdString(std::filesystem::path(inner).filename().string());
        if (kind == ELocationKind::Mtp) {
            const auto parsed = SMtpLocation::parse(path.string());
            return parsed ? QString::fromStdString(parsed->title()) : QStringLiteral("Phone");
        }
        if (kind == ELocationKind::Adb) {
            const auto parsed = SAdbLocation::parse(path.string());
            return parsed ? QString::fromStdString(parsed->title()) : QStringLiteral("Android");
        }
        return QString::fromStdString(toString());
    }

    bool SPaneLocation::isReadOnly() const {
        if (kind == ELocationKind::Mtp) {
            const auto parsed = SMtpLocation::parse(path.string());
            return !parsed || parsed->isRoot();
        }
        if (kind == ELocationKind::Adb)
            return false;
        return kind == ELocationKind::Trash || kind == ELocationKind::Recent || kind == ELocationKind::Starred || kind == ELocationKind::Archive;
    }

    bool SPaneLocation::isRemote() const {
        if (kind == ELocationKind::Mtp || kind == ELocationKind::Adb)
            return true;
        if (kind == ELocationKind::Dir)
            return CNetworkService::isRemotePath(path);
        return false;
    }

    std::optional<SPaneLocation> SPaneLocation::parentLocation() const {
        if (kind == ELocationKind::Archive) {
            if (inner.empty())
                return SPaneLocation{ELocationKind::Dir, path.parent_path(), {}, {}, false};
            std::string trimmed = inner;
            while (!trimmed.empty() && trimmed.back() == '/')
                trimmed.pop_back();
            const auto slash = trimmed.rfind('/');
            trimmed          = (slash == std::string::npos) ? std::string{} : trimmed.substr(0, slash);
            return SPaneLocation{ELocationKind::Archive, path, std::move(trimmed), {}, false};
        }
        if (kind == ELocationKind::Mtp) {
            if (const auto parsed = SMtpLocation::parse(path.string()); parsed && parsed->parent())
                return SPaneLocation{ELocationKind::Mtp, std::filesystem::path(parsed->parent()->url()), {}, {}, false};
            return std::nullopt;
        }
        if (kind == ELocationKind::Adb) {
            if (const auto parsed = SAdbLocation::parse(path.string()); parsed && parsed->parent())
                return SPaneLocation{ELocationKind::Adb, std::filesystem::path(parsed->parent()->url()), {}, {}, false};
            return std::nullopt;
        }
        if (kind != ELocationKind::Dir)
            return std::nullopt;
        const auto parent = path.parent_path();
        if (parent.empty() || parent == path)
            return std::nullopt;
        return SPaneLocation{ELocationKind::Dir, parent, {}, {}, false};
    }

    QString SPaneLocation::breadcrumbsJson() const {
        QJsonArray crumbs;
        if (kind == ELocationKind::Dir) {
            const auto            home = homeDir();
            std::filesystem::path acc;
            bool                  first = true;
            for (const auto& part : path) {
                acc /= part;
                QJsonObject       c;
                const std::string name   = part.string();
                const bool        isHome = (acc == home);
                c.insert(QStringLiteral("name"), QString::fromStdString(name));
                c.insert(QStringLiteral("path"), QString::fromStdString(acc.string()));
                c.insert(QStringLiteral("is_forward"), false);
                c.insert(QStringLiteral("is_root_place"), first || isHome);
                c.insert(QStringLiteral("icon"), isHome ? QStringLiteral("house") : (first ? QStringLiteral("hard-drive") : QStringLiteral("folder")));
                c.insert(QStringLiteral("system_icon"), isHome ? QStringLiteral("user-home") : (first ? QStringLiteral("drive-harddisk") : QStringLiteral("folder")));
                crumbs.append(c);
                first = false;
            }
        } else if (kind == ELocationKind::Archive) {
            QJsonObject root;
            root.insert(QStringLiteral("name"), QString::fromStdString(path.filename().string()));
            root.insert(QStringLiteral("path"), QString::fromStdString(std::format("{}{}#", kArchiveScheme, path.string())));
            root.insert(QStringLiteral("is_forward"), false);
            root.insert(QStringLiteral("is_root_place"), true);
            root.insert(QStringLiteral("icon"), QStringLiteral("file-zip"));
            root.insert(QStringLiteral("system_icon"), QStringLiteral("package-x-generic"));
            crumbs.append(root);
            if (!inner.empty()) {
                std::string acc;
                std::size_t pos = 0;
                while (pos < inner.size()) {
                    const std::size_t slash = inner.find('/', pos);
                    const std::string part  = (slash == std::string::npos) ? inner.substr(pos) : inner.substr(pos, slash - pos);
                    if (!part.empty()) {
                        if (!acc.empty())
                            acc.push_back('/');
                        acc += part;
                        QJsonObject c;
                        c.insert(QStringLiteral("name"), QString::fromStdString(part));
                        c.insert(QStringLiteral("path"), QString::fromStdString(std::format("{}{}#{}", kArchiveScheme, path.string(), acc)));
                        c.insert(QStringLiteral("is_forward"), false);
                        c.insert(QStringLiteral("is_root_place"), false);
                        c.insert(QStringLiteral("icon"), QStringLiteral("folder"));
                        c.insert(QStringLiteral("system_icon"), QStringLiteral("folder"));
                        crumbs.append(c);
                    }
                    if (slash == std::string::npos)
                        break;
                    pos = slash + 1;
                }
            }
        } else if (kind == ELocationKind::Mtp) {
            if (const auto parsed = SMtpLocation::parse(path.string())) {
                const auto mtpCrumbs = parsed->breadcrumbs();
                for (std::size_t idx = 0; idx < mtpCrumbs.size(); ++idx) {
                    QJsonObject c;
                    c.insert(QStringLiteral("name"), QString::fromStdString(mtpCrumbs[idx].first));
                    c.insert(QStringLiteral("path"), QString::fromStdString(mtpCrumbs[idx].second));
                    c.insert(QStringLiteral("is_forward"), false);
                    c.insert(QStringLiteral("is_root_place"), idx == 0);
                    c.insert(QStringLiteral("icon"), idx == 0 ? QStringLiteral("device-mobile") : QStringLiteral("folder"));
                    c.insert(QStringLiteral("system_icon"), idx == 0 ? QStringLiteral("phone-symbolic") : QStringLiteral("folder"));
                    crumbs.append(c);
                }
            }
        } else if (kind == ELocationKind::Adb) {
            if (const auto parsed = SAdbLocation::parse(path.string())) {
                const auto adbCrumbs = parsed->breadcrumbs();
                for (std::size_t idx = 0; idx < adbCrumbs.size(); ++idx) {
                    QJsonObject c;
                    c.insert(QStringLiteral("name"), QString::fromStdString(adbCrumbs[idx].first));
                    c.insert(QStringLiteral("path"), QString::fromStdString(adbCrumbs[idx].second));
                    c.insert(QStringLiteral("is_forward"), false);
                    c.insert(QStringLiteral("is_root_place"), idx == 0);
                    c.insert(QStringLiteral("icon"), idx == 0 ? QStringLiteral("android-logo") : QStringLiteral("folder"));
                    c.insert(QStringLiteral("system_icon"), idx == 0 ? QStringLiteral("phone-symbolic") : QStringLiteral("folder"));
                    crumbs.append(c);
                }
            }
        }
        return QString::fromUtf8(QJsonDocument(crumbs).toJson(QJsonDocument::Compact));
    }

    bool CPaneHistory::canGoBack() const noexcept {
        return !mBack.empty();
    }

    bool CPaneHistory::canGoForward() const noexcept {
        return !mForward.empty();
    }

    void CPaneHistory::push(const SPaneLocation& current) {
        mBack.push_back(current);
        if (mBack.size() > kMaxHistory)
            mBack.erase(mBack.begin());
        mForward.clear();
    }

    std::optional<SPaneLocation> CPaneHistory::goBack(const SPaneLocation& current) {
        if (mBack.empty())
            return std::nullopt;
        mForward.push_back(current);
        SPaneLocation prev = std::move(mBack.back());
        mBack.pop_back();
        return prev;
    }

    std::optional<SPaneLocation> CPaneHistory::goForward(const SPaneLocation& current) {
        if (mForward.empty())
            return std::nullopt;
        mBack.push_back(current);
        SPaneLocation next = std::move(mForward.back());
        mForward.pop_back();
        return next;
    }

    void CPaneHistory::rememberSearchOrigin(const SPaneLocation& current) {
        if (current.kind != ELocationKind::Search)
            mSearchOrigin = current;
    }

    const std::optional<SPaneLocation>& CPaneHistory::searchOrigin() const noexcept {
        return mSearchOrigin;
    }

    std::optional<SPaneLocation> CPaneHistory::takeSearchOrigin() {
        auto origin = std::move(mSearchOrigin);
        mSearchOrigin.reset();
        return origin;
    }

    QString CPaneHistory::toStateJson(const SPaneLocation& current) const {
        QJsonObject obj;
        obj.insert(QStringLiteral("location"), QString::fromStdString(current.toString()));
        QJsonArray back;
        for (const auto& l : mBack)
            back.append(QString::fromStdString(l.toString()));
        QJsonArray fwd;
        for (const auto& l : mForward)
            fwd.append(QString::fromStdString(l.toString()));
        obj.insert(QStringLiteral("back"), back);
        obj.insert(QStringLiteral("forward"), fwd);
        return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    }

    bool CPaneHistory::restoreStateJson(const QString& json, std::optional<SPaneLocation>& outLocation) {
        outLocation.reset();
        const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
        if (!doc.isObject())
            return false;
        const QJsonObject obj = doc.object();
        mBack.clear();
        for (const QJsonValue& v : obj.value(QStringLiteral("back")).toArray()) {
            if (const auto l = SPaneLocation::parse(v.toString().toStdString()); l.has_value())
                mBack.push_back(*l);
        }
        mForward.clear();
        for (const QJsonValue& v : obj.value(QStringLiteral("forward")).toArray()) {
            if (const auto l = SPaneLocation::parse(v.toString().toStdString()); l.has_value())
                mForward.push_back(*l);
        }
        outLocation = SPaneLocation::parse(obj.value(QStringLiteral("location")).toString().toStdString());
        return true;
    }

} // namespace loaf
