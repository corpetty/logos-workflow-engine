#include "workflow_engine_plugin.h"
#include "dag_executor.h"
#include "workflow_graph.h"
#include "logos_api.h"
#include "logos_api_client.h"

#include <QDebug>
#include <QJsonDocument>
#include <QJsonArray>
#include <QDateTime>
#include <QUuid>

WorkflowEnginePlugin::WorkflowEnginePlugin(QObject* parent)
    : QObject(parent)
{
    qDebug() << "[workflow_engine] Constructor";
}

WorkflowEnginePlugin::~WorkflowEnginePlugin()
{
    qDebug() << "[workflow_engine] Destructor";
}

void WorkflowEnginePlugin::initLogos(LogosAPI* logosAPIInstance)
{
    if (logos) {
        delete logos;
        logos = nullptr;
    }
    if (logosAPI) {
        delete logosAPI;
        logosAPI = nullptr;
    }
    logosAPI = logosAPIInstance;
    if (logosAPI) {
        logos = new LogosModules(logosAPI);
    }
    qDebug() << "[workflow_engine] initLogos complete";
}

QString WorkflowEnginePlugin::executeWorkflow(const QString& workflowJson)
{
    return doExecute(workflowJson, QString());
}

QString WorkflowEnginePlugin::executeWorkflowWithTrigger(const QString& workflowJson,
                                                          const QString& triggerData)
{
    return doExecute(workflowJson, triggerData);
}

QString WorkflowEnginePlugin::doExecute(const QString& workflowJson, const QString& triggerData)
{
    QString execId = generateExecutionId();

    // Record start
    ExecutionRecord record;
    record.id = execId;
    record.status = "running";
    record.startTime = QDateTime::currentMSecsSinceEpoch();
    record.endTime = 0;
    m_executions[execId] = record;

    emit eventResponse("engineExecutionStarted", QVariantList() << execId);

    // Parse workflow
    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(workflowJson.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        QJsonObject err;
        err["success"] = false;
        err["executionId"] = execId;
        err["error"] = "Failed to parse workflow: " + parseError.errorString();
        record.status = "failed";
        record.result = err;
        record.endTime = QDateTime::currentMSecsSinceEpoch();
        m_executions[execId] = record;
        return QString::fromUtf8(QJsonDocument(err).toJson(QJsonDocument::Compact));
    }

    // Build the workflow graph model
    QJsonObject workflowObj = doc.object();
    WorkflowGraph graph(workflowObj);

    // Inject trigger data if provided
    if (!triggerData.isEmpty()) {
        QJsonDocument trigDoc = QJsonDocument::fromJson(triggerData.toUtf8());
        graph.injectTriggerData(trigDoc.object());
    }

    // Create executor with LogosAPI dispatch callback
    auto executeCallback = [this, &execId](const QString& module, const QString& method,
                                            const QVariantMap& params) -> QVariant {
        emit eventResponse("engineNodeExecuting",
                          QVariantList() << execId << module << method);

        if (!logosAPI) {
            qWarning() << "[workflow_engine] No LogosAPI — cannot execute" << module << method;
            return QVariant();
        }

        auto* client = logosAPI->getClient(module);
        if (!client) {
            qWarning() << "[workflow_engine] No client for module:" << module;
            return QVariant();
        }

        // Convert params to QVariantList for invokeRemoteMethod
        QVariantList args;
        for (auto it = params.begin(); it != params.end(); ++it) {
            args.append(it.value());
        }

        QVariant result = client->invokeRemoteMethod(module, method, args);
        return result;
    };

    // Run the DAG
    DAGExecutor executor(graph, executeCallback);
    QJsonObject execResult = executor.run();

    // Record completion
    execResult["executionId"] = execId;
    record.status = execResult["success"].toBool() ? "completed" : "failed";
    record.result = execResult;
    record.endTime = QDateTime::currentMSecsSinceEpoch();
    execResult["durationMs"] = record.endTime - record.startTime;
    m_executions[execId] = record;

    emit eventResponse("engineExecutionCompleted",
                      QVariantList() << execId << execResult["success"].toBool());

    return QString::fromUtf8(QJsonDocument(execResult).toJson(QJsonDocument::Compact));
}

QString WorkflowEnginePlugin::cancelExecution(const QString& executionId)
{
    QJsonObject result;
    if (m_executions.contains(executionId)) {
        auto& record = m_executions[executionId];
        if (record.status == "running") {
            record.status = "cancelled";
            record.endTime = QDateTime::currentMSecsSinceEpoch();
            result["status"] = "cancelled";
        } else {
            result["status"] = "already_finished";
        }
    } else {
        result["error"] = "Execution not found";
    }
    result["executionId"] = executionId;
    return QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
}

QString WorkflowEnginePlugin::getExecutionStatus(const QString& executionId)
{
    QJsonObject result;
    if (m_executions.contains(executionId)) {
        const auto& record = m_executions[executionId];
        result["executionId"] = record.id;
        result["status"] = record.status;
        result["startTime"] = record.startTime;
        if (record.endTime > 0) {
            result["endTime"] = record.endTime;
            result["durationMs"] = record.endTime - record.startTime;
        }
        if (!record.result.isEmpty()) {
            result["result"] = record.result;
        }
    } else {
        result["error"] = "Execution not found";
    }
    return QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
}

QString WorkflowEnginePlugin::generateExecutionId()
{
    return QString("exec_%1_%2")
        .arg(++m_executionCounter)
        .arg(QDateTime::currentMSecsSinceEpoch());
}
