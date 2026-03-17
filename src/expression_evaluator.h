#ifndef EXPRESSION_EVALUATOR_H
#define EXPRESSION_EVALUATOR_H

#include <QVariant>
#include <QVariantMap>
#include <QString>

class QJSEngine;

/**
 * @brief Evaluates JavaScript expressions using QJSEngine
 *
 * Provides a sandboxed JavaScript evaluation environment for
 * CodeExpression, ArrayMap, and ArrayFilter nodes. Scope variables
 * are injected as global properties before evaluation.
 */
class ExpressionEvaluator
{
public:
    ExpressionEvaluator();
    ~ExpressionEvaluator();

    /**
     * @brief Evaluate a JavaScript expression with the given scope
     * @param expression JavaScript expression string
     * @param scope Variables to inject into the JS global scope
     * @return Expression result as QVariant
     */
    QVariant evaluate(const QString& expression, const QVariantMap& scope);

private:
    QJSEngine* m_engine;
};

#endif // EXPRESSION_EVALUATOR_H
