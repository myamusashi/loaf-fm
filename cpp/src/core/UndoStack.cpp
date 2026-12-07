#include "UndoStack.hpp"

#include "../fs/file/FileOperationRunner.hpp"
#include "CoreHelpers.hpp"
#include "Util.hpp"

#include <algorithm>
#include <variant>

namespace loaf {

    void CUndoStack::push(SUndoEntry entry) {
        mRedo.clear();
        mUndo.push_back(std::move(entry));
        if (mUndo.size() > kMaxEntries)
            mUndo.erase(mUndo.begin());
    }

    void CUndoStack::clear() {
        mUndo.clear();
        mRedo.clear();
    }

    std::string CUndoStack::undoLabel() const {
        return mUndo.empty() ? std::string{} : mUndo.back().label;
    }

    std::string CUndoStack::redoLabel() const {
        return mRedo.empty() ? std::string{} : mRedo.back().label;
    }

    std::optional<SUndoEntry> CUndoStack::popUndo() {
        if (mUndo.empty())
            return std::nullopt;
        SUndoEntry entry = std::move(mUndo.back());
        mUndo.pop_back();
        return entry;
    }

    std::optional<SUndoEntry> CUndoStack::popRedo() {
        if (mRedo.empty())
            return std::nullopt;
        SUndoEntry entry = std::move(mRedo.back());
        mRedo.pop_back();
        return entry;
    }

    void CUndoStack::commitUndo(SUndoOutcome outcome) {
        if (outcome.completed.has_value())
            mRedo.push_back(std::move(*outcome.completed));
        if (outcome.remaining.has_value())
            mUndo.push_back(std::move(*outcome.remaining));
    }

    void CUndoStack::commitRedo(SUndoOutcome outcome) {
        if (outcome.completed.has_value())
            mUndo.push_back(std::move(*outcome.completed));
        if (outcome.remaining.has_value())
            mRedo.push_back(std::move(*outcome.remaining));
    }

