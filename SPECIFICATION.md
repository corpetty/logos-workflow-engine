# logos-workflow-engine Specification

FURPS analysis of the workflow engine module (v1.0.0).

---

## Functionality

### Workflow Parsing

The engine accepts a JSON string representing a workflow graph and parses it into an internal DAG model (`WorkflowGraph`). The JSON format contains three top-level keys:

- `name` — human-readable workflow name
- `nodes` — array of node objects with type, subtype, properties, and port definitions
- `edges` — array of connections between node output ports and node input ports

Parsing builds adjacency caches (`m_incomingCache`, `m_outgoingCache`) and initializes all nodes to `idle` execution status. Cycle detection is performed during topological sort and logged as a warning if the sorted count does not match the node count.

### Topological Sort

Execution order is determined by Kahn's algorithm:

1. Compute in-degree for every node.
2. Enqueue all nodes with in-degree 0 (root nodes).
3. Dequeue a node, append to sorted order, decrement in-degree of all downstream neighbors. Enqueue any neighbor whose in-degree reaches 0.
4. If the sorted list is shorter than the node count, a cycle exists.

Complexity: O(V + E) where V is the number of nodes and E is the number of edges.

### Node Dispatch

The executor categorizes each node by its `type` field and dispatches accordingly. There are five dispatch types:

| Type | Handler | Description |
|---|---|---|
| `module_method` | `DAGExecutor::executeModuleNode` | Resolves inputs from connected upstream outputs, calls `ExecuteCallback` (which routes through LogosAPI to the target module), stores the return value on all output ports |
| `utility` | `DAGExecutor::executeUtilityNode` | Handles built-in value nodes: String/string_constant, Number/number_constant, Boolean/boolean_constant, Display/display, Template/template, JSON Parse/json_parse, JSON Stringify/json_stringify |
| `control_flow` | `ControlFlowHandler::handle` | Dispatches to IfElse, Switch, ForEach, Merge, TryCatch, Retry, or Fallback based on the node's subtype |
| `transform` | `TransformHandler::handle` | Dispatches to ArrayMap, ArrayFilter, ObjectPick, ObjectMerge, CodeExpression, or HttpRequest |
| `trigger` | `DAGExecutor::executeTriggerNode` | Passthrough node whose output values are pre-injected by `WorkflowGraph::injectTriggerData()` |

### Per-Node Result Tracking

Every executed node's result is stored in `m_nodeResults` (a `QMap<QString, QVariant>`). The final execution result includes a `nodeResults` JSON object mapping each node ID to its output value, serialized as a string for IPC reliability.

### Edge-Based Data Flow

Data flows between nodes through edges that connect output ports to input ports. When a node executes, it calls `setOutputValue(nodeId, portId, value)` to publish its result. Downstream nodes call `getInputValue(nodeId, portId)` which traverses incoming edges to find the connected source output. If no edge provides a value, the system falls back to the node's inline `portValues` and then to `properties`.

### Input Resolution Priority

For a given input port, values are resolved in this order:

1. Connected edge — value from the upstream node's output port
2. Port value — inline value set directly on the node (`portValues` map)
3. Property value — static value from the node's `properties` object

---

## Usability

### Entry Points

The module exposes four `Q_INVOKABLE` methods, all accepting and returning JSON strings:

| Method | Purpose |
|---|---|
| `executeWorkflow(workflowJson)` | Primary entry point. Parses the workflow, runs it to completion, returns a result JSON with `{success, executionId, steps, skipped, durationMs, errors, nodeResults}` |
| `executeWorkflowWithTrigger(workflowJson, triggerData)` | Same as above, but injects `triggerData` into all trigger nodes before execution. The trigger data is set on the first output port of each trigger node; if the data contains a `_headers` key, it is set on the second output port |
| `cancelExecution(executionId)` | Cancels a running execution by ID. Returns the new status |
| `getExecutionStatus(executionId)` | Returns the current status of an execution (`running`, `completed`, `failed`, `cancelled`) along with its result if finished |

### Caller Integration

The engine is designed to be called by three types of consumers:

1. **logos-workflow-canvas** — calls `executeWorkflow` for interactive runs triggered from the visual editor
2. **logos-workflow-scheduler** — calls `executeWorkflowWithTrigger` for automated runs on cron, webhook, or manual triggers
3. **logoscore CLI** — calls any method directly via `-c "workflow_engine.executeWorkflow(...)"` for testing and scripting

### Naming Convention Compatibility

Utility node subtypes accept both the canvas convention (capitalized, e.g. `String`, `Display`) and the internal convention (snake_case, e.g. `string_constant`, `display`). This means workflows serialized from the canvas and workflows authored programmatically are both valid without transformation.

---

## Reliability

### Per-Node Error Isolation

Every node dispatch is wrapped in a `try/catch` block. If a node throws a `std::exception`:

1. The node's `executionStatus` is set to `error`.
2. An error detail object `{nodeId, nodeTypeId, error}` is recorded in `m_errors` and appended to the result's `errors` array.
3. Execution continues with the next node in topological order.

This prevents a single failing node from aborting the entire workflow.

