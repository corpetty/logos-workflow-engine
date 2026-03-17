#include "transform_handler.h"
#include "../workflow_graph.h"
#include "../expression_evaluator.h"

#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QVariantList>
#include <QVariantMap>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QEventLoop>
#include <QUrl>

TransformHandler::TransformHandler()
{
}

QVariant TransformHandler::handle(const QString& nodeId, WorkflowGraph& graph,
                                  ExpressionEvaluator* evaluator)
{
    const auto& node = graph.node(nodeId);
    QString subtype = node.subtype;

    if (subtype == "array_map")        return handleArrayMap(nodeId, graph, evaluator);
    if (subtype == "array_filter")     return handleArrayFilter(nodeId, graph, evaluator);
    if (subtype == "object_pick")      return handleObjectPick(nodeId, graph);
    if (subtype == "object_merge")     return handleObjectMerge(nodeId, graph);
    if (subtype == "code_expression")  return handleCodeExpression(nodeId, graph, evaluator);
    if (subtype == "http_request")     return handleHttpRequest(nodeId, graph);

    qWarning() << "[transform] Unknown subtype:" << subtype;
    return QVariant();
}

QVariant TransformHandler::handleArrayMap(const QString& nodeId, WorkflowGraph& graph,
                                          ExpressionEvaluator* evaluator)
{
    QVariantList array = graph.getInputValue(nodeId, "array").toList();
    QString expression = graph.getInputValue(nodeId, "expression").toString();
    if (expression.isEmpty()) {
        expression = graph.node(nodeId).properties["expression"].toString("item");
    }

    QVariantList result;
    for (const auto& item : array) {
        QVariantMap scope;
        scope["item"] = item;
        result.append(evaluator->evaluate(expression, scope));
    }
    return QVariant(result);
}

QVariant TransformHandler::handleArrayFilter(const QString& nodeId, WorkflowGraph& graph,
                                              ExpressionEvaluator* evaluator)
{
    QVariantList array = graph.getInputValue(nodeId, "array").toList();
    QString expression = graph.getInputValue(nodeId, "expression").toString();
    if (expression.isEmpty()) {
        expression = graph.node(nodeId).properties["expression"].toString("true");
    }

    QVariantList result;
    for (const auto& item : array) {
        QVariantMap scope;
        scope["item"] = item;
        QVariant test = evaluator->evaluate(expression, scope);
        if (test.toBool()) {
            result.append(item);
        }
    }
    return QVariant(result);
}

QVariant TransformHandler::handleObjectPick(const QString& nodeId, WorkflowGraph& graph)
{
    QVariantMap object = graph.getInputValue(nodeId, "object").toMap();
    QString keysStr = graph.getInputValue(nodeId, "keys").toString();

    QStringList keys = keysStr.split(",", Qt::SkipEmptyParts);
    QVariantMap result;
    for (auto& key : keys) {
        key = key.trimmed();
        if (object.contains(key)) {
            result[key] = object[key];
        }
    }
    return QVariant(result);
}

QVariant TransformHandler::handleObjectMerge(const QString& nodeId, WorkflowGraph& graph)
{
    QVariantMap obj1 = graph.getInputValue(nodeId, "object_1").toMap();
    QVariantMap obj2 = graph.getInputValue(nodeId, "object_2").toMap();

    // Deep merge: obj2 overwrites obj1
    QVariantMap result = obj1;
    for (auto it = obj2.begin(); it != obj2.end(); ++it) {
        result[it.key()] = it.value();
    }
    return QVariant(result);
}

QVariant TransformHandler::handleCodeExpression(const QString& nodeId, WorkflowGraph& graph,
                                                 ExpressionEvaluator* evaluator)
{
    QVariant input = graph.getInputValue(nodeId, "input");
    QString expression = graph.node(nodeId).properties["expression"].toString("input");

    QVariantMap scope;
    scope["input"] = input;
    return evaluator->evaluate(expression, scope);
}

QVariant TransformHandler::handleHttpRequest(const QString& nodeId, WorkflowGraph& graph)
{
    const auto& node = graph.node(nodeId);
    QString url = graph.getInputValue(nodeId, "url").toString();
    QVariant body = graph.getInputValue(nodeId, "body");
    QString httpMethod = node.properties["httpMethod"].toString("GET");

    QNetworkAccessManager manager;
    QNetworkRequest request{QUrl(url)};
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    // Parse custom headers
    QString headersStr = node.properties["headers"].toString("{}");
    QJsonDocument headersDoc = QJsonDocument::fromJson(headersStr.toUtf8());
    QJsonObject headers = headersDoc.object();
    for (auto it = headers.begin(); it != headers.end(); ++it) {
        request.setRawHeader(it.key().toUtf8(), it.value().toString().toUtf8());
    }

    QNetworkReply* reply = nullptr;
    QByteArray bodyBytes;
    if (body.isValid()) {
        QJsonDocument bodyDoc = QJsonDocument::fromVariant(body);
        bodyBytes = bodyDoc.toJson(QJsonDocument::Compact);
    }

    if (httpMethod == "GET")         reply = manager.get(request);
    else if (httpMethod == "POST")   reply = manager.post(request, bodyBytes);
    else if (httpMethod == "PUT")    reply = manager.put(request, bodyBytes);
    else if (httpMethod == "DELETE") reply = manager.deleteResource(request);
    else                             reply = manager.get(request);

    // Block until complete (synchronous for DAG execution)
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();

    QVariantMap result;
    int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

    QByteArray responseData = reply->readAll();
    QJsonDocument responseDoc = QJsonDocument::fromJson(responseData);
    if (responseDoc.isNull()) {
        result["body"] = QString::fromUtf8(responseData);
    } else {
        result["body"] = responseDoc.toVariant();
    }
    result["status"] = status;

    // Also set status on the separate output port
    graph.setOutputValue(nodeId, "status", status);

    reply->deleteLater();
    return QVariant(result);
}
