#include "batch_rename_model.hpp"

#include "../core/core_helpers.hpp"

#include "qhash.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qregularexpression.h"

#include <cstdint>
#include <vector>

namespace loaf {

    namespace {

        [[nodiscard]] QString parentDirOf(const QString& path) {
            qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
            if (slash < 0)
                return {};
            while (slash > 0 && path.at(slash - 1) == QLatin1Char('/'))
                --slash;
            if (slash == 0)
                return QStringLiteral("/");
            return path.left(slash);
        }

        [[nodiscard]] QString fileNameOf(const QString& path) {
            const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
            return slash >= 0 ? path.mid(slash + 1) : path;
        }

        [[nodiscard]] CBatchRenameModel::SPreviewRow makePreviewRow(const QString& path, const QString& name, bool isDir) {
            CBatchRenameModel::SPreviewRow row;
            row.originalPath    = path;
            row.originalName    = name;
            row.parentDir       = parentDirOf(path);
            row.isDir           = isDir;
            row.newName         = name;
            const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
            if (isDir || dot <= 0) {
                row.baseName = name;
            } else {
                row.baseName = name.left(dot);
                row.extName  = name.mid(dot);
                row.extNoDot = name.mid(dot + 1);
            }
            return row;
        }

        QString toTitleCase(const QString& input) {
            QString out       = input.toLower();
            bool    wordStart = true;
            for (qsizetype i = 0; i < out.size(); ++i) {
                const QChar ch = out[i];
                if (ch.isSpace() || ch == QLatin1Char('_') || ch == QLatin1Char('-')) {
                    wordStart = true;
                } else if (wordStart) {
                    out[i]    = ch.toUpper();
                    wordStart = false;
                }
            }
            return out;
        }

        struct SPatternPart {
            enum class EKind : std::uint8_t {
                Literal,
                Counter,
                Name,
                Ext,
            };

            EKind     kind = EKind::Literal;
            QString   text;
            qsizetype width = 0;
        };

        struct SCompiledPattern {
            std::vector<SPatternPart> parts;
            bool                      appendExt = true;
        };

        [[nodiscard]] SCompiledPattern compilePattern(const QString& pattern) {
            SCompiledPattern compiled;
            compiled.appendExt = !pattern.contains(QLatin1StringView("[ext]"));

            const QStringView view(pattern);
            qsizetype         i = 0;
            while (i < view.size()) {
                if (view[i] == QLatin1Char('#')) {
                    const qsizetype start = i;
                    while (i < view.size() && view[i] == QLatin1Char('#'))
                        ++i;
                    compiled.parts.push_back({SPatternPart::EKind::Counter, {}, i - start});
                } else if (view.sliced(i).startsWith(QLatin1StringView("[name]"))) {
                    compiled.parts.push_back({SPatternPart::EKind::Name, {}, 0});
                    i += 6;
                } else if (view.sliced(i).startsWith(QLatin1StringView("[ext]"))) {
                    compiled.parts.push_back({SPatternPart::EKind::Ext, {}, 0});
                    i += 5;
                } else {
                    const qsizetype start = i;
                    ++i;
                    while (i < view.size() && view[i] != QLatin1Char('#') && !view.sliced(i).startsWith(QLatin1StringView("[name]")) &&
                           !view.sliced(i).startsWith(QLatin1StringView("[ext]"))) {
                        ++i;
                    }
                    compiled.parts.push_back({SPatternPart::EKind::Literal, pattern.mid(start, i - start), 0});
                }
            }
            return compiled;
        }

        [[nodiscard]] QString applyCompiledPattern(const SCompiledPattern& compiled, const CBatchRenameModel::SPreviewRow& row, int number) {
            QString out;
            out.reserve(row.originalName.size() + 16);
            for (const SPatternPart& part : compiled.parts) {
                switch (part.kind) {
                    case SPatternPart::EKind::Literal: out.append(part.text); break;
                    case SPatternPart::EKind::Counter: {
                        const QString num = QString::number(number);
                        if (num.size() < part.width)
                            out.append(QString(part.width - num.size(), QLatin1Char('0')));
                        out.append(num);
                        break;
                    }
                    case SPatternPart::EKind::Name: out.append(row.baseName); break;
                    case SPatternPart::EKind::Ext: out.append(row.extNoDot); break;
                }
            }
            if (compiled.appendExt)
                out.append(row.extName);
            return out;
        }

