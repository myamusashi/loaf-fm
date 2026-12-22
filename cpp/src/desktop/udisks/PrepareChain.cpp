#include "PrepareChain.hpp"

#include "../../core/Message.hpp"
#include "Client.hpp"

#include <cstddef>
#include <memory>

namespace loaf::udisks {

    namespace {

        struct SChainState {
            SPrepareChainSpec spec;
            std::size_t       unmountIdx     = 0;
            std::size_t       lockIdx        = 0;
            bool              notifiedChange = false;
        };

        void finishChain(const std::shared_ptr<SChainState>& state, TResult<void> result) {
            if (state && state->spec.onFinished)
                state->spec.onFinished(std::move(result));
        }

        void advanceChain(std::shared_ptr<SChainState> state) {
            if (!state)
                return;
            if (state->spec.isCancelled && state->spec.isCancelled()) {
                finishChain(state, std::unexpected(SError{EErrorCode::Cancelled, SMessage::key(EMessageKey::NotifyCancelled).toJsonString()}));
                return;
            }
            if (state->unmountIdx < state->spec.unmountDevices.size()) {
                if (!state->notifiedChange) {
                    state->notifiedChange = true;
                    if (state->spec.onStartingUnmount)
                        state->spec.onStartingUnmount();
                }
                std::string dev = state->spec.unmountDevices[state->unmountIdx++];
                CUdisksClient::startUnmount(std::move(dev), [state = std::move(state)](TResult<void> res) mutable {
                    if (!res.has_value()) {
                        finishChain(state, std::unexpected(std::move(res.error())));
                        return;
                    }
                    advanceChain(std::move(state));
                });
                return;
            }
            if (state->lockIdx < state->spec.lockDevices.size()) {
                if (!state->notifiedChange) {
                    state->notifiedChange = true;
                    if (state->spec.onStartingUnmount)
                        state->spec.onStartingUnmount();
                }
                std::string dev = state->spec.lockDevices[state->lockIdx++];
                CUdisksClient::startLock(std::move(dev), [state = std::move(state)](TResult<void> res) mutable {
                    if (!res.has_value()) {
                        finishChain(state, std::unexpected(std::move(res.error())));
                        return;
                    }
                    advanceChain(std::move(state));
                });
                return;
            }
            finishChain(state, {});
        }

    } // namespace

    void startUnmountAndLockChain(SPrepareChainSpec spec) {
        auto state  = std::make_shared<SChainState>();
        state->spec = std::move(spec);
        advanceChain(std::move(state));
    }

} // namespace loaf::udisks
