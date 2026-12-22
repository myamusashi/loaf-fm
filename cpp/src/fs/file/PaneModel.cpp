#include "PaneModel.hpp"

#include "../../core/SettingsStore.hpp"
#include "../../core/Util.hpp"
#include "../../core/VisitTracker.hpp"
#include "../../desktop/MetadataExtractor.hpp"
#include "../../desktop/thumbnail/Provider.hpp"
#include "../../desktop/xdg/CollectionsStore.hpp"
#include "../EntrySerializer.hpp"
#include "Filter.hpp"
#include "../FolderWatcher.hpp"
#include "../GroupedRowsModel.hpp"
#include "../ListDiff.hpp"
#include "../pane/DataLoader.hpp"
#include "../PickerFilter.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qtimer.h"

#include <algorithm>
#include <filesystem>

namespace loaf {

    namespace {

        constexpr std::size_t   kResetLimit            = 2000;
        constexpr std::size_t   kLargeDirTrimThreshold = 5000;
        constexpr int           kHeapTrimDelayMs       = 2000;

        constexpr std::uint16_t kCacheName        = 1U << 0U;
        constexpr std::uint16_t kCachePath        = 1U << 1U;
        constexpr std::uint16_t kCacheDisplayName = 1U << 2U;
        constexpr std::uint16_t kCacheSizeStr     = 1U << 3U;
        constexpr std::uint16_t kCacheThumbId     = 1U << 4U;
        constexpr std::uint16_t kCacheParentPath  = 1U << 5U;
        constexpr std::uint16_t kCacheDateGroup   = 1U << 6U;
        constexpr std::uint16_t kCacheGroupLabel  = 1U << 7U;
        constexpr std::uint16_t kCacheCustomIcon  = 1U << 8U;

        // Interns static ASCII string literals from CFileClassifier on the GUI thread.
        [[nodiscard]] QString internStaticLiteral(const char* literal) {
            if (literal == nullptr || literal[0] == '\0')
                return {};
            static std::unordered_map<std::string_view, QString> kCache;
            const std::string_view                               key(literal);
            if (const auto it = kCache.find(key); it != kCache.end())
                return it->second;
            const auto [it, inserted] = kCache.emplace(key, QString::fromLatin1(literal, static_cast<qsizetype>(key.size())));
            (void)inserted;
            return it->second;
        }

    } // namespace

    CFilePaneModel::CFilePaneModel(QObject* parent) :
        QAbstractListModel(parent), mLocation{ELocationKind::Dir, homeDir(), {}, {}, false}, mShowHidden(CSettingsStore::getBool("show_hidden", false)),
        mViewMode(QString::fromStdString(CSettingsStore::getOr("view_mode", "grid"))), mPickerFilter(std::make_unique<CPickerFilter>()), mDateCtx(SDateGroupContext::create(0)),
        mScanGeneration(std::make_shared<std::atomic<std::uint64_t>>(0)), mGroupedRowsModel(new CGroupedRowsModel(this)), mDispatcher(this) {
        mSortSpec.groupBy        = CSettingsStore::getOr("group_by", "none");
        mSortSpec.groupAscending = CSettingsStore::getBool("group_ascending", true);
        mSortSpec.key            = CSettingsStore::getOr("sort_by", "name");
        mSortSpec.ascending      = CSettingsStore::getBool("sort_ascending", true);
        mSortSpec.folders        = CSettingsStore::getOr("folder_position", "first");

        mWatcher = new CFolderWatcher(this);
        connect(mWatcher, &CFolderWatcher::directoryChanged, this, &CFilePaneModel::refresh);

        mHeapTrimTimer = new QTimer(this);
        mHeapTrimTimer->setSingleShot(true);
        mHeapTrimTimer->setInterval(kHeapTrimDelayMs);
        connect(mHeapTrimTimer, &QTimer::timeout, this, []() { releaseUnusedHeap(); });

        loadStarredSet();
        updateLocationProperties();
    }

    CFilePaneModel::~CFilePaneModel() {
        mDispatcher.invalidate();
        mScanGeneration->fetch_add(1, std::memory_order_seq_cst);
        mMetadataCache.resetSilent();
        mSizeSummary.cancel();
        const std::size_t prevCount = mAllRows.size();
        mAllRows.clear();
        mAllRows.shrink_to_fit();
        mVisibleRows.clear();
        mVisibleRows.shrink_to_fit();
        mSelection.resetAll();
        releaseRowsIfLarge(prevCount);
    }

    int CFilePaneModel::rowCount(const QModelIndex& parent) const {
        if (parent.isValid())
            return 0;
        return static_cast<int>(mVisibleRows.size());
    }

