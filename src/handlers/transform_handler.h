#ifndef TRANSFORM_HANDLER_H
#define TRANSFORM_HANDLER_H

#include <QVariant>
#include <QString>

class WorkflowGraph;
class ExpressionEvaluator;

/**
 * @brief Handles data transform node execution
 *
 * Implements: ArrayMap, ArrayFilter, ObjectPick, ObjectMerge,
 * CodeExpression, HttpRequest.
 */
class TransformHandler
{
public:
    TransformHandler();

    /**
     * @brief Execute a transform node and return its result
     */
    QVariant handle(const QString& nodeId, WorkflowGraph& graph,
                    ExpressionEvaluator* evaluator);

private:
    QVariant handleArrayMap(const QString& nodeId, WorkflowGraph& graph,
                            ExpressionEvaluator* evaluator);
    QVariant handleArrayFilter(const QString& nodeId, WorkflowGraph& graph,
                               ExpressionEvaluator* evaluator);
    QVariant handleObjectPick(const QString& nodeId, WorkflowGraph& graph);
    QVariant handleObjectMerge(const QString& nodeId, WorkflowGraph& graph);
    QVariant handleCodeExpression(const QString& nodeId, WorkflowGraph& graph,
                                  ExpressionEvaluator* evaluator);
    QVariant handleHttpRequest(const QString& nodeId, WorkflowGraph& graph);
};

#endif // TRANSFORM_HANDLER_H
