#include "picker_controller.hpp"

#include "qfileinfo.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"

namespace loaf {

    CPickerController::CPickerController(QObject* parent) : QObject(parent) {}

    void CPickerController::setRequest(const QVariantMap& request) {
        if (mRequest == request)
            return;
        mRequest = request;
        emit requestChanged();
    }

    bool CPickerController::isSave() const {
        return mRequest.value(QStringLiteral("kind")).toString() == QLatin1StringView("save");
    }

    bool CPickerController::isSaveFiles() const {
        return mRequest.value(QStringLiteral("kind")).toString() == QLatin1StringView("save-files");
    }

    bool CPickerController::directoryMode() const {
        return mRequest.value(QStringLiteral("directory")).toBool();
    }

    bool CPickerController::multiple() const {
        return mRequest.value(QStringLiteral("multiple")).toBool();
    }

    bool CPickerController::modal() const {
        const QVariant value = mRequest.value(QStringLiteral("modal"));
        return !value.isValid() || value.toBool();
    }

    QVariantList CPickerController::filters() const {
        return mRequest.value(QStringLiteral("filters")).toList();
    }

    bool CPickerController::appHasCatchAll() const {
        return mRequest.value(QStringLiteral("app_has_catch_all")).toBool();
    }

    bool CPickerController::useFooterFileType() const {
        return (isSave() || isSaveFiles()) && !filters().isEmpty();
    }

    QVariantList CPickerController::filterOptions() const {
        const QVariantList list = filters();
        QVariantList       options;
        options.reserve(list.size() + 1);
        if (!appHasCatchAll()) {
            options.append(QVariantMap{
                {QStringLiteral("value"), QStringLiteral("-1")},
                {QStringLiteral("label"), tr("All files")},
            });
        }
        for (qsizetype i = 0; i < list.size(); ++i) {
            const QVariantMap filter = list.at(i).toMap();
            QString           label  = filter.value(QStringLiteral("name")).toString();
            if (label.isEmpty()) {
                QStringList parts;
                for (const QVariant& ext : filter.value(QStringLiteral("extensions")).toList()) {
                    const QString s = ext.toString();
                    if (!s.isEmpty())
                        parts.append(QLatin1Char('*') + s);
                }
                if (parts.isEmpty()) {
                    for (const QVariant& pat : filter.value(QStringLiteral("patterns")).toList()) {
                        const QVariantList pair = pat.toList();
                        if (pair.size() >= 2 && !pair.at(1).toString().isEmpty())
                            parts.append(pair.at(1).toString());
                    }
                }
                label = parts.isEmpty() ? tr("Filtered files") : parts.join(QStringLiteral(", "));
            }
            options.append(QVariantMap{
                {QStringLiteral("value"), QString::number(i)},
                {QStringLiteral("label"), label},
            });
        }
        return options;
    }

    QString CPickerController::stripMnemonic(const QString& label) {
        QString out;
        out.reserve(label.size());
        for (qsizetype i = 0; i < label.size(); ++i) {
            if (label.at(i) == QLatin1Char('_')) {
                if (i + 1 < label.size() && label.at(i + 1) == QLatin1Char('_')) {
                    out.append(QLatin1Char('_'));
                    ++i;
                }
                continue;
            }
            out.append(label.at(i));
        }
        return out;
    }

    QString CPickerController::acceptLabel() const {
        const QString explicitLabel = mRequest.value(QStringLiteral("accept_label")).toString();
        if (!explicitLabel.isEmpty())
            return stripMnemonic(explicitLabel);
        if (isSave())
            return tr("Save");
        if (directoryMode() || isSaveFiles())
            return tr("Select Folder");
        return tr("Open");
    }

    QString CPickerController::windowTitle() const {
        const QString explicitTitle = mRequest.value(QStringLiteral("title")).toString();
        if (!explicitTitle.isEmpty())
            return explicitTitle;
        return isSave() ? tr("Save File") : tr("Open File");
    }

    void CPickerController::setActiveFilter(int index) {
        if (mActiveFilter == index)
            return;
        mActiveFilter = index;
        emit activeFilterChanged();
    }

