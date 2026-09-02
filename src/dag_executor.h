#ifndef DAG_EXECUTOR_H
#define DAG_EXECUTOR_H

#include <QObject>
#include <QJsonObject>
#include <QVariant>
#include <QSet>
#include <QMap>
#include <functional>

class WorkflowGraph;
class ControlFlowHandler;
class TransformHandler;
class ExpressionEvaluator;

/**
 * @brief Executes a workflow graph in topological order
 *
 * Port of the JavaScript dag-executor.js to C++. Performs:
 * 1. Topological sort via Kahn's algorithm
 * 2. Node-by-node execution with active output tracking
 * 3. Control flow dispatch (if/else, switch, foreach, merge, try/catch, retry, fallback)
 * 4. Transform dispatch (map, filter, pick, merge, expression, HTTP)
 * 5. Module method dispatch via callback to LogosAPI
 * 6. Error tracking and error-catch node semantics
 */
class DAGExecutor
{
public:
    /**
     * @brief Callback for executing a module method
     * @param module Module name
     * @param method Method name
     * @param args Arguments in the target method's DECLARED order
     * @return Method result
     *
     * Ordered, not keyed: the wire is positional, and a QVariantMap sorts by
     * key — which silently passed arguments alphabetically rather than in the
     * order the method declares them.
     */
    using ExecuteCallback = std::function<QVariant(const QString& module,
                                                   const QString& method,
                                                   const QVariantList& args)>;

    DAGExecutor(WorkflowGraph& graph, ExecuteCallback executeCallback);
    ~DAGExecutor();

    /**
     * @brief Run the workflow to completion
     * @return JSON object: {success, steps, skipped, errors, nodeResults}
     */
    QJsonObject run();

    /**
     * @brief Re-execute a single node by ID
     *
     * Used by Retry (to re-attempt a failed upstream node) and ForEach
     * (to re-run downstream nodes per iteration). Resets the node's
     * execution state, resolves inputs, dispatches, and returns the result.
     *
     * @return The node's execution result, or invalid QVariant on failure
     */
    QVariant reExecuteNode(const QString& nodeId);

private:
    bool isNodeActive(const QString& nodeId) const;
    bool hasUpstreamError(const QString& nodeId) const;

    void executeModuleNode(const QString& nodeId);
    void executeUtilityNode(const QString& nodeId);
    void executeTriggerNode(const QString& nodeId);

    void activateAllOutputs(const QString& nodeId);
    void activateOutput(const QString& nodeId, const QString& portId);

    /**
     * @brief Resolve all input values for a node from connected outputs
     * @return Map of portId -> value
     */
    QVariantList resolveOrderedInputs(const QString& nodeId);
    QVariantMap resolveInputs(const QString& nodeId);

    WorkflowGraph& m_graph;
    ExecuteCallback m_executeCallback;

    ControlFlowHandler* m_controlFlowHandler;
    TransformHandler* m_transformHandler;
    ExpressionEvaluator* m_expressionEvaluator;

    // Execution state
    QSet<QString> m_activeOutputs;        // "nodeId:portId" set
    QMap<QString, QJsonObject> m_errors;  // nodeId -> error detail
    QMap<QString, QVariant> m_nodeResults; // nodeId -> execution result
    int m_stepCount = 0;
    int m_skipCount = 0;
};

#endif // DAG_EXECUTOR_H
