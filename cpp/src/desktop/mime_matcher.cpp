#include "mime_matcher.hpp"

#include "qmimetype.h"

namespace loaf {

    CMimeFilterMatcher::CMimeFilterMatcher(const QStringList& mimeTypes) {
        mAcceptedNames.reserve(mimeTypes.size());
        for (const QString& name : mimeTypes) {
            const QMimeType mt = mMimeDb.mimeTypeForName(name.trimmed());
            if (mt.isValid())
                mAcceptedNames.append(mt.name());
        }
    }

    bool CMimeFilterMatcher::matches(const QString& fileName) const {
        if (mAcceptedNames.isEmpty())
            return false;
        const QMimeType detected = mMimeDb.mimeTypeForFile(fileName, QMimeDatabase::MatchExtension);
        if (!detected.isValid())
            return false;
        for (const QString& targetName : mAcceptedNames) {
            if (detected.inherits(targetName))
                return true;
        }
        return false;
    }

} // namespace loaf