    QVariant CFilePaneModel::data(const QModelIndex& index, int role) const {
        if (!index.isValid() || index.row() < 0 || static_cast<std::size_t>(index.row()) >= mVisibleRows.size())
            return {};
        const std::size_t row = static_cast<std::size_t>(index.row());
        const SFileEntry& e   = *mVisibleRows[row];

        auto              slot = [&]() -> SRowDisplayCache& {
            SRowDisplayCache& c = mRowCache[row & (mRowCache.size() - 1U)];
            if (c.entry != &e || c.epoch != mRowCacheEpoch) {
                c.entry     = &e;
                c.epoch     = mRowCacheEpoch;
                c.validMask = 0;
            }
            return c;
        };

        switch (role) {
            case NameRole: {
                auto& c = slot();
                if ((c.validMask & kCacheName) == 0U) {
                    c.name = QString::fromStdString(e.name);
                    c.validMask |= kCacheName;
                }
                return c.name;
            }
            case PathRole: {
                auto& c = slot();
                if ((c.validMask & kCachePath) == 0U) {
                    c.path = QString::fromStdString(e.path);
                    c.validMask |= kCachePath;
                }
                return c.path;
            }
            case IsDirRole: return e.isDir;
            case IsSymlinkRole: return e.isSymlink;
            case IsHiddenRole: return e.isHidden;
            case SizeRole: return static_cast<qulonglong>(e.size);
            case SizeStrRole: {
                if (e.isDir)
                    return QString{};
                auto& c = slot();
                if ((c.validMask & kCacheSizeStr) == 0U) {
                    c.sizeStr = QString::fromStdString(formatSize(e.size));
                    c.validMask |= kCacheSizeStr;
                }
                return c.sizeStr;
            }
            case ModifiedRole: return static_cast<qlonglong>(e.modified);
            case IconRole: return internStaticLiteral(e.icon);
            case SystemIconRole: return internStaticLiteral(e.systemIcon);
            case CategoryRole: return internStaticLiteral(e.category);
            case ThumbableRole: return e.thumbable || !e.customIconImage.empty();
            case ThumbIdRole: {
                if (!e.thumbable && e.customIconImage.empty())
                    return QString{};
                auto& c = slot();
                if ((c.validMask & kCacheThumbId) == 0U) {
                    c.thumbId = CEntrySerializer::thumbIdFor(e);
                    c.validMask |= kCacheThumbId;
                }
                return c.thumbId;
            }
            case DetailRole: return e.detail.empty() ? QString{} : QString::fromStdString(e.detail);
            case DisplayNameRole: {
                auto& c = slot();
                if ((c.validMask & kCacheDisplayName) == 0U) {
                    if (e.displayName == e.name) {
                        if ((c.validMask & kCacheName) == 0U) {
                            c.name = QString::fromStdString(e.name);
                            c.validMask |= kCacheName;
                        }
                        c.displayName = c.name;
                    } else {
                        c.displayName = QString::fromStdString(e.displayName);
                    }
                    c.validMask |= kCacheDisplayName;
                }
                return c.displayName;
            }
            case StarredRole: return !mStarredPaths.empty() && mStarredPaths.contains(e.path);
            case ParentPathRole: {
                auto& c = slot();
                if ((c.validMask & kCacheParentPath) == 0U) {
                    c.parentPath = CEntrySerializer::parentPathString(e.path);
                    c.validMask |= kCacheParentPath;
                }
                return c.parentPath;
            }
            case DateGroupRole: {
                auto& c = slot();
                if ((c.validMask & kCacheDateGroup) == 0U) {
                    c.dateGroup = QString::fromStdString(CFileSorter::dateGroupLabel(e.modified, mDateCtx));
                    c.validMask |= kCacheDateGroup;
                }
                return c.dateGroup;
            }
            case GroupLabelRole: {
                if (mSortSpec.groupBy == "none")
                    return QString{};
                auto& c = slot();
                if ((c.validMask & kCacheGroupLabel) == 0U) {
                    if (mSortSpec.groupBy == "modified") {
                        if ((c.validMask & kCacheDateGroup) == 0U) {
                            c.dateGroup = QString::fromStdString(CFileSorter::dateGroupLabel(e.modified, mDateCtx));
                            c.validMask |= kCacheDateGroup;
                        }
                        c.groupLabel = c.dateGroup;
                    } else {
                        c.groupLabel = QString::fromStdString(CFileSorter::groupLabel(e, mSortSpec.groupBy, mDateCtx));
                    }
                    c.validMask |= kCacheGroupLabel;
                }
                return c.groupLabel;
            }
            case CustomIconRole: return e.customIconSpec.empty() ? QString{} : QString::fromStdString(e.customIconSpec);
            case SelectedRole: return mSelection.contains(e.path);
            case CustomIconKindRole:
            case CustomIconNameRole:
            case CustomIconWeightRole:
            case CustomIconColorRole: {
                if (e.customIconSpec.empty())
                    return QString{};
                auto& c = slot();
                if ((c.validMask & kCacheCustomIcon) == 0U) {
                    const SParsedCustomIcon parsed = CEntrySerializer::parseCustomIcon(e.customIconSpec);
                    c.customIconKind               = parsed.kind;
                    c.customIconName               = parsed.name;
                    c.customIconWeight             = parsed.weight;
                    c.customIconColor              = parsed.color;
                    c.validMask |= kCacheCustomIcon;
                }
                if (role == CustomIconKindRole)
                    return c.customIconKind;
                if (role == CustomIconNameRole)
                    return c.customIconName;
                if (role == CustomIconWeightRole)
                    return c.customIconWeight;
                return c.customIconColor;
            }
            default: return {};
        }
    }

    QObject* CFilePaneModel::groupedRowsModel() const {
        return mGroupedRowsModel;
    }

    QHash<int, QByteArray> CFilePaneModel::roleNames() const {
        static const QHash<int, QByteArray> kRoles = {
            {NameRole, "name"},
            {PathRole, "path"},
            {IsDirRole, "is_dir"},
            {IsSymlinkRole, "is_symlink"},
            {IsHiddenRole, "is_hidden"},
            {SizeRole, "size"},
            {SizeStrRole, "size_str"},
            {ModifiedRole, "modified"},
            {IconRole, "icon"},
            {SystemIconRole, "system_icon"},
            {CategoryRole, "category"},
            {ThumbableRole, "thumbable"},
            {ThumbIdRole, "thumb_id"},
            {DetailRole, "detail"},
            {DisplayNameRole, "display_name"},
            {StarredRole, "starred"},
            {ParentPathRole, "parent_path"},
            {DateGroupRole, "date_group"},
            {GroupLabelRole, "group_label"},
            {CustomIconRole, "custom_icon"},
            {SelectedRole, "selected"},
            {CustomIconKindRole, "custom_icon_kind"},
            {CustomIconNameRole, "custom_icon_name"},
            {CustomIconWeightRole, "custom_icon_weight"},
            {CustomIconColorRole, "custom_icon_color"},
        };
        return kRoles;
    }

    QString CFilePaneModel::locationKind() const {
        return mLocation.kindName();
    }

    void CFilePaneModel::setViewModeTransient(const QString& mode) {
        if (mViewMode == mode)
            return;
        mViewMode = mode;
        emit view_modeChanged();
        syncGroupedRowsModel();
    }

    bool CFilePaneModel::readOnly() const {
        return mLocation.isReadOnly();
    }

    void CFilePaneModel::setPath(const QString& path) {
        if (const auto loc = SPaneLocation::parse(path.toStdString()); loc.has_value())
            navigateTo(*loc, true);
    }

    void CFilePaneModel::navigateUp() {
        if (auto parent = mLocation.parentLocation(); parent.has_value())
            navigateTo(std::move(*parent), true);
    }

    void CFilePaneModel::goBack() {
        auto prev = mHistory.goBack(mLocation);
        if (!prev.has_value())
            return;
        navigateTo(std::move(*prev), false);
        emit can_go_backChanged();
        emit can_go_forwardChanged();
    }

    void CFilePaneModel::goForward() {
        auto next = mHistory.goForward(mLocation);
        if (!next.has_value())
            return;
        navigateTo(std::move(*next), false);
        emit can_go_backChanged();
        emit can_go_forwardChanged();
    }

