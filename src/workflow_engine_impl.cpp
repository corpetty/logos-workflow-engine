#include "workflow_engine_impl.h"

#include "dag_executor.h"
#include "module_invoker.h"
#include "module_invoker_lp.h"
#include "workflow_graph.h"

#include <QDateTime>
#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QMap>
#include <QVariant>
#include <QVariantList>

#include <memory>

namespace {

std::string compact(const QJsonDocument& doc)
{
    return doc.toJson(QJsonDocument::Compact).toStdString();
}

std::string compact(const QJsonObject& obj)
{
    return compact(QJsonDocument(obj));
}

QString qstr(const std::string& s)
{
    return QString::fromStdString(s);
}

// A node input -> the JSON the wire carries. QJsonValue::fromVariant handles
// the scalar and container cases; anything it cannot represent goes over as
// its string form rather than as null, so a value is never silently dropped.
std::string variantToJson(const QVariant& value)
{
    QJsonValue jv = QJsonValue::fromVariant(value);
    if (jv.isUndefined())
        jv = QJsonValue(value.toString());

    // Wrap-and-unwrap: QJsonDocument only serialises arrays and objects, but
    // a port value is very often a bare scalar.
    const QByteArray wrapped = QJsonDocument(QJsonArray{ jv }).toJson(QJsonDocument::Compact);
    return wrapped.mid(1).chopped(1).toStdString();
}

// The engine's own JSON-string result -> the QVariant the DAG threads between
// nodes.
QVariant jsonToVariant(const std::string& json)
{
    const QByteArray wrapped = "[" + QByteArray::fromStdString(json) + "]";
    const QJsonDocument doc = QJsonDocument::fromJson(wrapped);
    if (doc.isArray() && !doc.array().isEmpty())
        return doc.array().at(0).toVariant();
    return {};
}

} // namespace

struct WorkflowEngineImpl::State {
    std::shared_ptr<ModuleInvoker> invoker;

    struct ExecutionRecord {
        QString     id;
        QString     status;      // running | completed | failed | cancelled
        QJsonObject result;
        qint64      startTime = 0;
        qint64      endTime   = 0;
    };
    QMap<QString, ExecutionRecord> executions;
    int executionCounter = 0;
};

WorkflowEngineImpl::WorkflowEngineImpl()
    : m_state(std::make_unique<State>())
{}

WorkflowEngineImpl::~WorkflowEngineImpl() = default;

void WorkflowEngineImpl::setInvoker(std::shared_ptr<ModuleInvoker> invoker)
{
    m_state->invoker = std::move(invoker);
}

void WorkflowEngineImpl::onContextReady()
{
    // First point at which the module knows it is running under a host, so
    // this is where the runtime invoker is made. A test that installed its
    // own keeps it.
    if (!m_state->invoker)
        m_state->invoker = std::make_shared<ModuleInvokerLp>("workflow_engine");
}

std::string WorkflowEngineImpl::executeWorkflow(const std::string& workflowJson)
{
    return doExecute(workflowJson, std::string());
}

std::string WorkflowEngineImpl::executeWorkflowWithTrigger(const std::string& workflowJson,
                                                           const std::string& triggerData)
{
    return doExecute(workflowJson, triggerData);
}

