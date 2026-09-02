#pragma once

#include <string>
#include <vector>

/**
 * Pure-C++ seam for "call a method on a module chosen at runtime" — the one
 * thing a workflow engine fundamentally does. ModuleInvokerLp is the real
 * implementation; a test can substitute a fake and run whole DAGs with no
 * host present.
 */

struct InvokeArg {
    std::string name;
    std::string jsonValue;   ///< the argument, JSON-encoded
};

struct InvokeResult {
    bool        success = false;
    std::string jsonValue;      ///< the return value, JSON-encoded ("null" on failure)
    std::string errorMessage;
};

class ModuleInvoker {
public:
    virtual ~ModuleInvoker() = default;

    virtual InvokeResult invoke(const std::string& moduleName,
                                const std::string& methodName,
                                const std::vector<InvokeArg>& args) = 0;
};
