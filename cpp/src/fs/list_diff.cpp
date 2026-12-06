#include "list_diff.hpp"

#include "../core/util.hpp"

#include <string_view>
#include <unordered_set>
#include <utility>
#include <variant>

namespace loaf {

    namespace {

        const SFileEntry& asEntry(const SFileEntry& e) {
            return e;
        }

        const SFileEntry& asEntry(const EntryPtr& p) {
            return *p;
        }

        template <typename T>
        std::vector<TListChange<T>> diffImpl(std::span<const T> oldList, std::span<const T> newList) {
            std::unordered_set<std::string_view> newKeys;
            newKeys.reserve(newList.size());
            for (const auto& item : newList)
                newKeys.insert(asEntry(item).path);

            std::unordered_set<std::string_view> pendingOld;
            pendingOld.reserve(oldList.size());
            for (const auto& item : oldList)
                pendingOld.insert(asEntry(item).path);

            std::vector<TListChange<T>> changes;
            std::size_t                 i = 0;
            std::size_t                 j = 0;
            std::size_t                 k = 0;

            auto                        pushRemove = [&](std::size_t at) {
                if (!changes.empty()) {
                    if (auto* rem = std::get_if<SChangeRemove<T>>(&changes.back()); rem && rem->at == at) {
                        rem->count += 1;
                        return;
                    }
                }
                changes.emplace_back(SChangeRemove<T>{at, 1});
            };

            while (i < oldList.size() || j < newList.size()) {
                if (i < oldList.size() && j < newList.size() && asEntry(oldList[i]).path == asEntry(newList[j]).path) {
                    if (!(asEntry(oldList[i]) == asEntry(newList[j])))
                        changes.emplace_back(SChangeUpdate<T>{k, newList[j]});
                    pendingOld.erase(asEntry(oldList[i]).path);
                    ++i;
                    ++j;
                    ++k;
                } else if (i < oldList.size() && (j >= newList.size() || !newKeys.contains(asEntry(oldList[i]).path) || pendingOld.contains(asEntry(newList[j]).path))) {
                    pendingOld.erase(asEntry(oldList[i]).path);
                    pushRemove(k);
                    ++i;
                } else {
                    const std::size_t at   = k;
                    T                 item = newList[j];
                    if (!changes.empty()) {
                        if (auto* ins = std::get_if<SChangeInsert<T>>(&changes.back()); ins && ins->at + ins->items.size() == at) {
                            ins->items.push_back(std::move(item));
                            ++j;
                            ++k;
                            continue;
                        }
                    }
                    std::vector<T> batch;
                    batch.push_back(std::move(item));
                    changes.emplace_back(SChangeInsert<T>{at, std::move(batch)});
                    ++j;
                    ++k;
                }
            }
            return changes;
        }

        template <typename T>
        void applyImpl(std::vector<T>& list, std::span<const TListChange<T>> changes) {
            for (const auto& change : changes) {
                std::visit(SOverloaded{
                               [&](const SChangeRemove<T>& rem) {
                                   contract_assert(rem.at + rem.count <= list.size());
                                   list.erase(list.begin() + static_cast<std::ptrdiff_t>(rem.at), list.begin() + static_cast<std::ptrdiff_t>(rem.at + rem.count));
                               },
                               [&](const SChangeInsert<T>& ins) {
                                   contract_assert(ins.at <= list.size());
                                   list.insert(list.begin() + static_cast<std::ptrdiff_t>(ins.at), ins.items.begin(), ins.items.end());
                               },
                               [&](const SChangeUpdate<T>& upd) {
                                   contract_assert(upd.at < list.size());
                                   list[upd.at] = upd.item;
                               },
                           },
                           change);
            }
        }

    } // namespace

    std::vector<TListChange<SFileEntry>> CListDiff::diff(std::span<const SFileEntry> oldList, std::span<const SFileEntry> newList) {
        return diffImpl(oldList, newList);
    }

    void CListDiff::apply(std::vector<SFileEntry>& list, std::span<const TListChange<SFileEntry>> changes) {
        applyImpl(list, changes);
    }

    std::vector<TListChange<EntryPtr>> CListDiff::diffShared(std::span<const EntryPtr> oldList, std::span<const EntryPtr> newList) {
        return diffImpl(oldList, newList);
    }

    void CListDiff::applyShared(std::vector<EntryPtr>& list, std::span<const TListChange<EntryPtr>> changes) {
        applyImpl(list, changes);
    }

} // namespace loaf
