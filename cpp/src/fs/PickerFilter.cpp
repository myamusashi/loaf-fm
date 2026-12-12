#include "PickerFilter.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qstringlist.h"

#include <string_view>

namespace loaf {

    void CPickerFilter::setRules(const QString& filterJson, bool directoriesOnly) {
        mDirectoriesOnly = directoriesOnly;
        mFilter.reset();
        mMimeMatcher.reset();
        if (!filterJson.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(filterJson.toUtf8());
            if (doc.isObject()) {
                QJsonObject obj = doc.object();
                if (!obj.contains(QStringLiteral("name")))
                    obj.insert(QStringLiteral("name"), QStringLiteral("filter"));
                if (auto parsed = portal::SFilter::fromJson(obj); parsed.has_value()) {
                    mFilter = std::move(*parsed);
                } else if (obj.value(QStringLiteral("patterns")).isArray()) {
                    portal::SFilter fallback;
                    fallback.name = obj.value(QStringLiteral("name")).toString().toStdString();
                    for (const QJsonValue& v : obj.value(QStringLiteral("patterns")).toArray()) {
                        if (v.isString()) {
                            fallback.patterns.push_back(portal::SFilterPattern::create(portal::EFilterKind::Glob, v.toString().toStdString()));
                        } else if (v.isArray()) {
                            const QJsonArray pair = v.toArray();
                            if (pair.size() == 2 && pair.at(0).isString() && pair.at(1).isString()) {
                                const QString kindStr = pair.at(0).toString();
                                if (kindStr == QLatin1StringView("glob"))
                                    fallback.patterns.push_back(portal::SFilterPattern::create(portal::EFilterKind::Glob, pair.at(1).toString().toStdString()));
                                else if (kindStr == QLatin1StringView("mime"))
                                    fallback.patterns.push_back(portal::SFilterPattern::create(portal::EFilterKind::MimeType, pair.at(1).toString().toStdString()));
                            }
                        }
                    }
                    if (!fallback.patterns.empty())
                        mFilter = std::move(fallback);
                }
            }
        }
        if (mFilter.has_value()) {
            QStringList mimes;
            for (const portal::SFilterPattern& pat : mFilter->patterns) {
                if (pat.kind == portal::EFilterKind::MimeType)
                    mimes.append(QString::fromStdString(pat.pattern));
            }
            if (!mimes.isEmpty())
                mMimeMatcher.emplace(mimes);
        }
    }

    bool CPickerFilter::matches(const SFileEntry& entry) const {
        if (mDirectoriesOnly && !entry.isDir)
            return false;
        if (mFilter.has_value() && !mFilter->patterns.empty() && !entry.isDir) {
            return mFilter->matches(entry.name, [&](std::string_view fname, const portal::SFilter&) {
                if (!mMimeMatcher.has_value())
                    return false;
                const QString name = QString::fromUtf8(fname.data(), static_cast<qsizetype>(fname.size()));
                return mMimeMatcher->matches(name);
            });
        }
        return true;
    }

} // namespace loaf
