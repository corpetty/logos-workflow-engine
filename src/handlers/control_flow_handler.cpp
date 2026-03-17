#include "control_flow_handler.h"
#include "../workflow_graph.h"
#include "../expression_evaluator.h"

#include <QDebug>
#include <QJsonArray>
#include <QVariantList>
#include <QThread>

ControlFlowHandler::ControlFlowHandler(WorkflowGraph& graph,
                                       QSet<QString>& activeOutputs,
                                       QMap<QString, QJsonObject>& errors)
    : m_graph(graph)
    , m_activeOutputs(activeOutputs)
    , m_errors(errors)
{
}

void ControlFlowHandler::handle(const QString& nodeId, ExpressionEvaluator* evaluator)
{
    const auto& node = m_graph.node(nodeId);
    QString subtype = node.subtype;

    if (subtype == "if_else")       handleIfElse(nodeId);
    else if (subtype == "switch")   handleSwitch(nodeId);
    else if (subtype == "foreach")  handleForEach(nodeId);
    else if (subtype == "merge")    handleMerge(nodeId);
    else if (subtype == "try_catch") handleTryCatch(nodeId);
    else if (subtype == "retry")    handleRetry(nodeId);
    else if (subtype == "fallback") handleFallback(nodeId);
    else {
        qWarning() << "[control_flow] Unknown subtype:" << subtype;
    }
}

void ControlFlowHandler::handleIfElse(const QString& nodeId)
{
    auto& node = m_graph.nodeRef(nodeId);
    QVariant condition = m_graph.getInputValue(nodeId, "condition");
    QVariant value = m_graph.getInputValue(nodeId, "value");

    bool cond = condition.toBool();

    if (cond) {
        m_graph.setOutputValue(nodeId, "true", value);
        activateOutput(nodeId, "true");
    } else {
        m_graph.setOutputValue(nodeId, "false", value);
        activateOutput(nodeId, "false");
    }

    node.executionStatus = "success";
    qDebug() << "[control_flow] IfElse: condition =" << cond;
}

void ControlFlowHandler::handleSwitch(const QString& nodeId)
{
    auto& node = m_graph.nodeRef(nodeId);
    QVariant value = m_graph.getInputValue(nodeId, "value");
    QString key = m_graph.getInputValue(nodeId, "key").toString();
    QString casesStr = node.properties["cases"].toString();

    QStringList cases = casesStr.split(",", Qt::SkipEmptyParts);
    for (auto& c : cases) c = c.trimmed();

    bool matched = false;
    for (int i = 0; i < cases.size(); ++i) {
        if (cases[i] == key) {
            QString portId = QString("case_%1").arg(i + 1);
            m_graph.setOutputValue(nodeId, portId, value);
            activateOutput(nodeId, portId);
            matched = true;
            break;
        }
    }

    if (!matched) {
        m_graph.setOutputValue(nodeId, "default", value);
        activateOutput(nodeId, "default");
    }

    node.executionStatus = "success";
}

void ControlFlowHandler::handleForEach(const QString& nodeId)
{
    auto& node = m_graph.nodeRef(nodeId);
    QVariant arrayVal = m_graph.getInputValue(nodeId, "array");
    QVariantList items = arrayVal.toList();

    // ForEach iterates over the input array. For each item it:
    //   1. Sets the "item" output to the current element
    //   2. Activates the "item" output so downstream nodes can run
    //   3. If a re-execute callback is available, re-executes the
    //      downstream subgraph for each iteration, collecting results
    //   4. After all iterations, sets the "done" output with collected results
    //
    // The downstream subgraph is identified as all nodes reachable from
    // this ForEach's "item" output port. We find them by following outgoing
    // edges from this node.

    QVariantList collectedResults;

    // Find downstream nodes connected to the "item" output
    QStringList downstreamNodeIds;
    for (const auto& edge : m_graph.outgoingEdges(nodeId)) {
        if (edge.sourcePort == "item") {
            downstreamNodeIds.append(edge.targetNode);
        }
    }

    for (int i = 0; i < items.size(); ++i) {
        const auto& item = items[i];

        // Set this iteration's item on the output
        m_graph.setOutputValue(nodeId, "item", item);
        activateOutput(nodeId, "item");

        qDebug() << "[control_flow] ForEach: iteration" << i << "of" << items.size();

        if (m_reExecute && !downstreamNodeIds.isEmpty()) {
            // Re-execute each downstream node for this iteration.
            // The downstream node will read the updated "item" output.
            QVariant lastResult;
            for (const auto& downId : downstreamNodeIds) {
                lastResult = m_reExecute(downId);
            }
            collectedResults.append(lastResult);
        } else {
            // No re-execute callback — just pass the items through as results
            collectedResults.append(item);
        }
    }

    m_graph.setOutputValue(nodeId, "done", QVariant(collectedResults));
    activateOutput(nodeId, "done");
    node.executionStatus = "success";

    qDebug() << "[control_flow] ForEach: completed" << items.size()
             << "iterations," << collectedResults.size() << "results collected";
}