    void CFilePaneModel::refresh() {
        startScan(false);
    }

    void CFilePaneModel::refresh_with_reset() {
        startScan(true);
    }

    void CFilePaneModel::setFilter(const QString& text) {
        if (mFilterText == text)
            return;
        mFilterText  = text;
        mFilterLower = CFileFilter::lowerFilter(text.toStdString());
        emit filter_textChanged();
        rebuildVisibleRows(false);
    }

    void CFilePaneModel::toggleShowHidden() {
        mShowHidden = !mShowHidden;
        CSettingsStore::setBool("show_hidden", mShowHidden);
        emit show_hiddenChanged();
        if (!mNavigating)
            rebuildVisibleRows(false);
    }

    void CFilePaneModel::setGroup(const QString& key) {
        const std::string next = key.toStdString();
        if (mSortSpec.groupBy == next)
            return;
        mSortSpec.groupBy = next;
        CSettingsStore::set("group_by", next);
        emit group_byChanged();
        if (!mNavigating)
            rebuildVisibleRows(false);
    }

    void CFilePaneModel::toggleGroupOrder() {
        mSortSpec.groupAscending = !mSortSpec.groupAscending;
        CSettingsStore::setBool("group_ascending", mSortSpec.groupAscending);
        emit group_ascendingChanged();
        if (!mNavigating)
            rebuildVisibleRows(false);
    }

    void CFilePaneModel::set_group(const QString& key, bool ascending) {
        const std::string next       = key.toStdString();
        const bool        keyChanged = mSortSpec.groupBy != next;
        const bool        ascChanged = mSortSpec.groupAscending != ascending;
        if (!keyChanged && !ascChanged)
            return;
        mSortSpec.groupBy        = next;
        mSortSpec.groupAscending = ascending;
        CSettingsStore::set("group_by", next);
        CSettingsStore::setBool("group_ascending", ascending);
        if (keyChanged)
            emit group_byChanged();
        if (ascChanged)
            emit group_ascendingChanged();
        if (!mNavigating)
            rebuildVisibleRows(false);
    }

    void CFilePaneModel::setSort(const QString& key) {
        const std::string next = key.toStdString();
        if (mSortSpec.key == next)
            return;
        mSortSpec.key = next;
        CSettingsStore::set("sort_by", next);
        emit sort_byChanged();
        if (!mNavigating)
            rebuildVisibleRows(false);
    }

    void CFilePaneModel::toggleSortOrder() {
        mSortSpec.ascending = !mSortSpec.ascending;
        CSettingsStore::setBool("sort_ascending", mSortSpec.ascending);
        emit sort_ascendingChanged();
        if (!mNavigating)
            rebuildVisibleRows(false);
    }

    void CFilePaneModel::set_sort(const QString& key, bool ascending) {
        const std::string next       = key.toStdString();
        const bool        keyChanged = mSortSpec.key != next;
        const bool        ascChanged = mSortSpec.ascending != ascending;
        if (!keyChanged && !ascChanged)
            return;
        mSortSpec.key       = next;
        mSortSpec.ascending = ascending;
        CSettingsStore::set("sort_by", next);
        CSettingsStore::setBool("sort_ascending", ascending);
        if (keyChanged)
            emit sort_byChanged();
        if (ascChanged)
            emit sort_ascendingChanged();
        if (!mNavigating)
            rebuildVisibleRows(false);
    }

    void CFilePaneModel::changeFolderPosition(const QString& pos) {
        const std::string next = pos.toStdString();
        if (mSortSpec.folders == next)
            return;
        mSortSpec.folders = next;
        CSettingsStore::set("folder_position", next);
        emit folder_positionChanged();
        if (!mNavigating)
            rebuildVisibleRows(false);
    }

    void CFilePaneModel::setView(const QString& mode) {
        if (mViewMode == mode)
            return;
        mViewMode = mode;
        CSettingsStore::set("view_mode", mode.toStdString());
        emit view_modeChanged();
        syncGroupedRowsModel();
    }

    void CFilePaneModel::toggleViewMode() {
        setView(mViewMode == QLatin1StringView("grid") ? QStringLiteral("list") : QStringLiteral("grid"));
    }

    void CFilePaneModel::open_trash() {
        navigateTo(SPaneLocation{ELocationKind::Trash, {}, {}, {}, false}, true);
    }

    void CFilePaneModel::open_recent() {
        navigateTo(SPaneLocation{ELocationKind::Recent, {}, {}, {}, false}, true);
    }

    void CFilePaneModel::open_starred() {
        navigateTo(SPaneLocation{ELocationKind::Starred, {}, {}, {}, false}, true);
    }

    void CFilePaneModel::search(const QString& query, const QString& scope, bool contents) {
        const QString trimmed = query.trimmed();
        if (trimmed.isEmpty()) {
            clear_search();
            return;
        }
        mHistory.rememberSearchOrigin(mLocation);

        std::filesystem::path root = homeDir();
        if (const auto& origin = mHistory.searchOrigin(); scope == QLatin1StringView("folder") && origin.has_value() && origin->kind == ELocationKind::Dir)
            root = origin->path;
        else if (scope.startsWith(QLatin1Char('/')))
            root = std::filesystem::path(scope.toStdString());

        mSearchQuery = trimmed;
        emit search_queryChanged();
        navigateTo(SPaneLocation{ELocationKind::Search, std::move(root), {}, trimmed.toStdString(), contents}, false);
    }

    void CFilePaneModel::clear_search() {
        if (!mSearchQuery.isEmpty()) {
            mSearchQuery.clear();
            emit search_queryChanged();
        }
        if (mSearching) {
            mSearching = false;
            emit searchingChanged();
        }
        if (mLocation.kind == ELocationKind::Search) {
            SPaneLocation prev = mHistory.takeSearchOrigin().value_or(SPaneLocation{ELocationKind::Dir, homeDir(), {}, {}, false});
            navigateTo(std::move(prev), false);
        }
    }

    QString CFilePaneModel::pathAt(int row) const {
        if (row < 0 || static_cast<std::size_t>(row) >= mVisibleRows.size())
            return {};
        return QString::fromStdString(mVisibleRows[static_cast<std::size_t>(row)]->path);
    }

