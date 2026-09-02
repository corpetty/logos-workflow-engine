#include "dag_executor.h"
#include "workflow_graph.h"
#include "handlers/control_flow_handler.h"
#include "handlers/transform_handler.h"
#include "expression_evaluator.h"

#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>

DAGExecutor::DAGExecutor(WorkflowGraph& graph, ExecuteCallback executeCallback)
    : m_graph(graph)
    , m_executeCallback(std::move(executeCallback))
    , m_controlFlowHandler(new ControlFlowHandler(graph, m_activeOutputs, m_errors))
    , m_transformHandler(new TransformHandler())
    , m_expressionEvaluator(new ExpressionEvaluator())
{
    // Wire up the re-execute callback so control flow handlers
    // (Retry, ForEach) can re-run individual nodes
    m_controlFlowHandler->setReExecuteCallback(
        [this](const QString& nodeId) -> QVariant {
            return reExecuteNode(nodeId);
        });
}

DAGExecutor::~DAGExecutor()
{
    delete m_controlFlowHandler;
    delete m_transformHandler;
    delete m_expressionEvaluator;
}

QJsonObject DAGExecutor::run()
{
    QStringList order = m_graph.topologicalSort();

    qDebug() << "[dag_executor] Running" << order.size() << "nodes in topological order";

    QJsonArray errors;

    for (const auto& nodeId : order) {
        auto& node = m_graph.nodeRef(nodeId);

        // Check if node should execute
        bool active = isNodeActive(nodeId);
        bool isErrorCatcher = node.isErrorCatch;
        bool upstreamError = hasUpstreamError(nodeId);

        qDebug() << "[dag_executor] Node" << nodeId << "type:" << node.type
                 << "subtype:" << node.subtype << "active:" << active;
        if (!active && !(isErrorCatcher && upstreamError)) {
            qDebug() << "[dag_executor] SKIPPING node" << nodeId;
            m_skipCount++;
            node.executionStatus = "skipped";
            continue;
        }

        m_stepCount++;
        node.executionStatus = "running";

        try {
            if (node.type == "module_method") {
                executeModuleNode(nodeId);
            } else if (node.type == "utility") {
                executeUtilityNode(nodeId);
            } else if (node.type == "control_flow") {
                m_controlFlowHandler->handle(nodeId, m_expressionEvaluator);
            } else if (node.type == "transform") {
                QVariant result = m_transformHandler->handle(
                    nodeId, m_graph, m_expressionEvaluator);
                m_graph.setOutputValue(nodeId, "result", result);
                m_nodeResults[nodeId] = result;
                activateAllOutputs(nodeId);
                node.executionStatus = "success";
            } else if (node.type == "trigger") {
                executeTriggerNode(nodeId);
            } else {
                qWarning() << "[dag_executor] Unknown node type:" << node.type
                           << "for node" << nodeId;
                node.executionStatus = "error";
            }

        } catch (const std::exception& e) {
            qWarning() << "[dag_executor] Node" << nodeId << "threw:" << e.what();
            node.executionStatus = "error";

            QJsonObject errDetail;
            errDetail["nodeId"] = nodeId;
            errDetail["nodeTypeId"] = node.nodeTypeId;
            errDetail["error"] = QString::fromStdString(e.what());
            m_errors[nodeId] = errDetail;
            errors.append(errDetail);
        }
    }

    // Build result
    QJsonObject result;
    result["success"] = errors.isEmpty();
    result["steps"] = m_stepCount;
    result["skipped"] = m_skipCount;
    result["errors"] = errors;

    // Collect node results — always serialize as string for IPC reliability
    QJsonObject nodeResults;
    for (auto it = m_nodeResults.begin(); it != m_nodeResults.end(); ++it) {
        QVariant v = it.value();
        if (!v.isValid() || v.isNull()) {
            nodeResults[it.key()] = QJsonValue::Null;
        } else {
            // Force to string representation to avoid QVariant→QJsonValue conversion issues
            nodeResults[it.key()] = v.toString();
        }
    }
    result["nodeResults"] = nodeResults;

    return result;
}

bool DAGExecutor::isNodeActive(const QString& nodeId) const
{
    auto incoming = m_graph.incomingEdges(nodeId);
    if (incoming.isEmpty()) return true;  // Root nodes are always active

    // A node is active if ALL incoming connections come from active outputs
    for (const auto& edge : incoming) {
        QString outputKey = edge.sourceNode + ":" + edge.sourcePort;
        if (!m_activeOutputs.contains(outputKey)) {
            return false;
        }
    }
    return true;
}

bool DAGExecutor::hasUpstreamError(const QString& nodeId) const
{
    for (const auto& edge : m_graph.incomingEdges(nodeId)) {
        if (m_errors.contains(edge.sourceNode)) {
            return true;
        }
    }
    return false;
}

void DAGExecutor::executeModuleNode(const QString& nodeId)
{
    auto& node = m_graph.nodeRef(nodeId);
    QVariantList args = resolveOrderedInputs(nodeId);

    qDebug() << "[dag_executor] Executing module node:" << node.module << "." << node.method;

    QVariant result = m_executeCallback(node.module, node.method, args);

    // Store result on all output ports
    for (const auto& port : node.outputPorts) {
        m_graph.setOutputValue(nodeId, port.id, result);
    }
    m_nodeResults[nodeId] = result;
    node.executionResult = result;
    node.executionStatus = "success";
    activateAllOutputs(nodeId);
}

