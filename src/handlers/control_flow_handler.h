#ifndef CONTROL_FLOW_HANDLER_H
#define CONTROL_FLOW_HANDLER_H

#include <QJsonObject>
#include <QSet>
#include <QMap>
#include <QString>
#include <functional>

class WorkflowGraph;
class ExpressionEvaluator;

/**
 * @brief Callback type for re-executing a single node by ID
 *
 * Used by Retry to re-execute upstream nodes and by ForEach to
 * re-execute downstream subgraphs per iteration. Returns the
 * node's execution result, or an invalid QVariant on failure.
 */
using ReExecuteNodeFn = std::function<QVariant(const QString& nodeId)>;

/**
 * @brief Handles control flow node execution
 *
 * Implements: If/Else, Switch, ForEach, Merge, Try/Catch, Retry, Fallback.
 * Each handler evaluates inputs, determines which output ports to activate,
 * and sets output values on the graph.
 */
class ControlFlowHandler
{
public:
    ControlFlowHandler(WorkflowGraph& graph,
                       QSet<QString>& activeOutputs,
                       QMap<QString, QJsonObject>& errors);

    /**
     * @brief Set the callback used by Retry to re-execute an upstream node
     */
    void setReExecuteCallback(ReExecuteNodeFn fn) { m_reExecute = std::move(fn); }

    void handle(const QString& nodeId, ExpressionEvaluator* evaluator);

private:
    void handleIfElse(const QString& nodeId);
    void handleSwitch(const QString& nodeId);
    void handleForEach(const QString& nodeId);
    void handleMerge(const QString& nodeId);
    void handleTryCatch(const QString& nodeId);
    void handleRetry(const QString& nodeId);
    void handleFallback(const QString& nodeId);

    void activateOutput(const QString& nodeId, const QString& portId);

    WorkflowGraph& m_graph;
    QSet<QString>& m_activeOutputs;
    QMap<QString, QJsonObject>& m_errors;
    ReExecuteNodeFn m_reExecute;
};

#endif // CONTROL_FLOW_HANDLER_H