        [[nodiscard]] bool isFastValidTrimmedName(QStringView name) noexcept {
            // Every UTF-16 code unit encodes to at most 3 UTF-8 bytes, so <= 85 code units is guaranteed <= 255 bytes.
            if (name.isEmpty() || name.size() > 85)
                return false;
            if (name == QLatin1StringView(".") || name == QLatin1StringView(".."))
                return false;
            for (const QChar ch : name) {
                if (ch == QLatin1Char('/') || ch == QLatin1Char('\0'))
                    return false;
            }
            return true;
        }

    } // namespace

    CBatchRenameModel::CBatchRenameModel(QObject* parent) : QAbstractListModel(parent) {}

    int CBatchRenameModel::rowCount(const QModelIndex& parent) const {
        if (parent.isValid())
            return 0;
        return static_cast<int>(mRows.size());
    }

    QVariant CBatchRenameModel::data(const QModelIndex& index, int role) const {
        if (!index.isValid() || index.row() < 0 || static_cast<std::size_t>(index.row()) >= mRows.size())
            return {};
        const SPreviewRow& row = mRows[static_cast<std::size_t>(index.row())];
        switch (role) {
            case OriginalPathRole: return row.originalPath;
            case OriginalNameRole: return row.originalName;
            case NewNameRole: return row.newName;
            case ChangedRole: return row.changed;
            case ConflictRole: return row.conflict;
            case ErrorTextRole: return row.errorText;
            default: return {};
        }
    }

    QHash<int, QByteArray> CBatchRenameModel::roleNames() const {
        static const QHash<int, QByteArray> kRoles = {
            {OriginalPathRole, "originalPath"}, {OriginalNameRole, "originalName"}, {NewNameRole, "newName"},
            {ChangedRole, "changed"},           {ConflictRole, "conflict"},         {ErrorTextRole, "errorText"},
        };
        return kRoles;
    }

    void CBatchRenameModel::setPaths(const QStringList& paths) {
        beginResetModel();
        mRows.clear();
        mRows.reserve(static_cast<std::size_t>(paths.size()));
        for (const QString& p : paths)
            mRows.push_back(makePreviewRow(p, fileNameOf(p), false));
        mChangedCount = 0;
        mHasConflict  = false;
        mRegexError.clear();
        endResetModel();
        Q_EMIT previewUpdated();
    }

    void CBatchRenameModel::setItems(const QVariantList& items) {
        beginResetModel();
        mRows.clear();
        mRows.reserve(static_cast<std::size_t>(items.size()));
        for (const QVariant& v : items) {
            const QVariantMap map  = v.toMap();
            const QString     path = map.value(QStringLiteral("path")).toString();
            QString           name = map.value(QStringLiteral("name")).toString();
            if (name.isEmpty() && !path.isEmpty())
                name = fileNameOf(path);
            const bool isDir = map.value(QStringLiteral("is_dir")).toBool();
            mRows.push_back(makePreviewRow(path, name, isDir));
        }
        mChangedCount = 0;
        mHasConflict  = false;
        mRegexError.clear();
        endResetModel();
        Q_EMIT previewUpdated();
    }