void DAGExecutor::executeUtilityNode(const QString& nodeId)
{
    auto& node = m_graph.nodeRef(nodeId);
    QVariant result;

    if (node.subtype == "string_constant" || node.subtype == "String" ||
        node.subtype == "number_constant" || node.subtype == "Number" ||
        node.subtype == "boolean_constant" || node.subtype == "Boolean") {
        QJsonValue jsonVal = node.properties["value"];
        if (jsonVal.isString())
            result = jsonVal.toString();
        else if (jsonVal.isDouble())
            result = jsonVal.toDouble();
        else if (jsonVal.isBool())
            result = jsonVal.toBool();
        else
            result = jsonVal.toVariant();
    } else if (node.subtype == "json_parse" || node.subtype == "JSON Parse") {
        QString input = m_graph.getInputValue(nodeId, "input").toString();
        QJsonDocument doc = QJsonDocument::fromJson(input.toUtf8());
        result = doc.toVariant();
    } else if (node.subtype == "json_stringify" || node.subtype == "JSON Stringify") {
        QVariant input = m_graph.getInputValue(nodeId, "input");
        QJsonDocument doc = QJsonDocument::fromVariant(input);
        result = QString::fromUtf8(doc.toJson(QJsonDocument::Compact));
    } else if (node.subtype == "display" || node.subtype == "Display") {
        result = m_graph.getInputValue(nodeId, "value");
    } else if (node.subtype == "template" || node.subtype == "Template") {
        QString tmpl = node.properties["template"].toString();
        QVariant data = m_graph.getInputValue(nodeId, "data");
        QVariantMap dataMap = data.toMap();
        for (auto it = dataMap.begin(); it != dataMap.end(); ++it) {
            tmpl.replace("{" + it.key() + "}", it.value().toString());
        }
        result = tmpl;
    } else {
        qWarning() << "[dag_executor] Unknown utility subtype:" << node.subtype;
    }

    qDebug() << "[dag_executor] Utility node" << nodeId << "subtype:" << node.subtype
             << "result valid:" << result.isValid() << "result:" << result
             << "outputPorts:" << node.outputPorts.size();

    for (const auto& port : node.outputPorts) {
        m_graph.setOutputValue(nodeId, port.id, result);
    }
    m_nodeResults[nodeId] = result;
    node.executionResult = result;
    node.executionStatus = "success";
    activateAllOutputs(nodeId);
}

void DAGExecutor::executeTriggerNode(const QString& nodeId)
{
    // Trigger nodes are passthrough — data already injected by
    // WorkflowGraph::injectTriggerData() or set as properties
    auto& node = m_graph.nodeRef(nodeId);
    node.executionStatus = "success";
    activateAllOutputs(nodeId);
}

void DAGExecutor::activateAllOutputs(const QString& nodeId)
{
    const auto& node = m_graph.node(nodeId);
    for (const auto& port : node.outputPorts) {
        activateOutput(nodeId, port.id);
    }
}

void DAGExecutor::activateOutput(const QString& nodeId, const QString& portId)
{
    m_activeOutputs.insert(nodeId + ":" + portId);
}

QVariantList DAGExecutor::resolveOrderedInputs(const QString& nodeId)
{
    QVariantList args;
    const auto& node = m_graph.node(nodeId);

    // inputPorts is in the order the registry published the method's
    // parameters, which is the order the wire expects them. An unconnected
    // port still contributes a slot so later arguments keep their positions.
    for (const auto& port : node.inputPorts) {
        args.append(m_graph.getInputValue(nodeId, port.id));
    }

    return args;
}

QVariantMap DAGExecutor::resolveInputs(const QString& nodeId)
{
    QVariantMap inputs;
    const auto& node = m_graph.node(nodeId);

    for (const auto& port : node.inputPorts) {
        QVariant val = m_graph.getInputValue(nodeId, port.id);
        if (val.isValid()) {
            inputs[port.id] = val;
        }
    }

    return inputs;
}

QVariant DAGExecutor::reExecuteNode(const QString& nodeId)
{
    auto& node = m_graph.nodeRef(nodeId);

    // Reset node state for re-execution
    node.executionStatus = "running";
    node.executionResult = QVariant();

    qDebug() << "[dag_executor] Re-executing node:" << nodeId
             << "(" << node.nodeTypeId << ")";

    try {
        if (node.type == "module_method") {
            executeModuleNode(nodeId);
        } else if (node.type == "utility") {
            executeUtilityNode(nodeId);
        } else if (node.type == "transform") {
            QVariant result = m_transformHandler->handle(
                nodeId, m_graph, m_expressionEvaluator);
            m_graph.setOutputValue(nodeId, "result", result);
            m_nodeResults[nodeId] = result;
            activateAllOutputs(nodeId);
            node.executionStatus = "success";
        } else {
            qWarning() << "[dag_executor] Cannot re-execute node type:" << node.type;
            return QVariant();
        }
    } catch (const std::exception& e) {
        qWarning() << "[dag_executor] Re-execution of" << nodeId << "threw:" << e.what();
        node.executionStatus = "error";

        QJsonObject errDetail;
        errDetail["nodeId"] = nodeId;
        errDetail["nodeTypeId"] = node.nodeTypeId;
        errDetail["error"] = QString::fromStdString(e.what());
        m_errors[nodeId] = errDetail;
        return QVariant();
    }

    return m_nodeResults.value(nodeId);
}
