#include "DiskUsageController.hpp"

#include "../fs/diskusage/DiskUsageScanner.hpp"
#include "Util.hpp"

#include "qjsondocument.h"
#include "qjsonobject.h"

#include <limits>
#include <utility>

namespace loaf {

    CDiskUsageController::CDiskUsageController(QObject* parent) : QObject(parent), mGeneration(std::make_shared<std::atomic<std::uint64_t>>(0)), mDispatcher(this) {}

    CDiskUsageController::~CDiskUsageController() {
        mGeneration->fetch_add(1, std::memory_order_seq_cst);
        mPendingRoot.reset();
        mTree.reset();
    }

    int CDiskUsageController::scanIdFromGeneration(std::uint64_t generation) noexcept {
        constexpr auto kMaxInt = static_cast<std::uint64_t>(std::numeric_limits<int>::max());
        return static_cast<int>((generation % kMaxInt) + 1ULL);
    }

    bool CDiskUsageController::isSupported(const QString& path) const {
        return CDiskUsageScanner::isSupportedTarget(std::filesystem::path(path.toStdString()));
    }

    int CDiskUsageController::startScan(const QString& path) {
        const std::uint64_t rawGen = mGeneration->fetch_add(1, std::memory_order_seq_cst) + 1ULL;
        mTree.reset();
        mPendingRoot = std::filesystem::path(path.toStdString());
        runPending();
        return scanIdFromGeneration(rawGen);
    }

    void CDiskUsageController::cancel() {
        mGeneration->fetch_add(1, std::memory_order_seq_cst);
        mPendingRoot.reset();
        mTree.reset();
    }

    QString CDiskUsageController::focusNode(int scanId, int nodeId) const {
        if (scanId <= 0 || nodeId < 0 || !mTree.has_value())
            return QStringLiteral(R"({"valid":false})");
        const std::uint64_t curGen = mGeneration->load(std::memory_order_seq_cst);
        if (scanIdFromGeneration(curGen) != scanId)
            return QStringLiteral(R"({"valid":false})");
        const QJsonObject obj = mTree->focusJson(static_cast<std::uint64_t>(scanId), static_cast<std::size_t>(nodeId));
        return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    }

    void CDiskUsageController::runPending() {
        if (mRunning || !mPendingRoot.has_value())
            return;

        const std::filesystem::path root = std::move(*mPendingRoot);
        mPendingRoot.reset();
        mRunning = true;

        const std::uint64_t rawGen = mGeneration->load(std::memory_order_seq_cst);
        const int           scanId = scanIdFromGeneration(rawGen);
        const auto          genRef = mGeneration;
        const auto          token  = mDispatcher.token();

        runBulk([this, root, rawGen, scanId, genRef, token]() {
            auto isCancelled = [&]() -> bool { return genRef->load(std::memory_order_relaxed) != rawGen || !CGuiDispatcher::isAlive(token); };

            auto onProgress = [&](std::uint64_t items, std::uint64_t alloc, std::uint64_t logical, const std::filesystem::path& current) {
                if (isCancelled())
                    return;
                QJsonObject obj;
                obj.insert(QStringLiteral("scan_id"), scanId);
                obj.insert(QStringLiteral("items"), static_cast<qint64>(items));
                obj.insert(QStringLiteral("allocated_bytes"), static_cast<qint64>(alloc));
                obj.insert(QStringLiteral("allocated_str"), QString::fromStdString(formatSize(alloc)));
                obj.insert(QStringLiteral("logical_bytes"), static_cast<qint64>(logical));
                obj.insert(QStringLiteral("logical_str"), QString::fromStdString(formatSize(logical)));
                obj.insert(QStringLiteral("current_path"), QString::fromStdString(current.string()));
                const QString payload = QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
                CGuiDispatcher::post(token, [this, genRef, rawGen, scanId, payload]() {
                    if (genRef->load(std::memory_order_seq_cst) == rawGen)
                        Q_EMIT progress(scanId, payload);
                });
            };

            auto result = CDiskUsageScanner::scanTree(root, isCancelled, onProgress);
            if (result.has_value() && genRef->load(std::memory_order_seq_cst) != rawGen)
                result.reset();

            QString focusPayload;
            if (result.has_value()) {
                const QJsonObject obj = result->focusJson(static_cast<std::uint64_t>(scanId), 0);
                focusPayload          = QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
            }

            CGuiDispatcher::post(token, [this, genRef, rawGen, scanId, tree = std::move(result), focusPayload]() mutable {
                mRunning = false;
                if (genRef->load(std::memory_order_seq_cst) == rawGen && tree.has_value()) {
                    mTree = std::move(*tree);
                    Q_EMIT ready(scanId, focusPayload);
                }
                runPending();
            });
        });
    }

} // namespace loaf
