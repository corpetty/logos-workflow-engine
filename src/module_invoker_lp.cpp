#include "module_invoker_lp.h"

#include "logos_call_error.h"
#include "logos_lp_client.h"

#include <nlohmann/json.hpp>

#include <map>
#include <memory>

using nlohmann::json;

struct ModuleInvokerLp::Cache {
    // One client per target module, kept for the life of the engine.
    std::map<std::string, std::unique_ptr<logos::LpClient>> clients;
};

ModuleInvokerLp::ModuleInvokerLp(std::string origin)
    : m_origin(std::move(origin))
    , m_cache(std::make_unique<Cache>())
{}

ModuleInvokerLp::~ModuleInvokerLp() = default;

InvokeResult ModuleInvokerLp::invoke(const std::string& moduleName,
                                     const std::string& methodName,
                                     const std::vector<InvokeArg>& args)
{
    InvokeResult out;
    out.jsonValue = "null";

    if (moduleName.empty() || methodName.empty()) {
        out.errorMessage = "invoke needs both a module and a method";
        return out;
    }

    auto it = m_cache->clients.find(moduleName);
    if (it == m_cache->clients.end()) {
        it = m_cache->clients.emplace(
            moduleName,
            std::make_unique<logos::LpClient>(moduleName, m_origin)).first;
    }

    // lp takes positional arguments. The engine binds node inputs by NAME, so
    // the caller is responsible for handing them over in the target method's
    // declared order — which is the order the registry published them in.
    json argArray = json::array();
    for (const InvokeArg& arg : args) {
        auto parsed = json::parse(arg.jsonValue, nullptr, /*allow_exceptions=*/false);
        // A value that doesn't parse is passed through as a plain string
        // rather than dropped: workflow authors type bare text into string
        // ports all the time, and losing the argument silently would be worse
        // than sending it as-is.
        argArray.push_back(parsed.is_discarded() ? json(arg.jsonValue) : parsed);
    }

    logos::CallError err;
    const json result = it->second->invoke(methodName, argArray, &err);

    if (!err.code.empty()) {
        out.success      = false;
        out.errorMessage = err.message.empty() ? err.code : err.message;
        return out;
    }

    out.success   = true;
    out.jsonValue = result.dump();
    return out;
}