    void CBatchRenameModel::updatePreview(int mode, const QString& findText, const QString& replaceText, bool useRegex, bool matchCase, const QString& pattern, int startNumber,
                                          const QString& caseMode) {
        mRegexError.clear();
        QRegularExpression regex;
        const bool         hasFind     = (mode == 0 && !findText.isEmpty());
        bool               regexUsable = false;
        if (hasFind && useRegex) {
            const auto opts = matchCase ? QRegularExpression::NoPatternOption : QRegularExpression::CaseInsensitiveOption;
            regex           = QRegularExpression(findText, opts);
            if (!regex.isValid())
                mRegexError = regex.errorString();
            else
                regexUsable = true;
        }
        const Qt::CaseSensitivity findCs = matchCase ? Qt::CaseSensitive : Qt::CaseInsensitive;

        SCompiledPattern          compiledPattern;
        if (mode == 1)
            compiledPattern = compilePattern(pattern);

        enum class ECaseOp : std::uint8_t {
            Lower,
            Upper,
            Title,
        };
        ECaseOp caseOp = ECaseOp::Title;
        if (mode != 0 && mode != 1) {
            if (caseMode == QLatin1StringView("lower"))
                caseOp = ECaseOp::Lower;
            else if (caseMode == QLatin1StringView("upper"))
                caseOp = ECaseOp::Upper;
        }

        QHash<QString, int> counts;
        counts.reserve(static_cast<qsizetype>(mRows.size()));
        std::vector<QString> targetKeys;
        targetKeys.reserve(mRows.size());

        for (std::size_t i = 0; i < mRows.size(); ++i) {
            SPreviewRow& row = mRows[i];
            QString      out = row.originalName;

            if (mode == 0) {
                if (hasFind) {
                    QString base = row.baseName;
                    if (useRegex) {
                        if (regexUsable)
                            base.replace(regex, replaceText);
                    } else {
                        base.replace(findText, replaceText, findCs);
                    }
                    out = row.extName.isEmpty() ? std::move(base) : (base + row.extName);
                }
            } else if (mode == 1) {
                out = applyCompiledPattern(compiledPattern, row, startNumber + static_cast<int>(i));
            } else {
                QString base;
                if (caseOp == ECaseOp::Lower)
                    base = row.baseName.toLower();
                else if (caseOp == ECaseOp::Upper)
                    base = row.baseName.toUpper();
                else
                    base = toTitleCase(row.baseName);
                out = row.extName.isEmpty() ? std::move(base) : (base + row.extName);
            }

            row.newName = out.trimmed();
            row.changed = (row.newName != row.originalName);
            row.errorText.clear();
            row.conflict = false;
            if (!isFastValidTrimmedName(row.newName)) {
                if (const auto valid = validateName(row.newName.toStdString()); !valid.has_value()) {
                    row.conflict  = true;
                    row.errorText = valid.error().toQString();
                }
            }

            QString key;
            key.reserve(row.parentDir.size() + 1 + row.newName.size());
            key.append(row.parentDir);
            if (!row.parentDir.isEmpty() && !row.parentDir.endsWith(QLatin1Char('/')))
                key.append(QLatin1Char('/'));
            key.append(row.newName);
            ++counts[key];
            targetKeys.push_back(std::move(key));
        }

        mChangedCount = 0;
        mHasConflict  = !mRegexError.isEmpty();
        for (std::size_t i = 0; i < mRows.size(); ++i) {
            SPreviewRow& row = mRows[i];
            if (counts.value(targetKeys[i]) > 1) {
                row.conflict = true;
                if (row.errorText.isEmpty())
                    row.errorText = QStringLiteral("Duplicate target name");
            }
            if (row.changed)
                ++mChangedCount;
            if (row.conflict)
                mHasConflict = true;
        }

        if (!mRows.empty()) {
            static const QList<int> kPreviewRoles = {NewNameRole, ChangedRole, ConflictRole, ErrorTextRole};
            Q_EMIT dataChanged(index(0, 0), index(static_cast<int>(mRows.size()) - 1, 0), kPreviewRoles);
        }
        Q_EMIT previewUpdated();
    }

    QString CBatchRenameModel::pairsJson() const {
        QJsonArray arr;
        for (const SPreviewRow& row : mRows) {
            if (!row.changed || row.conflict)
                continue;
            QJsonObject obj;
            obj.insert(QStringLiteral("from"), row.originalPath);
            obj.insert(QStringLiteral("to"), row.newName);
            arr.append(obj);
        }
        return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }

} // namespace loaf