    SUndoOutcome CUndoStack::executeUndo(SUndoEntry entry) {
        SUndoOutcome outcome;
        outcome.label = entry.label;
        CSilentMonitor silent;

        std::visit(SOverloaded{
                       [&](const SUndoRename& ren) {
                           std::vector<std::pair<std::filesystem::path, std::filesystem::path>> reversed;
                           reversed.reserve(ren.pairs.size());
                           for (const auto& [from, to] : ren.pairs)
                               reversed.emplace_back(to, from);
                           if (auto r = batchRenamePairs(reversed); !r.has_value()) {
                               outcome.remaining = std::move(entry);
                               outcome.error     = r.error();
                               return;
                           }
                           outcome.completed = std::move(entry);
                       },
                       [&](const SUndoCreate& crt) {
                           std::vector<STrashedItem> trashed;
                           for (std::size_t i = 0; i < crt.paths.size(); ++i) {
                               auto t = CTrashService::trash(crt.paths[i]);
                               if (!t.has_value()) {
                                   if (!trashed.empty())
                                       outcome.completed = SUndoEntry{entry.label, SUndoTrash{std::move(trashed)}};
                                   std::vector<std::filesystem::path> rest(crt.paths.begin() + static_cast<std::ptrdiff_t>(i), crt.paths.end());
                                   outcome.remaining = SUndoEntry{entry.label, SUndoCreate{std::move(rest)}};
                                   outcome.error     = t.error();
                                   return;
                               }
                               trashed.push_back(std::move(*t));
                           }
                           outcome.completed = SUndoEntry{entry.label, SUndoTrash{std::move(trashed)}};
                       },
                       [&](const SUndoMove& mv) {
                           std::vector<std::pair<std::filesystem::path, std::filesystem::path>> donePairs;
                           for (std::size_t idx = mv.pairs.size(); idx > 0; --idx) {
                               const auto& [from, to] = mv.pairs[idx - 1];
                               if (auto r = CFileOperationRunner::movePath(to, from, silent); !r.has_value()) {
                                   if (!donePairs.empty()) {
                                       std::ranges::reverse(donePairs);
                                       outcome.completed = SUndoEntry{entry.label, SUndoMove{std::move(donePairs)}};
                                   }
                                   std::vector<std::pair<std::filesystem::path, std::filesystem::path>> rest(mv.pairs.begin(), mv.pairs.begin() + static_cast<std::ptrdiff_t>(idx));
                                   outcome.remaining = SUndoEntry{entry.label, SUndoMove{std::move(rest)}};
                                   outcome.error     = r.error();
                                   return;
                               }
                               donePairs.emplace_back(from, to);
                           }
                           outcome.completed = std::move(entry);
                       },
                       [&](const SUndoCopy& cp) {
                           std::vector<STrashedItem> trashed;
                           for (std::size_t i = 0; i < cp.pairs.size(); ++i) {
                               auto t = CTrashService::trash(cp.pairs[i].second);
                               if (!t.has_value()) {
                                   if (!trashed.empty())
                                       outcome.completed = SUndoEntry{entry.label, SUndoTrash{std::move(trashed)}};
                                   std::vector<std::pair<std::filesystem::path, std::filesystem::path>> rest(cp.pairs.begin() + static_cast<std::ptrdiff_t>(i), cp.pairs.end());
                                   outcome.remaining = SUndoEntry{entry.label, SUndoCopy{std::move(rest)}};
                                   outcome.error     = t.error();
                                   return;
                               }
                               trashed.push_back(std::move(*t));
                           }
                           outcome.completed = SUndoEntry{entry.label, SUndoTrash{std::move(trashed)}};
                       },
                       [&](const SUndoTrash& tr) {
                           std::vector<std::filesystem::path> restored;
                           for (std::size_t i = 0; i < tr.items.size(); ++i) {
                               auto r = CTrashService::restore(tr.items[i]);
                               if (!r.has_value()) {
                                   if (!restored.empty())
                                       outcome.completed = SUndoEntry{entry.label, SUndoCreate{std::move(restored)}};
                                   std::vector<STrashedItem> rest(tr.items.begin() + static_cast<std::ptrdiff_t>(i), tr.items.end());
                                   outcome.remaining = SUndoEntry{entry.label, SUndoTrash{std::move(rest)}};
                                   outcome.error     = r.error();
                                   return;
                               }
                               restored.push_back(std::move(*r));
                           }
                           outcome.completed = SUndoEntry{entry.label, SUndoCreate{std::move(restored)}};
                       },
                   },
                   entry.action);
        return outcome;
    }

