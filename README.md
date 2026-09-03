# logos-workflow-engine

A native [Logos](https://logos.co) module that executes workflow graphs headlessly — no UI required. It takes a serialized workflow, performs topological sorting, and dispatches each node's operation to the target module in dependency order.

This is **Module 2** of the [Logos Legos](https://github.com/corpetty/logos-legos) v2 native architecture — the execution layer that both the canvas and scheduler rely on.

---

## What It Does

The engine accepts a workflow graph as JSON, parses it into an internal DAG model, and executes it node-by-node using Kahn's algorithm for topological ordering. Module method nodes are dispatched to their target module; built-in nodes (control flow, transforms, utilities, triggers) are handled internally. Results flow between nodes via active output tracking, and errors are caught and routed to `TryCatch` nodes when present.

Because it runs headlessly, the engine can be called from the scheduler (for automated runs), from the canvas (for interactive runs), or directly via `logoscore` from the CLI.

### Module dispatch

A workflow names its module-method targets at runtime — the engine has no way to declare them as build-time dependencies, so it cannot use the generated `modules().<dep>` accessors the way the scheduler does when it calls this engine. Dispatch instead goes through [`logos::LpClient`](https://github.com/logos-co/logos-cpp-sdk), the Qt-free lp C ABI client that takes a target module name as a plain string and carries the capability/token flow itself. One client is cached per target module for the life of the engine, so a workflow that calls the same module from several nodes reuses one connection.

A node's declared input ports are resolved and handed to the target method in **declared parameter order** — the order the registry published the method's parameters in, which is also the order the wire expects them. An unconnected port still contributes a slot so later arguments keep their positions.

---

## API

| Method | Returns | Description |
|---|---|---|
| `executeWorkflow(workflowJson)` | `QString` (JSON) | Execute a complete workflow graph. Returns `{success, executionId, steps, skipped, errors, nodeResults}` |
| `executeWorkflowWithTrigger(workflowJson, triggerData)` | `QString` (JSON) | Execute with trigger data injected into the trigger node's outputs |
| `cancelExecution(executionId)` | `QString` (status) | Cancel a running execution by ID |
| `getExecutionStatus(executionId)` | `QString` (JSON) | Query status of a running or completed execution |

All parameters and return values are JSON-encoded strings.

### Events

The engine declares three typed events (`logos_events:` in the impl header, from which the `.lidl` contract and the Qt glue are generated), fired at the points the canvas lights up its nodes:

| Event | Fired |
|---|---|
| `engineExecutionStarted(executionId)` | A run began |
| `engineNodeExecuting(executionId, moduleName, methodName)` | A node is about to be dispatched |
| `engineExecutionCompleted(executionId, success)` | A run finished |

A dependent gets typed subscriptions for these through the generated `modules().workflow_engine.onEngineNodeExecuting(...)`, rather than the old untyped `eventResponse` signal.

---

## Workflow JSON Input Format

The engine accepts a JSON object with three top-level keys: `name`, `nodes`, and `edges`.

```json
{
  "name": "Untitled Workflow",
  "nodes": [
    {
      "id": "n1", "type": "utility", "subtype": "String",
      "nodeTypeId": "Utility/String", "label": "String",
      "properties": {"value": "hello"},
      "ports": {"inputs": [], "outputs": [{"id": "output", "label": "Value"}]}
    },
    {
      "id": "n2", "type": "utility", "subtype": "Display",
      "nodeTypeId": "Utility/Display", "label": "Display",
      "properties": {},
      "ports": {"inputs": [{"id": "value", "label": "Value"}], "outputs": []}
    }
  ],
  "edges": [{"id": "e1", "sourceNode": "n1", "sourcePort": "output", "targetNode": "n2", "targetPort": "value"}]
}
```

Each **node** has:
- `id` — unique identifier within the workflow
- `type` — dispatch category: `module_method`, `utility`, `control_flow`, `transform`, or `trigger`
- `subtype` — specific node kind (e.g. `String`, `IfElse`, `ArrayMap`)
- `nodeTypeId` — fully qualified type (e.g. `Utility/String`, `Flow/IfElse`)
- `properties` — static configuration values (e.g. `{"value": "hello"}`)
- `ports` — input and output port definitions with `id` and `label`
- `module` / `method` — (module_method nodes only) which Logos module method to call
- `portValues` — (optional) inline values set directly on input ports
- `position` — (optional) `{x, y}` canvas coordinates, ignored by engine

Each **edge** connects one node's output port to another node's input port:
- `sourceNode` / `sourcePort` — where the data comes from
- `targetNode` / `targetPort` — where the data flows to

### Naming Conventions

The engine accepts **both** naming conventions for utility subtypes:

| Canvas Convention | Internal Convention |
|---|---|
| `String` | `string_constant` |
| `Number` | `number_constant` |
| `Boolean` | `boolean_constant` |
| `Display` | `display` |
| `Template` | `template` |
| `JSON Parse` | `json_parse` |
| `JSON Stringify` | `json_stringify` |

Either form can be used in the `subtype` field and will produce identical behavior. This allows the engine to accept workflows directly from the canvas (which uses the left-column convention) as well as workflows authored programmatically (which may use the right-column convention).

---

## Execution Result Format

Every call to `executeWorkflow` or `executeWorkflowWithTrigger` returns a JSON string with this structure:

```json
{
  "success": true,
  "executionId": "exec_1_1774014331833",
  "steps": 2,
  "skipped": 0,
  "durationMs": 1,
  "errors": [],
  "nodeResults": {"n1": "hello", "n2": "hello"}
}
```

| Field | Type | Description |
|---|---|---|
| `success` | `bool` | `true` if no errors occurred during execution |
| `executionId` | `string` | Unique identifier for this execution run |
| `steps` | `int` | Number of nodes that were actually executed |
| `skipped` | `int` | Number of nodes skipped (inactive branch, unmet activation) |
| `durationMs` | `int` | Wall-clock execution time in milliseconds |
| `errors` | `array` | List of `{nodeId, nodeTypeId, error}` objects for each failed node |
| `nodeResults` | `object` | Map of `nodeId` to its output value (serialized as string) |

---

## Execution State Transitions

Each node progresses through these states during a workflow run:

```
idle → running → success
                → error
                → skipped
```

- **idle** — initial state after parsing, before the node is reached in topological order
- **running** — the node is currently being dispatched
- **success** — the node executed without error and its outputs are active
- **error** — the node threw an exception; the error is recorded and downstream nodes may be skipped unless caught by a TryCatch node
- **skipped** — the node was not executed because one or more upstream outputs were not activated (e.g. the false branch of an IfElse)

Root nodes (no incoming edges) are always considered active. Non-root nodes require all incoming connections to originate from active outputs.

---

## Execution Model

```
Workflow JSON
     │
     ▼
WorkflowGraph (parse + validate)
     │
     ▼
DAGExecutor
 ├── Kahn's algorithm → topological order
 ├── For each node in order:
 │    ├── Resolve inputs from connected upstream outputs
 │    ├── Check if node is active (upstream output activated it)
 │    ├── Dispatch:
 │    │    ├── Module method node → LogosAPI call
 │    │    ├── Control flow node → ControlFlowHandler
 │    │    ├── Transform node    → TransformHandler
 │    │    ├── Utility node      → inline evaluation
 │    │    └── Trigger node      → inject trigger data
 │    └── Set active outputs based on result
 └── Return {success, steps, skipped, errors, nodeResults}
```

### Control Flow

The `ControlFlowHandler` implements all branching and iteration semantics:

- **IfElse** — activates either `true` or `false` output based on a boolean condition
- **Switch** — routes to a named case output or `default`
- **ForEach** — iterates over an array, re-executing downstream subgraph per item via `reExecuteNode()`
- **Merge** — passes through the first active input
- **TryCatch** — catches errors from upstream nodes, routing to `success` or `error` output
- **Retry** — re-executes the upstream node up to N times with configurable delay
- **Fallback** — uses a secondary input if the primary input errors

### Transforms

The `TransformHandler` implements stateless data operations:

- **ArrayMap / ArrayFilter** — JavaScript expression applied per element via `QJSEngine`
- **ObjectPick / ObjectMerge** — structural object operations
- **CodeExpression** — arbitrary JavaScript expression evaluated with `QJSEngine`
- **HttpRequest** — synchronous HTTP calls (GET, POST, PUT, DELETE) via `QNetworkAccessManager`

---

## Architecture

```
logos-workflow-registry   (declared dependency; not yet called at runtime)
        │
        ▼
logos-workflow-engine     ← you are here
        │
        ├──▶ logos-workflow-canvas   (calls executeWorkflow for interactive runs)
        │
        └──▶ logos-workflow-scheduler (calls executeWorkflowWithTrigger for automated runs)
```

---

## Project Structure

```
logos-workflow-engine/
├── src/
│   ├── workflow_engine_impl.h          # The public API — this IS the module
│   ├── workflow_engine_impl.cpp
│   ├── module_invoker.h                # Qt-free seam: "call a method on a module chosen at runtime"
│   ├── module_invoker_lp.h             # LpClient-backed implementation of the seam
│   ├── module_invoker_lp.cpp
│   ├── workflow_graph.h/.cpp           # Parses workflow JSON into internal DAG model
│   ├── dag_executor.h/.cpp             # Topological sort + node dispatch loop
│   ├── expression_evaluator.h/.cpp     # QJSEngine wrapper for JS expressions
│   └── handlers/
│       ├── control_flow_handler.h/.cpp # IfElse, Switch, ForEach, Merge, TryCatch, Retry, Fallback
│       └── transform_handler.h/.cpp    # ArrayMap, Filter, ObjectPick, Merge, CodeExpression, HttpRequest
├── generated_code/                     # Generated glue + derived .lidl contract (build output)
├── CMakeLists.txt
├── flake.nix
└── metadata.json                       # Module descriptor: name, type, interface, dependencies
```

`generated_code/` no longer ships committed scaffolding — `interface: "universal"` means the `*Plugin`/`*Interface` glue and the `.lidl` contract are generated at build time from `workflow_engine_impl.h`.

---

## Building

### With Nix (recommended)

The engine depends on `logos-workflow-registry` at build time — not to call it, but because the builder derives a typed `modules().workflow_registry` accessor from its published `.lidl` contract. The flake wires this up automatically — Nix fetches the registry from GitHub.

```bash
nix build
```

The registry must be pushed to GitHub before the engine can build, since the flake references it as a flake input.

Output: `result/lib/workflow_engine_plugin.so`, plus a derived `result/lib/workflow_engine.lidl` (installed to `share/logos/`) that dependents (the scheduler) consume for their typed accessor.

### With CMake

Requires `logos-module-builder`'s CMake helpers (`LogosModule.cmake`) and the generator tools (`logos-cpp-generator`, `logos-qt-generator`) on your `PATH`, plus `LOGOS_MODULE_BUILDER_ROOT` set. The Nix build drives codegen through `logos-module-builder`'s `preConfigure`; a bare CMake build needs the equivalent generator invocation run first.

```bash
mkdir build && cd build
cmake .. -GNinja
ninja
```

Output: `build/modules/workflow_engine_plugin.so`

---

## Usage

```bash
# Execute a workflow from a JSON file
logoscore -c "workflow_engine.executeWorkflow('$(cat my-workflow.json)')"

# Execute with webhook trigger data
logoscore -c "workflow_engine.executeWorkflowWithTrigger('$(cat workflow.json)', '{\"event\":\"push\"}')"

# Check execution status
logoscore -c "workflow_engine.getExecutionStatus('exec-abc123')"
```

---

## Related Modules

| Module | Role |
|---|---|
| [logos-workflow-registry](https://github.com/corpetty/logos-workflow-registry) | Discovers modules and provides node type definitions consumed by this engine |
| [logos-workflow-canvas](https://github.com/corpetty/logos-workflow-canvas) | Visual editor that calls this engine for interactive workflow execution |
| [logos-workflow-scheduler](https://github.com/corpetty/logos-workflow-scheduler) | Calls this engine on cron/webhook/manual triggers |
| [logos-legos](https://github.com/corpetty/logos-legos) | Parent repo with v1 prototype and full architecture docs |

See [logos-legos/docs/NATIVE-ARCHITECTURE.md](https://github.com/corpetty/logos-legos/blob/main/docs/NATIVE-ARCHITECTURE.md) for the full v2 design.

---

## License

MIT