    void CPickerController::initializeFromRequest() {
        QVariantMap        initialChoiceValues;
        const QVariantList choices = mRequest.value(QStringLiteral("choices")).toList();
        for (const QVariant& item : choices) {
            const QVariantMap  choice = item.toMap();
            const QString      id     = choice.value(QStringLiteral("id")).toString();
            const QVariantList values = choice.value(QStringLiteral("values")).toList();
            const QString      sel    = choice.value(QStringLiteral("selected")).toString();
            if (values.isEmpty())
                initialChoiceValues.insert(id, sel == QLatin1StringView("true"));
            else if (!sel.isEmpty())
                initialChoiceValues.insert(id, sel);
            else
                initialChoiceValues.insert(id, values.first().toMap().value(QStringLiteral("id")).toString());
        }
        mChoiceValues = initialChoiceValues;
        emit               choiceValuesChanged();

        const QVariantList filterList     = filters();
        int                selectedFilter = -1;

        const QVariantMap  currentFilter = mRequest.value(QStringLiteral("current_filter")).toMap();
        if (!currentFilter.isEmpty()) {
            const QString      currentName     = currentFilter.value(QStringLiteral("name")).toString();
            const QVariantList currentPatterns = currentFilter.value(QStringLiteral("patterns")).toList();
            for (qsizetype i = 0; i < filterList.size(); ++i) {
                const QVariantMap candidate = filterList.at(i).toMap();
                if (candidate.value(QStringLiteral("name")).toString() == currentName && candidate.value(QStringLiteral("patterns")).toList() == currentPatterns) {
                    selectedFilter = static_cast<int>(i);
                    break;
                }
            }
            if (selectedFilter == -1 && !currentName.isEmpty()) {
                for (qsizetype i = 0; i < filterList.size(); ++i) {
                    if (filterList.at(i).toMap().value(QStringLiteral("name")).toString() == currentName) {
                        selectedFilter = static_cast<int>(i);
                        break;
                    }
                }
            }
        }

        if (selectedFilter == -1 && isSave() && !filterList.isEmpty()) {
            const QString initialName = mRequest.value(QStringLiteral("current_name")).toString().toLower();
            if (!initialName.isEmpty()) {
                for (qsizetype i = 0; i < filterList.size() && selectedFilter == -1; ++i) {
                    const QVariantList extensions = filterList.at(i).toMap().value(QStringLiteral("extensions")).toList();
                    for (const QVariant& extVar : extensions) {
                        const QString ext = extVar.toString();
                        if (!ext.isEmpty() && initialName.endsWith(ext)) {
                            selectedFilter = static_cast<int>(i);
                            break;
                        }
                    }
                }
            }
        }

        if (selectedFilter == -1 && appHasCatchAll() && !filterList.isEmpty())
            selectedFilter = 0;

        setActiveFilter(selectedFilter);
    }

    void CPickerController::setChoiceValue(const QString& choiceId, const QVariant& value) {
        if (mChoiceValues.value(choiceId) == value)
            return;
        mChoiceValues.insert(choiceId, value);
        emit choiceValuesChanged();
    }

    QVariantMap CPickerController::filterAt(int index) const {
        const QVariantList list = filters();
        if (index < 0 || index >= list.size())
            return {};
        return list.at(index).toMap();
    }