    int CFilePaneModel::findVisibleRow(std::string_view path) const {
        if (mPathToRowEpoch != mRowCacheEpoch) {
            mPathToRow.clear();
            mPathToRow.reserve(mVisibleRows.size());
            for (std::size_t i = 0; i < mVisibleRows.size(); ++i)
                mPathToRow.emplace(mVisibleRows[i]->path, static_cast<int>(i));
            mPathToRowEpoch = mRowCacheEpoch;
        }
        const auto it = mPathToRow.find(path);
        return it != mPathToRow.end() ? it->second : -1;
    }

    int CFilePaneModel::rowOf(const QString& path) const {
        const QByteArray utf8 = path.toUtf8();
        return findVisibleRow(std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())));
    }

    QStringList CFilePaneModel::pathsForRows(const QList<int>& rows) const {
        QStringList out;
        for (const int r : rows) {
            if (r >= 0 && static_cast<std::size_t>(r) < mVisibleRows.size())
                out.append(QString::fromStdString(mVisibleRows[static_cast<std::size_t>(r)]->path));
        }
        return out;
    }

    QString CFilePaneModel::paths_in_range(int a, int b) const {
        QJsonArray arr;
        if (mVisibleRows.empty())
            return QStringLiteral("[]");
        const int lo = std::max(0, std::min(a, b));
        const int hi = std::min(static_cast<int>(mVisibleRows.size()) - 1, std::max(a, b));
        for (int i = lo; i <= hi; ++i)
            arr.append(QString::fromStdString(mVisibleRows[static_cast<std::size_t>(i)]->path));
        return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }

    QString CFilePaneModel::rows_matching(const QString& pattern) const {
        const std::string patLower = CFileFilter::lowerFilter(pattern.toStdString());
        QJsonArray        arr;
        for (std::size_t i = 0; i < mVisibleRows.size(); ++i) {
            if (CFileFilter::fnmatchGlob(patLower, mVisibleRows[i]->nameLower))
                arr.append(static_cast<int>(i));
        }
        return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }

    QString CFilePaneModel::filter_existing(const QString& pathsJson) const {
        const QJsonDocument doc = QJsonDocument::fromJson(pathsJson.toUtf8());
        QJsonArray          out;
        if (!doc.isArray())
            return QStringLiteral("[]");
        std::unordered_set<std::string> present;
        present.reserve(mVisibleRows.size());
        for (const auto& e : mVisibleRows)
            present.insert(e->path);
        for (const QJsonValue& v : doc.array()) {
            const QString s = v.toString();
            if (present.contains(s.toStdString()))
                out.append(s);
        }
        return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
    }

    QString CFilePaneModel::item_json(int row) const {
        if (row < 0 || static_cast<std::size_t>(row) >= mVisibleRows.size())
            return QStringLiteral("{}");
        const SFileEntry& e = *mVisibleRows[static_cast<std::size_t>(row)];
        return QString::fromUtf8(QJsonDocument(CEntrySerializer::entryToJson(row, e, mDateCtx, mSortSpec.groupBy, mStarredPaths.contains(e.path))).toJson(QJsonDocument::Compact));
    }

    QString CFilePaneModel::items_json_slice(int start, int count) const {
        return CEntrySerializer::itemsJsonSlice(mVisibleRows, start, count, mDateCtx, mSortSpec.groupBy, mStarredPaths);
    }

    QVariantMap CFilePaneModel::item_variant(int row) const {
        if (row < 0 || static_cast<std::size_t>(row) >= mVisibleRows.size())
            return {};
        const SFileEntry& e = *mVisibleRows[static_cast<std::size_t>(row)];
        return CEntrySerializer::entryToVariant(row, e, mDateCtx, mSortSpec.groupBy, mStarredPaths.contains(e.path));
    }

    QVariantList CFilePaneModel::items_slice(int start, int count) const {
        return CEntrySerializer::itemsVariantSlice(mVisibleRows, start, count, mDateCtx, mSortSpec.groupBy, mStarredPaths);
    }

    QList<int> CFilePaneModel::rows_matching_list(const QString& pattern) const {
        const std::string patLower = CFileFilter::lowerFilter(pattern.toStdString());
        QList<int>        out;
        for (std::size_t i = 0; i < mVisibleRows.size(); ++i) {
            if (CFileFilter::fnmatchGlob(patLower, mVisibleRows[i]->nameLower))
                out.append(static_cast<int>(i));
        }
        return out;
    }

    void CFilePaneModel::apply_view_prefs(const QString& viewMode, const QString& sortBy, bool sortAscending, const QString& groupBy, bool groupAscending,
                                          const QString& folderPosition, bool showHidden, bool persist) {
        const std::string nextSort    = sortBy.toStdString();
        const std::string nextGroup   = groupBy.toStdString();
        const std::string nextFolders = folderPosition.toStdString();

        const bool        viewChanged     = !viewMode.isEmpty() && mViewMode != viewMode;
        const bool        sortChanged     = !nextSort.empty() && mSortSpec.key != nextSort;
        const bool        sortAscChanged  = mSortSpec.ascending != sortAscending;
        const bool        groupChanged    = !nextGroup.empty() && mSortSpec.groupBy != nextGroup;
        const bool        groupAscChanged = mSortSpec.groupAscending != groupAscending;
        const bool        foldersChanged  = !nextFolders.empty() && mSortSpec.folders != nextFolders;
        const bool        hiddenChanged   = mShowHidden != showHidden;

        if (!viewChanged && !sortChanged && !sortAscChanged && !groupChanged && !groupAscChanged && !foldersChanged && !hiddenChanged)
            return;

        if (viewChanged)
            mViewMode = viewMode;
        if (sortChanged)
            mSortSpec.key = nextSort;
        if (sortAscChanged)
            mSortSpec.ascending = sortAscending;
        if (groupChanged)
            mSortSpec.groupBy = nextGroup;
        if (groupAscChanged)
            mSortSpec.groupAscending = groupAscending;
        if (foldersChanged)
            mSortSpec.folders = nextFolders;
        if (hiddenChanged)
            mShowHidden = showHidden;

        if (persist) {
            if (viewChanged)
                CSettingsStore::set("view_mode", mViewMode.toStdString());
            if (sortChanged)
                CSettingsStore::set("sort_by", mSortSpec.key);
            if (sortAscChanged)
                CSettingsStore::setBool("sort_ascending", mSortSpec.ascending);
            if (groupChanged)
                CSettingsStore::set("group_by", mSortSpec.groupBy);
            if (groupAscChanged)
                CSettingsStore::setBool("group_ascending", mSortSpec.groupAscending);
            if (foldersChanged)
                CSettingsStore::set("folder_position", mSortSpec.folders);
            if (hiddenChanged)
                CSettingsStore::setBool("show_hidden", mShowHidden);
        }

        if (viewChanged)
            emit view_modeChanged();
        if (sortChanged)
            emit sort_byChanged();
        if (sortAscChanged)
            emit sort_ascendingChanged();
        if (groupChanged)
            emit group_byChanged();
        if (groupAscChanged)
            emit group_ascendingChanged();
        if (foldersChanged)
            emit folder_positionChanged();
        if (hiddenChanged)
            emit show_hiddenChanged();

        if (mNavigating)
            return;
        if (sortChanged || sortAscChanged || groupChanged || groupAscChanged || foldersChanged || hiddenChanged)
            rebuildVisibleRows(false);
        else if (viewChanged)
            syncGroupedRowsModel();
    }

    void CFilePaneModel::set_grouped_layout_metrics(int cols, double cellHeight, double sectionHeaderHeight) {
        const int safeCols = std::max(0, cols);
        if (mGroupedCols == safeCols && qFuzzyCompare(mGroupedCellHeight + 1.0, cellHeight + 1.0) && qFuzzyCompare(mGroupedSectionHeaderHeight + 1.0, sectionHeaderHeight + 1.0))
            return;
        mGroupedCols                = safeCols;
        mGroupedCellHeight          = cellHeight;
        mGroupedSectionHeaderHeight = sectionHeaderHeight;
        syncGroupedRowsModel();
    }

    void CFilePaneModel::update_grouped_layout(int cols, double cellH, double sectionHeaderH) {
        mGroupedCols                = std::max(0, cols);
        mGroupedCellHeight          = cellH;
        mGroupedSectionHeaderHeight = sectionHeaderH;
        if (mGroupedCols <= 0) {
            mGroupedRowsModel->clear();
            return;
        }
        mGroupedRowsModel->rebuild(mVisibleRows, mSortSpec, mDateCtx, mGroupedCols, mGroupedCellHeight, mGroupedSectionHeaderHeight);
    }

    void CFilePaneModel::syncGroupedRowsModel() {
        if (mNavigating)
            return;
        if (mViewMode == QLatin1StringView("list") || mSortSpec.groupBy == "none" || mGroupedCols <= 0 || mGroupedCellHeight <= 0.0 || mVisibleRows.empty()) {
            mGroupedRowsModel->clear();
            return;
        }
        mGroupedRowsModel->rebuild(mVisibleRows, mSortSpec, mDateCtx, mGroupedCols, mGroupedCellHeight, mGroupedSectionHeaderHeight);
    }

    void CFilePaneModel::clear_entries() {
        mScanGeneration->fetch_add(1, std::memory_order_seq_cst);
        mSizeSummary.cancel();
        mWatcher->unwatch();

        const std::size_t prevCount = mAllRows.size();
        if (mLoading) {
            mLoading = false;
            emit loadingChanged();
        }
        if (mSearching) {
            mSearching = false;
            emit searchingChanged();
        }
        if (!mDirectorySizeText.isEmpty() || !mDirectorySizeState.isEmpty()) {
            mDirectorySizeText.clear();
            mDirectorySizeState.clear();
            emit directory_size_textChanged();
            emit directory_size_stateChanged();
        }
        if (!mSelectionSizeText.isEmpty() || !mSelectionSizeState.isEmpty()) {
            mSelectionSizeText.clear();
            mSelectionSizeState.clear();
            emit selection_size_textChanged();
            emit selection_size_stateChanged();
        }
        if (mMetadataCache.clearAndBump())
            emit meta_revisionChanged();
        if (mSelection.clearWithBand())
            emit selection_changed();
        mGroupedRowsModel->clear();
        if (!mVisibleRows.empty()) {
            beginResetModel();
            mVisibleRows.clear();
            mVisibleRows.shrink_to_fit();
            endResetModel();
            emit item_countChanged();
        }
        mAllRows.clear();
        mAllRows.shrink_to_fit();
        releaseRowsIfLarge(prevCount);
    }

    bool CFilePaneModel::is_selected(const QString& path) const {
        return mSelection.isSelected(path);
    }

    QStringList CFilePaneModel::selected_paths() const {
        return mSelection.selectedPaths(mVisibleRows);
    }

    QVariantList CFilePaneModel::selected_items() const {
        QVariantList out;
        if (mSelection.empty())
            return out;
        out.reserve(static_cast<qsizetype>(mSelection.count()));
        for (std::size_t i = 0; i < mVisibleRows.size(); ++i) {
            const SFileEntry& e = *mVisibleRows[i];
            if (mSelection.contains(e.path))
                out.append(CEntrySerializer::entryToVariant(static_cast<int>(i), e, mDateCtx, mSortSpec.groupBy, mStarredPaths.contains(e.path)));
        }
        return out;
    }

    void CFilePaneModel::clear_selection() {
        constexpr int    kIncrementalLimit = 64;
        std::vector<int> affected;
        const bool       incremental = mSelection.count() <= kIncrementalLimit;
        if (incremental) {
            affected.reserve(static_cast<std::size_t>(mSelection.count()));
            for (const std::string& p : mSelection.selectedPathsSet()) {
                if (const int r = findVisibleRow(p); r >= 0)
                    affected.push_back(r);
            }
        }
        if (mSelection.clear()) {
            if (incremental)
                emitSelectionDataChanged(affected);
            else
                emitAllSelectionDataChanged();
            notifySelectionChanged();
        }
    }

    void CFilePaneModel::select_single(const QString& path) {
        constexpr int    kIncrementalLimit = 64;
        std::vector<int> affected;
        const bool       incremental = mSelection.count() <= kIncrementalLimit;
        if (incremental) {
            affected.reserve(static_cast<std::size_t>(mSelection.count()) + 1U);
            for (const std::string& p : mSelection.selectedPathsSet()) {
                if (const int r = findVisibleRow(p); r >= 0)
                    affected.push_back(r);
            }
            if (const int nextRow = rowOf(path); nextRow >= 0)
                affected.push_back(nextRow);
        }
        if (mSelection.selectSingle(path)) {
            if (incremental)
                emitSelectionDataChanged(affected);
            else
                emitAllSelectionDataChanged();
            notifySelectionChanged();
        }
    }

    void CFilePaneModel::toggle_selection(const QString& path) {
        if (mSelection.toggle(path)) {
            if (const int r = rowOf(path); r >= 0)
                emit dataChanged(index(r, 0), index(r, 0), {SelectedRole});
            notifySelectionChanged();
        }
    }

    void CFilePaneModel::select_paths(const QStringList& paths) {
        constexpr int    kIncrementalLimit = 64;
        std::vector<int> affected;
        const bool       incremental = (mSelection.count() + static_cast<int>(paths.size())) <= kIncrementalLimit;
        if (incremental) {
            affected.reserve(static_cast<std::size_t>(mSelection.count()) + static_cast<std::size_t>(paths.size()));
            for (const std::string& p : mSelection.selectedPathsSet()) {
                if (const int r = findVisibleRow(p); r >= 0)
                    affected.push_back(r);
            }
            for (const QString& p : paths) {
                if (const int r = rowOf(p); r >= 0)
                    affected.push_back(r);
            }
        }
        mSelection.selectPaths(paths);
        if (incremental)
            emitSelectionDataChanged(affected);
        else
            emitAllSelectionDataChanged();
        notifySelectionChanged();
    }

    void CFilePaneModel::select_all() {
        mSelection.selectAll(mVisibleRows);
        emitAllSelectionDataChanged();
        notifySelectionChanged();
    }

    void CFilePaneModel::invert_selection() {
        mSelection.invert(mVisibleRows);
        emitAllSelectionDataChanged();
        notifySelectionChanged();
    }

    void CFilePaneModel::select_pattern(const QString& pattern) {
        mSelection.selectPattern(pattern, mVisibleRows);
        emitAllSelectionDataChanged();
        notifySelectionChanged();
    }

    void CFilePaneModel::select_range(int a, int b) {
        mSelection.selectRange(a, b, mVisibleRows);
        emitAllSelectionDataChanged();
        notifySelectionChanged();
    }

    void CFilePaneModel::select_grid_rect(int fromRow, int toRow, int cols, bool grouped) {
        mSelection.selectGridRect(fromRow, toRow, cols, grouped, mVisibleRows, mGroupedRowsModel);
        emitAllSelectionDataChanged();
        notifySelectionChanged();
    }

    void CFilePaneModel::trim_selection() {
        if (mSelection.trim(mVisibleRows)) {
            emitAllSelectionDataChanged();
            notifySelectionChanged();
        }
    }

    void CFilePaneModel::begin_band_selection(bool additive) {
        mSelection.beginBand(additive);
    }

    void CFilePaneModel::update_band_rows(const QList<int>& hitRows) {
        constexpr int            kIncrementalLimit = 64;
        const bool               incremental       = mSelection.count() <= kIncrementalLimit && hitRows.size() <= kIncrementalLimit;
        CPaneSelection::TPathSet before;
        if (incremental)
            before = mSelection.selectedPathsSet();
        if (mSelection.updateBandRows(hitRows, mVisibleRows)) {
            if (incremental) {
                std::vector<int> affected;
                const auto&      after = mSelection.selectedPathsSet();
                for (const std::string& p : before) {
                    if (!after.contains(p)) {
                        if (const int r = findVisibleRow(p); r >= 0)
                            affected.push_back(r);
                    }
                }
                for (const std::string& p : after) {
                    if (!before.contains(p)) {
                        if (const int r = findVisibleRow(p); r >= 0)
                            affected.push_back(r);
                    }
                }
                emitSelectionDataChanged(affected);
            } else {
                emitAllSelectionDataChanged();
            }
            notifySelectionChanged();
        }
    }

    void CFilePaneModel::end_band_selection() {
        mSelection.endBand();
    }

    void CFilePaneModel::emitSelectionDataChanged(const std::vector<int>& changedRows) {
        if (changedRows.empty() || mVisibleRows.empty())
            return;
        std::vector<int> sorted = changedRows;
        std::sort(sorted.begin(), sorted.end());
        sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
        std::size_t i = 0;
        while (i < sorted.size()) {
            const int start = sorted[i];
            int       end   = start;
            while (i + 1 < sorted.size() && sorted[i + 1] == end + 1) {
                ++i;
                end = sorted[i];
            }
            emit dataChanged(index(start, 0), index(end, 0), {SelectedRole});
            ++i;
        }
    }

    void CFilePaneModel::emitAllSelectionDataChanged() {
        if (!mVisibleRows.empty())
            emit dataChanged(index(0, 0), index(static_cast<int>(mVisibleRows.size()) - 1, 0), {SelectedRole});
    }

    void CFilePaneModel::notifySelectionChanged() {
        emit selection_changed();
        updateSelectionSize();
    }

    void CFilePaneModel::applySelectionSize(const SSizeSummaryResult& result) {
        if (mSelectionSizeText != result.text) {
            mSelectionSizeText = result.text;
            emit selection_size_textChanged();
        }
        if (mSelectionSizeState != result.state) {
            mSelectionSizeState = result.state;
            emit selection_size_stateChanged();
        }
    }

    void CFilePaneModel::updateSelectionSize() {
        mSizeSummary.cancel();
        applySelectionSize(CPaneSizeSummary::selectionSummary(mSelection, mVisibleRows));
    }

    void CFilePaneModel::updateDirectorySizeSummary() {
        const SSizeSummaryResult summary = CPaneSizeSummary::directorySummary(mVisibleRows);
        if (mDirectorySizeText != summary.text) {
            mDirectorySizeText = summary.text;
            emit directory_size_textChanged();
        }
        if (mDirectorySizeState != summary.state) {
            mDirectorySizeState = summary.state;
            emit directory_size_stateChanged();
        }
    }

    void CFilePaneModel::scheduleHeapTrim() {
        if (mHeapTrimTimer != nullptr)
            mHeapTrimTimer->start();
    }

    void CFilePaneModel::releaseRowsIfLarge(std::size_t previousCount) {
        if (previousCount > kLargeDirTrimThreshold)
            releaseUnusedHeap();
    }

    QString CFilePaneModel::groups_json() const {
        return CEntrySerializer::groupsJson(mVisibleRows, mSortSpec, mDateCtx);
    }

    const std::vector<CFilePaneModel::SListGroupSpan>& CFilePaneModel::listGroupSpans() const {
        if (mListGroupSpansEpoch == mRowCacheEpoch)
            return mListGroupSpans;
        mListGroupSpansEpoch = mRowCacheEpoch;
        CBandHitTester::computeListGroupSpans(mVisibleRows, mSortSpec, mDateCtx, mListGroupSpans);
        return mListGroupSpans;
    }

    bool CFilePaneModel::isRowSelected(int row) const noexcept {
        if (row < 0 || static_cast<std::size_t>(row) >= mVisibleRows.size())
            return false;
        return mSelection.contains(mVisibleRows[static_cast<std::size_t>(row)]->path);
    }

    QList<int> CFilePaneModel::gridBandHits(double x, double y, double w, double h, double cellW, double cellH, int cols) const {
        return CBandHitTester::gridBandHits(static_cast<int>(mVisibleRows.size()), x, y, w, h, cellW, cellH, cols);
    }

    QList<int> CFilePaneModel::listBandHits(double y, double h, double rowH, double spacing, double sectionHeaderH, double originY, const QVariantMap& materializedYs) const {
        const bool  grouped = (mSortSpec.groupBy != "none");
        const auto& spans   = grouped ? listGroupSpans() : mListGroupSpans;
        return CBandHitTester::listBandHits(static_cast<int>(mVisibleRows.size()), grouped, spans, y, h, rowH, spacing, sectionHeaderH, originY, materializedYs);
    }

    QString CFilePaneModel::getState() const {
        return mHistory.toStateJson(mLocation);
    }

    void CFilePaneModel::restoreState(const QString& json) {
        std::optional<SPaneLocation> loc;
        if (!mHistory.restoreStateJson(json, loc))
            return;
        if (loc.has_value())
            navigateTo(*loc, false);
        emit can_go_backChanged();
        emit can_go_forwardChanged();
    }

    void CFilePaneModel::setSelectedSizePaths(const QStringList& paths) {
        mSizeSummary.computeForPaths(paths, mVisibleRows, mDispatcher, [this](SSizeSummaryResult result) { applySelectionSize(result); });
    }

    void CFilePaneModel::set_selected_size_paths(const QString& pathsJson) {
        const QJsonDocument doc = QJsonDocument::fromJson(pathsJson.toUtf8());
        QStringList         list;
        if (doc.isArray()) {
            for (const QJsonValue& v : doc.array())
                list.append(v.toString());
        }
        setSelectedSizePaths(list);
    }

    void CFilePaneModel::reload_starred() {
        loadStarredSet();
        if (!mVisibleRows.empty())
            emit dataChanged(index(0, 0), index(static_cast<int>(mVisibleRows.size()) - 1, 0), {StarredRole});
    }

    QString CFilePaneModel::all_columns_json() const {
        return QString::fromStdString(CMetadataExtractor::metadataCatalogJson());
    }

    void CFilePaneModel::set_extra_columns(const QString& columnsJson) {
        if (!mMetadataCache.setExtraColumns(columnsJson))
            return;
        startMetadataExtraction();
    }

    QString CFilePaneModel::entry_meta(const QString& path, const QString& key) const {
        return mMetadataCache.value(path, key);
    }

    void CFilePaneModel::set_picker_rules(const QString& filterJson, bool directoriesOnly) {
        mPickerFilter->setRules(filterJson, directoriesOnly);
        rebuildVisibleRows(false);
    }

    bool CFilePaneModel::is_remote_location() const {
        return mLocation.isRemote();
    }

    void CFilePaneModel::applyRowsForTesting(std::vector<EntryPtr> nextRows) {
        applyVisibleDiff(std::move(nextRows), false);
    }

    void CFilePaneModel::loadStarredSet() {
        mStarredPaths.clear();
        for (const auto& p : CXdgCollectionsStore::starred())
            mStarredPaths.insert(p.string());
    }

    void CFilePaneModel::startMetadataExtraction() {
        mMetadataCache.startExtraction(mVisibleRows, mDispatcher, [this]() { emit meta_revisionChanged(); });
    }

    void CFilePaneModel::navigateTo(SPaneLocation next, bool recordHistory) {
        mMetadataCache.resetSilent();
        if (mAllRows.size() > kLargeDirTrimThreshold) {
            const std::size_t prevCount = mAllRows.size();
            mAllRows.clear();
            mAllRows.shrink_to_fit();
            releaseRowsIfLarge(prevCount);
        }
        scheduleHeapTrim();
        const bool changingLocation = (next != mLocation);
        if (changingLocation && mLocation.kind == ELocationKind::Dir)
            CThumbnailProvider::cancelDirectory(mLocation.path.string());
        if (recordHistory && changingLocation) {
            mHistory.push(mLocation);
            emit can_go_backChanged();
            emit can_go_forwardChanged();
        }
        mLocation = std::move(next);
        if (mLocation.kind == ELocationKind::Dir) {
            const std::string visitPath = mLocation.path.string();
            runBulk([visitPath]() { CVisitTracker::recordVisit(visitPath); });
            mWatcher->watch(mLocation.path);
        } else {
            mWatcher->unwatch();
        }
        // Defer row/grouped rebuilds while view-preference slots sync for the incoming folder.
        mNavigating = true;
        updateLocationProperties();
        mNavigating = false;
        startScan(true);
    }

    void CFilePaneModel::updateLocationProperties() {
        mCurrentPath     = QString::fromStdString(mLocation.toString());
        mCurrentDirName  = mLocation.displayName();
        mBreadcrumbsJson = mLocation.breadcrumbsJson();

        emit current_pathChanged();
        emit current_dir_nameChanged();
        emit location_kindChanged();
        emit breadcrumbs_jsonChanged();
        emit read_onlyChanged();
    }

    void CFilePaneModel::startScan(bool resetModel) {
        const std::uint64_t gen = mScanGeneration->fetch_add(1, std::memory_order_seq_cst) + 1;

        if (!mDirectorySizeText.isEmpty()) {
            mDirectorySizeText.clear();
            emit directory_size_textChanged();
        }
        if (!mDirectorySizeState.isEmpty()) {
            mDirectorySizeState.clear();
            emit directory_size_stateChanged();
        }

        if (!mLoading) {
            mLoading = true;
            emit loadingChanged();
        }

        const SPaneLocation loc        = mLocation;
        const bool          showHidden = mShowHidden;
        const SSortSpec     sortSpec   = mSortSpec;
        const auto          dateCtx    = SDateGroupContext::create(0);
        auto                genPtr     = mScanGeneration;
        const auto          token      = mDispatcher.token();

        auto                cancelled = [genPtr, gen]() { return genPtr->load(std::memory_order_seq_cst) != gen; };

        if (loc.kind == ELocationKind::Search) {
            if (!mSearching) {
                mSearching = true;
                emit searchingChanged();
            }
            CPaneDataLoader::startSearch(loc, showHidden, std::move(cancelled), [this, token, gen, genPtr](std::vector<EntryPtr> collected) mutable {
                CGuiDispatcher::post(token, [this, gen, genPtr, collected = std::move(collected)]() mutable {
                    if (genPtr->load(std::memory_order_seq_cst) != gen)
                        return;
                    const std::size_t prevCount = mAllRows.size();
                    {
                        auto oldRows = std::move(mAllRows);
                        mAllRows     = std::move(collected);
                    }
                    if (!mErrorText.isEmpty()) {
                        mErrorText.clear();
                        emit error_textChanged();
                    }
                    if (mLoading) {
                        mLoading = false;
                        emit loadingChanged();
                    }
                    if (mSearching) {
                        mSearching = false;
                        emit searchingChanged();
                    }
                    rebuildVisibleRows(true);
                    releaseRowsIfLarge(prevCount);
                    emit loaded();
                });
            });
            return;
        }

        if (mSearching) {
            mSearching = false;
            emit searchingChanged();
        }

        CPaneDataLoader::startLoad(loc, std::move(cancelled), [this, token, sortSpec, dateCtx, gen, genPtr, resetModel](SPaneLoadResult loadedResult) mutable {
            if (genPtr->load(std::memory_order_seq_cst) != gen)
                return;
            // Pre-sort on the worker thread so large directories do not block the GUI thread.
            CFileSorter::sortShared(loadedResult.entries, sortSpec, dateCtx);
            if (genPtr->load(std::memory_order_seq_cst) != gen)
                return;
            CGuiDispatcher::post(
                token, [this, gen, genPtr, shared = std::move(loadedResult.entries), errText = std::move(loadedResult.errorText), resetModel, sortSpec, dateCtx]() mutable {
                    if (genPtr->load(std::memory_order_seq_cst) != gen)
                        return;
                    const std::size_t prevCount = mAllRows.size();
                    {
                        auto oldRows = std::move(mAllRows);
                        mAllRows     = std::move(shared);
                        if (oldRows.size() > kResetLimit) {
                            runBulk([rows = std::move(oldRows)]() mutable {
                                rows.clear();
                                rows.shrink_to_fit();
                            });
                        }
                    }
                    if (mErrorText != errText) {
                        mErrorText = errText;
                        emit error_textChanged();
                    }
                    if (mLoading) {
                        mLoading = false;
                        emit loadingChanged();
                    }
                    const bool stillMatchesSort = (mSortSpec == sortSpec);
                    mDateCtx                    = dateCtx;
                    rebuildVisibleRows(resetModel, stillMatchesSort);
                    releaseRowsIfLarge(prevCount);
                    startMetadataExtraction();
                    if (!mSelection.empty())
                        updateSelectionSize();
                    emit loaded();
                });
        });
    }

    void CFilePaneModel::rebuildVisibleRows(bool forceReset, bool preSorted) {
        if (!preSorted)
            mDateCtx = SDateGroupContext::create(0);
        ++mRowCacheEpoch;
        std::vector<EntryPtr> next;
        next.reserve(mAllRows.size());
        const SCompiledFilter compiled = CFileFilter::compile(mFilterLower);
        for (const auto& entry : mAllRows) {
            if (!compiled.matches(*entry, mShowHidden))
                continue;
            if (!mPickerFilter->matches(*entry))
                continue;
            next.push_back(entry);
        }
        if (!preSorted)
            CFileSorter::sortShared(next, mSortSpec, mDateCtx);
        applyVisibleDiff(std::move(next), forceReset);
        updateDirectorySizeSummary();
    }

    void CFilePaneModel::applyVisibleDiff(std::vector<EntryPtr> nextRows, bool forceReset) {
        ++mRowCacheEpoch;
        const auto changes = forceReset ? std::vector<TListChange<EntryPtr>>{} : CListDiff::diffShared(mVisibleRows, nextRows);
        if (forceReset || changes.size() > kResetLimit) {
            beginResetModel();
            mVisibleRows = std::move(nextRows);
            endResetModel();
            emit item_countChanged();
            syncGroupedRowsModel();
            return;
        }

        const std::size_t oldCount           = mVisibleRows.size();
        int               pendingUpdateFirst = -1;
        int               pendingUpdateLast  = -1;
        auto              flushUpdates       = [&]() {
            if (pendingUpdateFirst >= 0) {
                emit dataChanged(index(pendingUpdateFirst, 0), index(pendingUpdateLast, 0));
                pendingUpdateFirst = -1;
                pendingUpdateLast  = -1;
            }
        };

        auto& visibleRows = mVisibleRows;
        for (const auto& change : changes) {
            std::visit(SOverloaded{
                           [&](const SChangeRemove<EntryPtr>& rem) {
                               contract_assert(rem.at + rem.count <= visibleRows.size());
                               flushUpdates();
                               const int first = static_cast<int>(rem.at);
                               const int last  = static_cast<int>(rem.at + rem.count - 1);
                               beginRemoveRows(QModelIndex(), first, last);
                               visibleRows.erase(visibleRows.begin() + static_cast<std::ptrdiff_t>(rem.at), visibleRows.begin() + static_cast<std::ptrdiff_t>(rem.at + rem.count));
                               endRemoveRows();
                           },
                           [&](const SChangeInsert<EntryPtr>& ins) {
                               contract_assert(ins.at <= visibleRows.size());
                               flushUpdates();
                               const int first = static_cast<int>(ins.at);
                               const int last  = static_cast<int>(ins.at + ins.items.size() - 1);
                               beginInsertRows(QModelIndex(), first, last);
                               visibleRows.insert(visibleRows.begin() + static_cast<std::ptrdiff_t>(ins.at), ins.items.begin(), ins.items.end());
                               endInsertRows();
                           },
                           [&](const SChangeUpdate<EntryPtr>& upd) {
                               contract_assert(upd.at < visibleRows.size());
                               visibleRows[upd.at] = upd.item;
                               const int row       = static_cast<int>(upd.at);
                               if (pendingUpdateFirst >= 0 && row == pendingUpdateLast + 1) {
                                   pendingUpdateLast = row;
                               } else {
                                   flushUpdates();
                                   pendingUpdateFirst = row;
                                   pendingUpdateLast  = row;
                               }
                           },
                       },
                       change);
        }
        flushUpdates();
        if (mVisibleRows.size() != oldCount)
            emit item_countChanged();
        syncGroupedRowsModel();
    }

} // namespace loaf
