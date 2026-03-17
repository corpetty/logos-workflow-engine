#ifndef WORKFLOW_ENGINE_INTERFACE_H
#define WORKFLOW_ENGINE_INTERFACE_H

#include <QObject>
#include <QString>
#include "interface.h"

/**
 * @brief Interface for the Workflow Engine module
 *
 * Executes workflow graphs by topologically sorting nodes and dispatching
 * module method calls through LogosAPI. Handles control flow (if/else,
 * switch, foreach, merge, try/catch, retry, fallback), data transforms
 * (map, filter, pick, merge, expression, HTTP), and trigger passthrough.
 */
class WorkflowEngineInterface : public PluginInterface
{
public:
    virtual ~WorkflowEngineInterface() = default;

    /**
     * @brief Execute a workflow graph
     * @param workflowJson Serialized workflow graph (JSON string)
     * @return JSON string with execution result: {success, executionId, steps, errors, nodeResults}
     */
    Q_INVOKABLE virtual QString executeWorkflow(const QString& workflowJson) = 0;

    /**
     * @brief Execute a workflow with trigger data injected
     * @param workflowJson Serialized workflow graph
     * @param triggerData JSON data to inject into trigger node outputs
     * @return JSON execution result
     */
    Q_INVOKABLE virtual QString executeWorkflowWithTrigger(const QString& workflowJson,
                                                           const QString& triggerData) = 0;

    /**
     * @brief Cancel a running execution
     * @param executionId The execution to cancel
     * @return Status message
     */
    Q_INVOKABLE virtual QString cancelExecution(const QString& executionId) = 0;

    /**
     * @brief Get status of a running or completed execution
     * @param executionId The execution to query
     * @return JSON status object
     */
    Q_INVOKABLE virtual QString getExecutionStatus(const QString& executionId) = 0;

signals:
    void eventResponse(const QString& eventName, const QVariantList& data);
};

#define WorkflowEngineInterface_iid "org.logos.WorkflowEngineInterface"
Q_DECLARE_INTERFACE(WorkflowEngineInterface, WorkflowEngineInterface_iid)

#endif // WORKFLOW_ENGINE_INTERFACE_H
