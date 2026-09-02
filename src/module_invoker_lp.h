#pragma once

#include <memory>
#include <string>

#include "module_invoker.h"

/**
 * ModuleInvoker over the logos-protocol lp_* C ABI (logos::LpClient).
 *
 * The engine calls modules it only learns about when a workflow is handed to
 * it, so it cannot use the generated `modules().<dep>` accessors — those
 * cover declared dependencies and are fixed at build time. LpClient takes the
 * target name as a STRING and carries the capability/token flow, which is the
 * supported runtime-dispatch path and is Qt-free, as a universal module's own
 * translation units must be.
 *
 * Clients are cached per target: a workflow that hits the same module in ten
 * nodes should not stand up ten connections.
 */
class ModuleInvokerLp : public ModuleInvoker {
public:
    /// @param origin this module's own name; the capability layer gates on it.
    explicit ModuleInvokerLp(std::string origin);
    ~ModuleInvokerLp() override;

    InvokeResult invoke(const std::string& moduleName,
                        const std::string& methodName,
                        const std::vector<InvokeArg>& args) override;

private:
    struct Cache;
    std::string            m_origin;
    std::unique_ptr<Cache> m_cache;
};
