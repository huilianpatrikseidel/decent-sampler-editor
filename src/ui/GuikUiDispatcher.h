#pragma once

#include <guik/core/application.hpp>

#include "common/UiDispatcher.h"
#include "ui/AppUiLibExport.h"

namespace ds {

/// Production dispatcher forwarding background-thread callbacks onto guik::ApplicationContext::post().
class APPUILIB_EXPORT GuikUiDispatcher final : public IUiDispatcher {
public:
    explicit GuikUiDispatcher(guik::ApplicationContext& ctx) : m_ctx(ctx) {}

    void post(std::function<void()> fn) override {
        m_ctx.post(std::move(fn));
    }

private:
    guik::ApplicationContext& m_ctx;
};

} // namespace ds
