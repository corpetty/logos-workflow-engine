# logos-workflow-engine

A native [Logos](https://logos.co) module that executes workflow graphs headlessly — no UI required. It takes a serialized workflow, performs topological sorting, and dispatches each node's operation through LogosAPI in dependency order.

This is **Module 2** of the [Logos Legos](https://github.com/corpetty/logos-legos) v2 native architecture — the execution layer that both the canvas and scheduler rely on.

---

## What It Does

The engine accepts a workflow graph as JSON, parses it into an internal DAG model, and executes it node-by-node using Kahn's algorithm for topological ordering. Module method nodes are dispatched through LogosAPI; built-in nodes (control flow, transforms, utilities, triggers) are handled internally. Results flow between nodes via active output tracking, and errors are caught and routed to `TryCatch` nodes when present.

Because it runs headlessly, the engine can be called from the scheduler (for automated runs), from the canvas (for interactive runs), or directly via `logoscore` from the CLI.

---

## API

| Method | Returns | Description |
|---|---|---|
| `executeWorkflow(workflowJson)` | `QString` (JSON) | Execute a complete workflow graph. Returns `{success, executionId, steps, skipped, errors, nodeResults}` |
| `executeWorkflowWithTrigger(workflowJson, triggerData)` | `QString` (JSON) | Execute with trigger data injected into the trigger node's outputs |
| `cancelExecution(executionId)` | `QString` (status) | Cancel a running execution by ID |
| `getExecutionStatus(executionId)` | `QString` (JSON) | Query status of a running or completed execution |

All parameters and return values are JSON-encoded strings.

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
logos-workflow-registry   (provides node type definitions)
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
│   ├── workflow_engine_interface.h     # Public interface (Q_INVOKABLE declarations)
│   ├── workflow_engine_plugin.h/.cpp   # Plugin implementation
│   ├── workflow_graph.h/.cpp           # Parses workflow JSON into internal DAG model
│   ├── dag_executor.h/.cpp             # Topological sort + node dispatch loop
│   ├── expression_evaluator.h/.cpp     # QJSEngine wrapper for JS expressions
│   └── handlers/
│       ├── control_flow_handler.h/.cpp # IfElse, Switch, ForEach, Merge, TryCatch, Retry, Fallback
│       └── transform_handler.h/.cpp    # ArrayMap, Filter, ObjectPick, Merge, CodeExpression, HttpRequest
├── generated_code/                     # Auto-generated LogosAPI/SDK scaffolding
├── CMakeLists.txt
├── flake.nix
├── module.yaml                         # Logos module descriptor (depends on: workflow_registry)
└── metadata.json
```

---

## Building

### With Nix (recommended)

The engine depends on `logos-workflow-registry` at build time (the code generator produces API wrapper headers for module dependencies). The flake wires this up automatically — Nix fetches the registry from GitHub.

```bash
nix build
```

The registry must be pushed to GitHub before the engine can build, since the flake references `github:corpetty/logos-workflow-registry`.

Output: `result/lib/workflow_engine_plugin.so`

### With CMake

Requires `logos-module-builder` CMake helpers and a working `LogosModule.cmake` on your include path. Set `LOGOS_CPP_SDK_ROOT` and `LOGOS_LIBLOGOS_ROOT` to point to your SDK installations.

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
