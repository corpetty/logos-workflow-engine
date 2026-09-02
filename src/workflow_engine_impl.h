#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "logos_module_context.h"

class ModuleInvoker;

/**
 * @brief The Workflow Engine module.
 *
 * Runs a workflow DAG: resolves node inputs, dispatches module-method nodes,
 * evaluates control flow and transforms, and records the run so it can be
 * polled or cancelled.
 *
 * The module methods a workflow names are known only when the workflow
 * arrives, so dispatch cannot go through the generated `modules().<dep>`
 * accessors (declared dependencies, fixed at build time). It goes through
 * ModuleInvoker instead — backed by logos::LpClient at runtime, or by a fake
 * in a test that wants to run a DAG with no host.
 */
class WorkflowEngineImpl : public LogosModuleContext
{
public:
    WorkflowEngineImpl();
    ~WorkflowEngineImpl();

    /// Run a workflow. Returns the execution result JSON.
    std::string executeWorkflow(const std::string& workflowJson);

    /// Run a workflow with trigger data injected into its trigger nodes.
    std::string executeWorkflowWithTrigger(const std::string& workflowJson,
                                           const std::string& triggerData);

    /// Mark a run cancelled. Returns {"status", ...}.
    std::string cancelExecution(const std::string& executionId);

    /// Current status of a run, or {"error": ...} if the id is unknown.
    std::string getExecutionStatus(const std::string& executionId);

logos_events:
    /// A run began.
    void engineExecutionStarted(const std::string& executionId);

    /// A node is about to be dispatched. The canvas lights the node up on this.
    void engineNodeExecuting(const std::string& executionId,
                             const std::string& moduleName,
                             const std::string& methodName);

    /// A run finished, successfully or not.
    void engineExecutionCompleted(const std::string& executionId, bool success);

protected:
    void onContextReady() override;

private:
    struct State;
    std::unique_ptr<State> m_state;

    /// Test seam: install an invoker before the runtime one is built.
    void setInvoker(std::shared_ptr<ModuleInvoker> invoker);

    std::string doExecute(const std::string& workflowJson, const std::string& triggerData);
    std::string generateExecutionId();
};