    SUndoOutcome CUndoStack::executeRedo(SUndoEntry entry) {
        SUndoOutcome outcome;
        outcome.label = entry.label;
        CSilentMonitor silent;

        std::visit(SOverloaded{
                       [&](const SUndoRename& ren) {
                           if (auto r = batchRenamePairs(ren.pairs); !r.has_value()) {
                               outcome.remaining = std::move(entry);
                               outcome.error     = r.error();
                               return;
                           }
                           outcome.completed = std::move(entry);
                       },
                       [&](const SUndoCreate& crt) {
                           std::vector<STrashedItem> trashed;
                           for (std::size_t i = 0; i < crt.paths.size(); ++i) {
                               auto t = CTrashService::trash(crt.paths[i]);
                               if (!t.has_value()) {
                                   if (!trashed.empty())
                                       outcome.completed = SUndoEntry{entry.label, SUndoTrash{std::move(trashed)}};
                                   std::vector<std::filesystem::path> rest(crt.paths.begin() + static_cast<std::ptrdiff_t>(i), crt.paths.end());
                                   outcome.remaining = SUndoEntry{entry.label, SUndoCreate{std::move(rest)}};
                                   outcome.error     = t.error();
                                   return;
                               }
                               trashed.push_back(std::move(*t));
                           }
                           outcome.completed = SUndoEntry{entry.label, SUndoTrash{std::move(trashed)}};
                       },
                       [&](const SUndoMove& mv) {
                           std::vector<std::pair<std::filesystem::path, std::filesystem::path>> donePairs;
                           for (std::size_t i = 0; i < mv.pairs.size(); ++i) {
                               const auto& [from, to] = mv.pairs[i];
                               if (auto r = CFileOperationRunner::movePath(from, to, silent); !r.has_value()) {
                                   if (!donePairs.empty())
                                       outcome.completed = SUndoEntry{entry.label, SUndoMove{std::move(donePairs)}};
                                   std::vector<std::pair<std::filesystem::path, std::filesystem::path>> rest(mv.pairs.begin() + static_cast<std::ptrdiff_t>(i), mv.pairs.end());
                                   outcome.remaining = SUndoEntry{entry.label, SUndoMove{std::move(rest)}};
                                   outcome.error     = r.error();
                                   return;
                               }
                               donePairs.emplace_back(from, to);
                           }
                           outcome.completed = std::move(entry);
                       },
                       [&](const SUndoCopy& cp) {
                           std::vector<std::pair<std::filesystem::path, std::filesystem::path>> donePairs;
                           for (std::size_t i = 0; i < cp.pairs.size(); ++i) {
                               const auto& [src, dst] = cp.pairs[i];
                               if (auto r = CFileOperationRunner::copyTree(src, dst, silent); !r.has_value()) {
                                   if (!donePairs.empty())
                                       outcome.completed = SUndoEntry{entry.label, SUndoCopy{std::move(donePairs)}};
                                   std::vector<std::pair<std::filesystem::path, std::filesystem::path>> rest(cp.pairs.begin() + static_cast<std::ptrdiff_t>(i), cp.pairs.end());
                                   outcome.remaining = SUndoEntry{entry.label, SUndoCopy{std::move(rest)}};
                                   outcome.error     = r.error();
                                   return;
                               }
                               donePairs.emplace_back(src, dst);
                           }
                           outcome.completed = std::move(entry);
                       },
                       [&](const SUndoTrash& tr) {
                           std::vector<std::filesystem::path> restored;
                           for (std::size_t i = 0; i < tr.items.size(); ++i) {
                               auto r = CTrashService::restore(tr.items[i]);
                               if (!r.has_value()) {
                                   if (!restored.empty())
                                       outcome.completed = SUndoEntry{entry.label, SUndoCreate{std::move(restored)}};
                                   std::vector<STrashedItem> rest(tr.items.begin() + static_cast<std::ptrdiff_t>(i), tr.items.end());
                                   outcome.remaining = SUndoEntry{entry.label, SUndoTrash{std::move(rest)}};
                                   outcome.error     = r.error();
                                   return;
                               }
                               restored.push_back(std::move(*r));
                           }
                           outcome.completed = SUndoEntry{entry.label, SUndoCreate{std::move(restored)}};
                       },
                   },
                   entry.action);
        return outcome;
    }

    TResult<std::string> CUndoStack::undo() {
        auto entry = popUndo();
        if (!entry.has_value())
            return std::unexpected(SError::invalidArgument("nothing to undo"));
        auto              outcome = executeUndo(std::move(*entry));
        const auto        err     = outcome.error;
        const std::string label   = outcome.label;
        commitUndo(std::move(outcome));
        if (err.has_value())
            return std::unexpected(*err);
        return label;
    }

    TResult<std::string> CUndoStack::redo() {
        auto entry = popRedo();
        if (!entry.has_value())
            return std::unexpected(SError::invalidArgument("nothing to redo"));
        auto              outcome = executeRedo(std::move(*entry));
        const auto        err     = outcome.error;
        const std::string label   = outcome.label;
        commitRedo(std::move(outcome));
        if (err.has_value())
            return std::unexpected(*err);
        return label;
    }

} // namespace loaf