void ControlFlowHandler::handleMerge(const QString& nodeId)
{
    auto& node = m_graph.nodeRef(nodeId);
    QVariantList merged;

    // Collect all non-null inputs
    for (int i = 1; i <= 4; ++i) {
        QString portId = QString("input_%1").arg(i);
        QVariant val = m_graph.getInputValue(nodeId, portId);
        if (val.isValid()) {
            merged.append(val);
        }
    }

    QVariant result = (merged.size() == 1) ? merged[0] : QVariant(merged);
    m_graph.setOutputValue(nodeId, "merged", result);
    activateOutput(nodeId, "merged");
    node.executionStatus = "success";
}

void ControlFlowHandler::handleTryCatch(const QString& nodeId)
{
    auto& node = m_graph.nodeRef(nodeId);

    // Check if any upstream node has errored
    bool upstreamErrored = false;
    QJsonObject errorDetail;

    for (const auto& edge : m_graph.incomingEdges(nodeId)) {
        if (m_errors.contains(edge.sourceNode)) {
            upstreamErrored = true;
            errorDetail = m_errors[edge.sourceNode];
            break;
        }
    }

    if (upstreamErrored) {
        m_graph.setOutputValue(nodeId, "error", errorDetail.toVariantMap());
        activateOutput(nodeId, "error");
    } else {
        QVariant input = m_graph.getInputValue(nodeId, "input");
        m_graph.setOutputValue(nodeId, "success", input);
        activateOutput(nodeId, "success");
    }

    node.executionStatus = "success";
}

void ControlFlowHandler::handleRetry(const QString& nodeId)
{
    auto& node = m_graph.nodeRef(nodeId);
    int maxRetries = node.properties["maxRetries"].toInt(3);
    int delayMs = node.properties["delayMs"].toInt(1000);

    // Find the upstream node that errored
    QString erroredUpstreamId;
    for (const auto& edge : m_graph.incomingEdges(nodeId)) {
        if (m_errors.contains(edge.sourceNode)) {
            erroredUpstreamId = edge.sourceNode;
            break;
        }
    }

    if (erroredUpstreamId.isEmpty()) {
        // No upstream error — pass through input directly
        QVariant input = m_graph.getInputValue(nodeId, "input");
        m_graph.setOutputValue(nodeId, "result", input);
        activateOutput(nodeId, "result");
        node.executionStatus = "success";
        return;
    }

    // Attempt to re-execute the errored upstream node up to maxRetries times
    bool succeeded = false;
    QVariant lastResult;

    if (m_reExecute) {
        for (int attempt = 1; attempt <= maxRetries; ++attempt) {
            qDebug() << "[control_flow] Retry: attempt" << attempt << "of"
                     << maxRetries << "for node" << erroredUpstreamId;

            // Clear the previous error so the re-execution starts clean
            m_errors.remove(erroredUpstreamId);

            // Apply backoff delay between retries (skip delay on first attempt)
            if (attempt > 1 && delayMs > 0) {
                QThread::msleep(static_cast<unsigned long>(delayMs));
            }

            lastResult = m_reExecute(erroredUpstreamId);

            // Check if the re-execution succeeded (no new error recorded)
            if (!m_errors.contains(erroredUpstreamId)) {
                succeeded = true;
                qDebug() << "[control_flow] Retry: succeeded on attempt" << attempt;
                break;
            }

            qDebug() << "[control_flow] Retry: attempt" << attempt << "failed";
        }
    } else {
        qWarning() << "[control_flow] Retry: no re-execute callback available";
    }

    if (succeeded) {
        m_graph.setOutputValue(nodeId, "result", lastResult);
        activateOutput(nodeId, "result");
    } else {
        QJsonObject failDetail;
        failDetail["reason"] = QString("Upstream node %1 failed after %2 retries")
                                   .arg(erroredUpstreamId)
                                   .arg(maxRetries);
        failDetail["upstreamNodeId"] = erroredUpstreamId;
        failDetail["maxRetries"] = maxRetries;

        // Preserve the original error detail if available
        if (m_errors.contains(erroredUpstreamId)) {
            failDetail["originalError"] = m_errors[erroredUpstreamId];
        }

        m_graph.setOutputValue(nodeId, "failed", failDetail.toVariantMap());
        activateOutput(nodeId, "failed");
    }

    node.executionStatus = "success";
}

void ControlFlowHandler::handleFallback(const QString& nodeId)
{
    auto& node = m_graph.nodeRef(nodeId);

    // Check if primary input's upstream errored
    bool primaryErrored = false;
    for (const auto& edge : m_graph.incomingEdges(nodeId)) {
        if (edge.targetPort == "primary" && m_errors.contains(edge.sourceNode)) {
            primaryErrored = true;
            break;
        }
    }

    if (primaryErrored) {
        QVariant fallback = m_graph.getInputValue(nodeId, "fallback");
        m_graph.setOutputValue(nodeId, "result", fallback);
    } else {
        QVariant primary = m_graph.getInputValue(nodeId, "primary");
        m_graph.setOutputValue(nodeId, "result", primary);
    }

    activateOutput(nodeId, "result");
    node.executionStatus = "success";
}

void ControlFlowHandler::activateOutput(const QString& nodeId, const QString& portId)
{
    m_activeOutputs.insert(nodeId + ":" + portId);
}