### Error Recovery Nodes

The `ControlFlowHandler` provides three error recovery mechanisms:

| Node | Behavior |
|---|---|
| **TryCatch** | Checks if any upstream node has an error in `m_errors`. If so, activates the `error` output and passes the error detail as the output value. If no upstream error, activates the `success` output and passes through the input value |
| **Retry** | Re-executes the upstream node (via `reExecuteNode`) up to N times (configured via `maxRetries` property) with a configurable delay between attempts. If all retries fail, the error propagates |
| **Fallback** | If the primary input port has an upstream error, uses the value from the `fallback` input port instead |

### Upstream Error Propagation

The `hasUpstreamError(nodeId)` check examines all incoming edges. If any source node has a recorded error, the current node is considered to have an upstream error. Error-catching nodes (`isErrorCatch = true`) are the only nodes that execute when an upstream error is detected; all other nodes are skipped.

### Node Activation Gating

A non-root node only executes if ALL of its incoming connections originate from active outputs. An output becomes active when its owning node completes successfully and calls `activateOutput(nodeId, portId)`. This means:

- In an IfElse, only the taken branch's downstream nodes execute.
- In a Switch, only the matched case's downstream nodes execute.
- Nodes downstream of a skipped branch are also skipped.

---

## Performance

### Execution Model

The engine uses **synchronous, single-threaded execution**. The `run()` method iterates through the topologically sorted node list sequentially. There is no parallelism, no async dispatch, and no thread pool.

### Algorithmic Complexity

| Operation | Complexity |
|---|---|
| Topological sort (Kahn's algorithm) | O(V + E) |
| Input resolution per node | O(incoming edges for that node) |
| Active output check per node | O(incoming edges for that node) |
| Overall execution | O(V + E) + sum of per-node dispatch times |

### Execution Time

For workflows consisting only of built-in nodes (utility, control flow, transform), execution is sub-millisecond for typical graph sizes. Execution time is dominated by:

1. **Module method IPC calls** — each `module_method` node dispatches through LogosAPI, which involves Qt Remote Objects serialization and cross-process communication.
2. **HttpRequest transform nodes** — synchronous HTTP calls block the execution thread until a response is received.
3. **JavaScript evaluation** — `QJSEngine` is used for CodeExpression, ArrayMap, and ArrayFilter nodes.

### Memory

Execution state is held entirely in memory:
- `m_activeOutputs` — `QSet<QString>` of `"nodeId:portId"` strings
- `m_errors` — `QMap<QString, QJsonObject>` of per-node error details
- `m_nodeResults` — `QMap<QString, QVariant>` of per-node output values
- `m_outputValues` — `QMap<QString, QMap<QString, QVariant>>` of port-level output values on the graph

All state is scoped to a single execution run and discarded after `run()` returns.

---

## Supportability

### Runtime Dependencies

| Dependency | Role |
|---|---|
| `workflow_registry` | Required at build time for code generation (API wrapper headers). At runtime, the engine can call registry methods to look up node type definitions, though the engine itself does not query the registry during execution |
| `LogosAPI` | Injected via `initLogos()`. Used to dispatch `module_method` nodes to their target modules. Without LogosAPI, only built-in nodes can execute |
| `Qt 6` | Core framework. Uses `QJsonDocument` for parsing, `QJSEngine` for JavaScript evaluation, `QNetworkAccessManager` for HTTP requests |

### Statelessness

The engine is stateless across executions. Each call to `executeWorkflow` creates a fresh `WorkflowGraph` and `DAGExecutor`. The only persistent state is the `m_executions` map in `WorkflowEnginePlugin`, which stores `ExecutionRecord` structs (id, status, result, timestamps) in memory for status queries. There is no disk persistence — execution records are lost on module unload.

### Module Method Delegation

The engine does not implement any module-specific logic. All `module_method` nodes are dispatched through a callback (`ExecuteCallback`) that the plugin wires to `LogosModules`. This means:

- Adding a new Logos module requires no changes to the engine.
- The engine does not validate module method signatures — it passes the resolved input map and forwards whatever the module returns.
- If the target module is not loaded or the method does not exist, the LogosAPI call returns an error which the executor records.

### Extensibility

New built-in node types require code changes in the appropriate handler:

- New utility subtypes: add a branch in `DAGExecutor::executeUtilityNode()`
- New control flow subtypes: add a handler method in `ControlFlowHandler` and wire it in `handle()`
- New transform subtypes: add a handler method in `TransformHandler` and wire it in `handle()`

The dispatch type (`type` field) is fixed to the five categories listed above. Adding a new dispatch type requires changes to the main execution loop in `DAGExecutor::run()`.

### Debugging

The engine emits structured `qDebug()` messages with the `[dag_executor]` and `[workflow_graph]` prefixes, logging:

- Number of nodes and edges parsed
- Each node's type, subtype, and activation status
- Module method dispatch details
- Utility node results
- Skip and error events
- Re-execution events (for Retry and ForEach)

These can be captured via Qt's message handler or by running logoscore with `QT_LOGGING_RULES` set appropriately.
