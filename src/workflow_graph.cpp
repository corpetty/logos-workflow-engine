#include "workflow_graph.h"
#include <QJsonArray>
#include <QDebug>
#include <QQueue>
#include <QSet>

WorkflowGraph::Node WorkflowGraph::s_emptyNode;

WorkflowGraph::WorkflowGraph(const QJsonObject& workflowJson)
{
    parse(workflowJson);
}

void WorkflowGraph::parse(const QJsonObject& json)
{
    m_name = json["name"].toString("Unnamed Workflow");

    // Parse nodes
    QJsonArray nodes = json["nodes"].toArray();
    for (const auto& nodeVal : nodes) {
        QJsonObject nodeObj = nodeVal.toObject();
        Node node;
        node.id = nodeObj["id"].toString();
        node.type = nodeObj["type"].toString();
        node.nodeTypeId = nodeObj["nodeTypeId"].toString();
        node.module = nodeObj["module"].toString();
        node.method = nodeObj["method"].toString();
        node.subtype = nodeObj["subtype"].toString();
        node.properties = nodeObj["properties"].toObject();
        node.isErrorCatch = nodeObj["isErrorCatch"].toBool(false);
        node.isTrigger = (node.type == "trigger");
        node.executionStatus = "idle";

        QJsonObject pos = nodeObj["position"].toObject();
        node.x = pos["x"].toDouble();
        node.y = pos["y"].toDouble();

        // Parse port values (inline values set on the canvas)
        QJsonObject portVals = nodeObj["portValues"].toObject();
        for (auto it = portVals.begin(); it != portVals.end(); ++it) {
            node.portValues[it.key()] = it.value().toVariant();
        }

        // Parse port definitions
        QJsonObject ports = nodeObj["ports"].toObject();
        for (const auto& p : ports["inputs"].toArray()) {
            QJsonObject po = p.toObject();
            node.inputPorts.append({po["id"].toString(), po["type"].toString(), po["label"].toString()});
        }
        for (const auto& p : ports["outputs"].toArray()) {
            QJsonObject po = p.toObject();
            node.outputPorts.append({po["id"].toString(), po["type"].toString(), po["label"].toString()});
        }

        m_nodes[node.id] = node;
    }

    // Parse edges
    QJsonArray edges = json["edges"].toArray();
    for (const auto& edgeVal : edges) {
        QJsonObject edgeObj = edgeVal.toObject();
        Edge edge;
        edge.id = edgeObj["id"].toString();
        edge.sourceNode = edgeObj["sourceNode"].toString();
        edge.sourcePort = edgeObj["sourcePort"].toString();
        edge.targetNode = edgeObj["targetNode"].toString();
        edge.targetPort = edgeObj["targetPort"].toString();
        m_edges.append(edge);

        // Build adjacency caches
        m_incomingCache[edge.targetNode].append(edge);
        m_outgoingCache[edge.sourceNode].append(edge);
    }

    qDebug() << "[workflow_graph] Parsed:" << m_nodes.size() << "nodes,"
             << m_edges.size() << "edges";
}

QStringList WorkflowGraph::nodeIds() const
{
    return m_nodes.keys();
}

const WorkflowGraph::Node& WorkflowGraph::node(const QString& id) const
{
    auto it = m_nodes.constFind(id);
    if (it != m_nodes.constEnd()) return it.value();
    return s_emptyNode;
}

WorkflowGraph::Node& WorkflowGraph::nodeRef(const QString& id)
{
    return m_nodes[id];
}

QList<WorkflowGraph::Edge> WorkflowGraph::incomingEdges(const QString& nodeId) const
{
    return m_incomingCache.value(nodeId);
}

QList<WorkflowGraph::Edge> WorkflowGraph::outgoingEdges(const QString& nodeId) const
{
    return m_outgoingCache.value(nodeId);
}

int WorkflowGraph::inDegree(const QString& nodeId) const
{
    return m_incomingCache.value(nodeId).size();
}

QStringList WorkflowGraph::topologicalSort() const
{
    // Kahn's algorithm
    QMap<QString, int> inDegrees;
    for (const auto& id : m_nodes.keys()) {
        inDegrees[id] = inDegree(id);
    }

    QQueue<QString> queue;
    for (auto it = inDegrees.begin(); it != inDegrees.end(); ++it) {
        if (it.value() == 0) queue.enqueue(it.key());
    }

    QStringList sorted;
    while (!queue.isEmpty()) {
        QString current = queue.dequeue();
        sorted.append(current);

        for (const auto& edge : outgoingEdges(current)) {
            int& deg = inDegrees[edge.targetNode];
            deg--;
            if (deg == 0) {
                queue.enqueue(edge.targetNode);
            }
        }
    }

    if (sorted.size() != m_nodes.size()) {
        qWarning() << "[workflow_graph] Cycle detected! Sorted" << sorted.size()
                    << "of" << m_nodes.size() << "nodes";
    }

    return sorted;
}

QVariant WorkflowGraph::getInputValue(const QString& nodeId, const QString& portId) const
{
    // First check if there's a value flowing in from a connected edge
    for (const auto& edge : incomingEdges(nodeId)) {
        if (edge.targetPort == portId) {
            auto nodeOutputs = m_outputValues.value(edge.sourceNode);
            if (nodeOutputs.contains(edge.sourcePort)) {
                return nodeOutputs[edge.sourcePort];
            }
        }
    }

    // Fall back to inline port value set on the node
    const auto& n = node(nodeId);
    if (n.portValues.contains(portId)) {
        return n.portValues[portId];
    }

    // Fall back to property value
    if (n.properties.contains(portId)) {
        return n.properties[portId].toVariant();
    }

    return QVariant();
}

void WorkflowGraph::setOutputValue(const QString& nodeId, const QString& portId,
                                   const QVariant& value)
{
    m_outputValues[nodeId][portId] = value;
}

void WorkflowGraph::injectTriggerData(const QJsonObject& data)
{
    for (auto& node : m_nodes) {
        if (node.isTrigger) {
            // Inject into first output port
            if (!node.outputPorts.isEmpty()) {
                m_outputValues[node.id][node.outputPorts[0].id] = data.toVariantMap();
            }
            // Inject headers into second output port if available
            if (node.outputPorts.size() > 1 && data.contains("_headers")) {
                m_outputValues[node.id][node.outputPorts[1].id] =
                    data["_headers"].toObject().toVariantMap();
            }
            node.executionStatus = "success";
        }
    }
}