std::string WorkflowEngineImpl::doExecute(const std::string& workflowJson,
                                          const std::string& triggerData)
{
    const std::string execId = generateExecutionId();

    State::ExecutionRecord record;
    record.id        = qstr(execId);
    record.status    = QStringLiteral("running");
    record.startTime = QDateTime::currentMSecsSinceEpoch();
    m_state->executions[record.id] = record;

    engineExecutionStarted(execId);

    QJsonParseError parseError{};
    const QJsonDocument doc =
        QJsonDocument::fromJson(QByteArray::fromStdString(workflowJson), &parseError);

    if (parseError.error != QJsonParseError::NoError) {
        QJsonObject err;
        err[QStringLiteral("success")]     = false;
        err[QStringLiteral("executionId")] = qstr(execId);
        err[QStringLiteral("error")] =
            QStringLiteral("Failed to parse workflow: ") + parseError.errorString();

        record.status  = QStringLiteral("failed");
        record.result  = err;
        record.endTime = QDateTime::currentMSecsSinceEpoch();
        m_state->executions[record.id] = record;

        engineExecutionCompleted(execId, false);
        return compact(err);
    }

    WorkflowGraph graph(doc.object());

    if (!triggerData.empty()) {
        const QJsonDocument trigDoc =
            QJsonDocument::fromJson(QByteArray::fromStdString(triggerData));
        graph.injectTriggerData(trigDoc.object());
    }

    // Dispatch seam: the DAG hands over a module, a method and its arguments
    // in declared order; the invoker puts them on the wire.
    auto executeCallback = [this, &execId](const QString& module,
                                           const QString& method,
                                           const QVariantList& args) -> QVariant {
        engineNodeExecuting(execId, module.toStdString(), method.toStdString());

        if (!m_state->invoker) {
            qWarning() << "[workflow_engine] no invoker — cannot execute"
                       << module << method;
            return {};
        }

        std::vector<InvokeArg> invokeArgs;
        invokeArgs.reserve(static_cast<size_t>(args.size()));
        for (const QVariant& arg : args)
            invokeArgs.push_back(InvokeArg{ std::string(), variantToJson(arg) });

        const InvokeResult result = m_state->invoker->invoke(
            module.toStdString(), method.toStdString(), invokeArgs);

        if (!result.success) {
            qWarning() << "[workflow_engine]" << module << "." << method
                       << "failed:" << QString::fromStdString(result.errorMessage);
            return {};
        }

        return jsonToVariant(result.jsonValue);
    };

    DAGExecutor executor(graph, executeCallback);
    QJsonObject execResult = executor.run();

    execResult[QStringLiteral("executionId")] = qstr(execId);
    const bool success = execResult[QStringLiteral("success")].toBool();

    record.status  = success ? QStringLiteral("completed") : QStringLiteral("failed");
    record.result  = execResult;
    record.endTime = QDateTime::currentMSecsSinceEpoch();
    execResult[QStringLiteral("durationMs")] = record.endTime - record.startTime;
    m_state->executions[record.id] = record;

    engineExecutionCompleted(execId, success);

    return compact(execResult);
}

std::string WorkflowEngineImpl::cancelExecution(const std::string& executionId)
{
    const QString id = qstr(executionId);

    QJsonObject result;
    if (m_state->executions.contains(id)) {
        auto& record = m_state->executions[id];
        if (record.status == QStringLiteral("running")) {
            record.status  = QStringLiteral("cancelled");
            record.endTime = QDateTime::currentMSecsSinceEpoch();
            result[QStringLiteral("status")] = QStringLiteral("cancelled");
        } else {
            result[QStringLiteral("status")] = QStringLiteral("already_finished");
        }
    } else {
        result[QStringLiteral("error")] = QStringLiteral("Execution not found");
    }
    result[QStringLiteral("executionId")] = id;
    return compact(result);
}

std::string WorkflowEngineImpl::getExecutionStatus(const std::string& executionId)
{
    const QString id = qstr(executionId);

    QJsonObject result;
    if (m_state->executions.contains(id)) {
        const auto& record = m_state->executions[id];
        result[QStringLiteral("executionId")] = record.id;
        result[QStringLiteral("status")]      = record.status;
        result[QStringLiteral("startTime")]   = record.startTime;
        if (record.endTime > 0) {
            result[QStringLiteral("endTime")]    = record.endTime;
            result[QStringLiteral("durationMs")] = record.endTime - record.startTime;
        }
        if (!record.result.isEmpty())
            result[QStringLiteral("result")] = record.result;
    } else {
        result[QStringLiteral("error")] = QStringLiteral("Execution not found");
    }
    return compact(result);
}

std::string WorkflowEngineImpl::generateExecutionId()
{
    return QStringLiteral("exec_%1_%2")
        .arg(++m_state->executionCounter)
        .arg(QDateTime::currentMSecsSinceEpoch())
        .toStdString();
}
