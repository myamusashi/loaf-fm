#pragma once

#include "../../core/Error.hpp"
#include "Service.hpp"

#include "qstring.h"
#include "qstringlist.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace loaf {

    class COperationTracker;

    struct SAdbTransferOutcome {
        bool                     ok        = false;
        bool                     cancelled = false;
        std::vector<std::string> created;
        std::size_t              skipped = 0;
        std::string              error;
    };

    // Async ADB file operations (transfer push/pull/remote-cp/mv, delete, mkdir, create file, rename).
    class CAdbFileOps {
      public:
        static void startTransfer(std::vector<std::string> sources, std::string destDir, std::string mode, std::string resolution, std::shared_ptr<std::atomic<bool>> cancelFlag,
                                  std::function<void(double, QString)> onProgress, std::move_only_function<void(SAdbTransferOutcome)> onFinished);
        static void startDelete(std::vector<std::string> paths, std::shared_ptr<std::atomic<bool>> cancelFlag, std::move_only_function<void(TResult<void>)> onFinished);
        static void startCreateFolder(SAdbLocation parentLoc, std::string name, std::move_only_function<void(TResult<std::string>)> onFinished);
        static void startCreateFile(SAdbLocation parentLoc, std::string name, std::move_only_function<void(TResult<std::string>)> onFinished);
        static void startRename(SAdbLocation fromLoc, std::string newName, std::move_only_function<void(TResult<std::string>)> onFinished);
    };

} // namespace loaf
