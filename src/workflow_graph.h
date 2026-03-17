#ifndef WORKFLOW_GRAPH_H
#define WORKFLOW_GRAPH_H

#include <QJsonObject>
#include <QJsonArray>
#include <QMap>
#include <QVariant>
#include <QString>
#include <QStringList>

/**
 * @brief In-memory model of a serialized workflow graph
 *
 * Parses the workflow JSON format into an internal representation
 * suitable for DAG execution. Provides topology queries (adjacency,
 * in-degree, connected inputs) without depending on any UI library.
 */
class WorkflowGraph
{
public:
    struct Port {
        QString id;
        QString type;
        QString label;
    };

    struct Node {
        QString id;
        QString type;          // "module_method", "utility", "control_flow", "transform", "trigger"
        QString nodeTypeId;    // e.g. "Chat/sendMessage", "Flow/IfElse"
        QString module;        // Logos module name (empty for built-in)
        QString method;        // Method name (empty for built-in)
        QString subtype;       // For built-in nodes: "string_constant", "if_else", etc.
        QJsonObject properties;
        QMap<QString, QVariant> portValues;  // Pre-set port values
        QList<Port> inputPorts;
        QList<Port> outputPorts;
        double x = 0, y = 0;

        // Runtime state (populated during execution)
        QVariant executionResult;
        QString executionStatus;  // "idle", "running", "success", "error"
        bool isErrorCatch = false;
        bool isTrigger = false;
    };

    struct Edge {
        QString id;
        QString sourceNode;
        QString sourcePort;
        QString targetNode;
        QString targetPort;
    };

    explicit WorkflowGraph(const QJsonObject& workflowJson);

    // Topology queries
    QStringList nodeIds() const;
    const Node& node(const QString& id) const;
    Node& nodeRef(const QString& id);
    QList<Edge> incomingEdges(const QString& nodeId) const;
    QList<Edge> outgoingEdges(const QString& nodeId) const;
    int inDegree(const QString& nodeId) const;
    QStringList topologicalSort() const;

    // Input resolution: get the value flowing into a specific input port
    QVariant getInputValue(const QString& nodeId, const QString& portId) const;

    // Output: set a value on a node's output port
    void setOutputValue(const QString& nodeId, const QString& portId, const QVariant& value);

    // Trigger data injection
    void injectTriggerData(const QJsonObject& data);

    // Metadata
    QString name() const { return m_name; }
    int nodeCount() const { return m_nodes.size(); }

private:
    void parse(const QJsonObject& json);

    QString m_name;
    QMap<QString, Node> m_nodes;
    QList<Edge> m_edges;

    // Adjacency caches
    QMap<QString, QList<Edge>> m_incomingCache;
    QMap<QString, QList<Edge>> m_outgoingCache;

    // Output values: nodeId -> portId -> value
    QMap<QString, QMap<QString, QVariant>> m_outputValues;

    static Node s_emptyNode;
};

#endif // WORKFLOW_GRAPH_H
