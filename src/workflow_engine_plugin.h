#ifndef WORKFLOW_ENGINE_PLUGIN_H
#define WORKFLOW_ENGINE_PLUGIN_H

#include <QObject>
#include <QString>
#include <QMap>
#include <QJsonObject>
#include "workflow_engine_interface.h"
#include "logos_api.h"
#include "logos_sdk.h"

class DAGExecutor;

/**
 * @brief Workflow Engine plugin implementation
 *
 * Manages workflow execution lifecycle. Creates a DAGExecutor for each run,
 * tracks active executions, and emits events for live visualization.
 */
class WorkflowEnginePlugin : public QObject, public WorkflowEngineInterface
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID WorkflowEngineInterface_iid FILE "metadata.json")
    Q_INTERFACES(WorkflowEngineInterface PluginInterface)

public:
    explicit WorkflowEnginePlugin(QObject* parent = nullptr);
    ~WorkflowEnginePlugin() override;

    // PluginInterface
    QString name() const override { return "workflow_engine"; }
    QString version() const override { return "1.0.0"; }

    // WorkflowEngineInterface
    Q_INVOKABLE QString executeWorkflow(const QString& workflowJson) override;
    Q_INVOKABLE QString executeWorkflowWithTrigger(const QString& workflowJson,
                                                   const QString& triggerData) override;
    Q_INVOKABLE QString cancelExecution(const QString& executionId) override;
    Q_INVOKABLE QString getExecutionStatus(const QString& executionId) override;

    // LogosAPI initialization
    Q_INVOKABLE void initLogos(LogosAPI* logosAPIInstance);

signals:
    void eventResponse(const QString& eventName, const QVariantList& args);

private:
    QString doExecute(const QString& workflowJson, const QString& triggerData);
    QString generateExecutionId();

    LogosModules* logos = nullptr;

    // Active and completed executions
    struct ExecutionRecord {
        QString id;
        QString status;  // "running", "completed", "failed", "cancelled"
        QJsonObject result;
        qint64 startTime;
        qint64 endTime;
    };
    QMap<QString, ExecutionRecord> m_executions;
    int m_executionCounter = 0;
};

#endif // WORKFLOW_ENGINE_PLUGIN_H