    QString CPickerController::activeFilterRuleJson() const {
        const QVariantMap filter = filterAt(mActiveFilter);
        if (filter.isEmpty() || filter.value(QStringLiteral("patterns")).toList().isEmpty())
            return {};
        return QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(filter)).toJson(QJsonDocument::Compact));
    }

    QString CPickerController::updateSaveExtension(const QString& currentName, int previousIndex, int nextIndex) const {
        const QVariantMap  next     = filterAt(nextIndex);
        const QVariantList nextExts = next.value(QStringLiteral("extensions")).toList();
        if (nextExts.isEmpty())
            return currentName;

        const QString name = currentName.trimmed();
        if (name.isEmpty())
            return currentName;

        const QString lower = name.toLower();
        for (const QVariant& extVar : nextExts) {
            const QString ext = extVar.toString();
            if (!ext.isEmpty() && lower.endsWith(ext))
                return currentName;
        }

        QString            stem     = name;
        bool               stripped = false;
        const QVariantMap  prev     = filterAt(previousIndex);
        const QVariantList prevExts = prev.value(QStringLiteral("extensions")).toList();
        QString            longestMatch;
        for (const QVariant& extVar : prevExts) {
            const QString ext = extVar.toString();
            if (!ext.isEmpty() && lower.endsWith(ext) && ext.size() > longestMatch.size() && name.size() > ext.size())
                longestMatch = ext;
        }
        if (!longestMatch.isEmpty()) {
            stem     = name.left(name.size() - longestMatch.size());
            stripped = true;
        }
        if (!stripped) {
            const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
            if (dot > 0 && dot < name.size() - 1)
                stem = name.left(dot);
        }
        return stem + nextExts.first().toString();
    }

    QString CPickerController::resolveStartFolder(const QString& documentsDir) const {
        const QString start = mRequest.value(QStringLiteral("start_folder")).toString();
        if (!start.isEmpty())
            return start;
        if ((isSave() || isSaveFiles()) && !documentsDir.isEmpty() && QFileInfo::exists(documentsDir))
            return documentsDir;
        return {};
    }

    QString CPickerController::buildResponseJson(int code, const QStringList& uris) const {
        QJsonObject results;
        if (code == 0) {
            QJsonArray uriArray;
            for (const QString& uri : uris)
                uriArray.append(uri);
            results.insert(QStringLiteral("uris"), uriArray);

            QJsonArray         choicesArray;
            const QVariantList choices = mRequest.value(QStringLiteral("choices")).toList();
            for (const QVariant& item : choices) {
                const QString  id    = item.toMap().value(QStringLiteral("id")).toString();
                const QVariant value = mChoiceValues.value(id);
                QString        strValue;
                if (value.metaType().id() == QMetaType::Bool)
                    strValue = value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
                else
                    strValue = value.toString();
                choicesArray.append(QJsonArray{id, strValue});
            }
            if (!choicesArray.isEmpty())
                results.insert(QStringLiteral("choices"), choicesArray);

            const QVariantMap currentFilter = filterAt(mActiveFilter);
            if (!currentFilter.isEmpty())
                results.insert(QStringLiteral("current_filter"), QJsonObject::fromVariantMap(currentFilter));
        }
        return QString::fromUtf8(QJsonDocument(results).toJson(QJsonDocument::Compact));
    }

    QVariantMap CPickerController::evaluateAccept(const QString& locationKind, const QString& currentPath, const QString& saveName, const QStringList& selectedPaths) const {
        if (isSave()) {
            const QString name = saveName.trimmed();
            if (name.isEmpty() || name == QLatin1StringView(".") || name == QLatin1StringView("..") || name.contains(QLatin1Char('/')))
                return QVariantMap{{QStringLiteral("action"), QStringLiteral("focus_name")}};
            if (locationKind != QLatin1StringView("dir"))
                return QVariantMap{{QStringLiteral("action"), QStringLiteral("noop")}};
            const QString target = currentPath + QLatin1Char('/') + name;
            if (QFileInfo::exists(target)) {
                if (QFileInfo(target).isDir()) {
                    return QVariantMap{
                        {QStringLiteral("action"), QStringLiteral("navigate")},
                        {QStringLiteral("path"), target},
                        {QStringLiteral("clearName"), true},
                    };
                }
                return QVariantMap{
                    {QStringLiteral("action"), QStringLiteral("overwrite")},
                    {QStringLiteral("targets"), QStringList{target}},
                    {QStringLiteral("existingCount"), 1},
                };
            }
            return QVariantMap{
                {QStringLiteral("action"), QStringLiteral("respond")},
                {QStringLiteral("uris"), QStringList{target}},
            };
        }

        if (isSaveFiles()) {
            if (locationKind != QLatin1StringView("dir"))
                return QVariantMap{{QStringLiteral("action"), QStringLiteral("noop")}};
            QStringList        uris;
            const QVariantList files = mRequest.value(QStringLiteral("files")).toList();
            uris.reserve(files.size());
            int existingCount = 0;
            for (const QVariant& fileVar : files) {
                const QString target = currentPath + QLatin1Char('/') + fileVar.toString();
                uris.append(target);
                if (QFileInfo::exists(target))
                    ++existingCount;
            }
            if (existingCount > 0) {
                return QVariantMap{
                    {QStringLiteral("action"), QStringLiteral("overwrite")},
                    {QStringLiteral("targets"), uris},
                    {QStringLiteral("existingCount"), existingCount},
                };
            }
            return QVariantMap{
                {QStringLiteral("action"), QStringLiteral("respond")},
                {QStringLiteral("uris"), uris},
            };
        }

        QStringList selected;
        selected.reserve(selectedPaths.size());
        for (const QString& path : selectedPaths) {
            if (path.startsWith(QLatin1Char('/')))
                selected.append(path);
        }

        if (directoryMode()) {
            if (!selected.isEmpty()) {
                return QVariantMap{
                    {QStringLiteral("action"), QStringLiteral("respond")},
                    {QStringLiteral("uris"), multiple() ? selected : QStringList{selected.first()}},
                };
            }
            if (locationKind == QLatin1StringView("dir")) {
                return QVariantMap{
                    {QStringLiteral("action"), QStringLiteral("respond")},
                    {QStringLiteral("uris"), QStringList{currentPath}},
                };
            }
            return QVariantMap{{QStringLiteral("action"), QStringLiteral("noop")}};
        }

        if (selected.isEmpty())
            return QVariantMap{{QStringLiteral("action"), QStringLiteral("noop")}};

        QStringList filePaths;
        QStringList folderPaths;
        for (const QString& path : selected) {
            if (QFileInfo(path).isDir())
                folderPaths.append(path);
            else
                filePaths.append(path);
        }
        if (filePaths.isEmpty()) {
            if (folderPaths.size() == 1) {
                return QVariantMap{
                    {QStringLiteral("action"), QStringLiteral("navigate")},
                    {QStringLiteral("path"), folderPaths.first()},
                    {QStringLiteral("clearName"), false},
                };
            }
            return QVariantMap{{QStringLiteral("action"), QStringLiteral("noop")}};
        }
        return QVariantMap{
            {QStringLiteral("action"), QStringLiteral("respond")},
            {QStringLiteral("uris"), multiple() ? filePaths : QStringList{filePaths.first()}},
        };
    }

} // namespace loaf
