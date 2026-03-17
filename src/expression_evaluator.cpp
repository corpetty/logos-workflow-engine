#include "expression_evaluator.h"

#include <QJSEngine>
#include <QJSValue>
#include <QDebug>

ExpressionEvaluator::ExpressionEvaluator()
    : m_engine(new QJSEngine())
{
    // Restrict the environment — remove access to dangerous globals
    m_engine->evaluate("delete this.quit; delete this.gc;");
}

ExpressionEvaluator::~ExpressionEvaluator()
{
    delete m_engine;
}

QVariant ExpressionEvaluator::evaluate(const QString& expression, const QVariantMap& scope)
{
    // Inject scope variables into the global object
    QJSValue global = m_engine->globalObject();
    for (auto it = scope.begin(); it != scope.end(); ++it) {
        global.setProperty(it.key(), m_engine->toScriptValue(it.value()));
    }

    QJSValue result = m_engine->evaluate(expression);

    // Clean up injected variables
    for (auto it = scope.begin(); it != scope.end(); ++it) {
        global.deleteProperty(it.key());
    }

    if (result.isError()) {
        qWarning() << "[expression_evaluator] Error evaluating:" << expression
                    << "->" << result.toString();
        return QVariant();
    }

    return result.toVariant();
}
