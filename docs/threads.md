# Responsibilities and thread distribution

> **TODO: Align after implementation.** Proposed architecture, not an engine or public API contract.

## Responsibilities

| SkinShaker — consumer | IronFixer — library |
| --- | --- |
| Player preferences, persistent cosmetic intent, UI and icon presentation | Authoritative appearance discovery, resource and descriptor resolution |
| Appearance selection and weapon/attachment coupling policies | Assembly observation, reconciliation, application, reconstruction and restoration |
| Request priorities and consumer generation/relevance | Operation lifecycle tokens, cancellation, pending native jobs and safe retirement |
| Plugin and worker lifetime | Actual assembly state, original appearance restoration data and authored descriptor knowledge |

SkinShaker decides what appearance is desired; IronFixer determines how to achieve it. IronFixer must not depend on SkinShaker or its UI, preference or selection policies.

## Execution contexts

| Context | Responsibilities |
| --- | --- |
| Verified engine context | Read live records/entities, capture value snapshots, submit native operations where verified, revalidate and apply changes, retire engine-owned objects with the required affinity. |
| Dedicated domain worker | Advance operations, resolve and compare value data, plan reconciliation, coordinate cancellation and retirement. Sleep on an interruptible condition when idle; wake for requests, completions or retirement work. |
| Engine job system | Execute native resource I/O, deferred copies and package jobs. Completion notifications wake the operation without blocking the engine. |
| Asynchronous logging sink | Write diagnostics independently of operation and engine execution. |

Start with one domain worker hosted by the SkinShaker plugin; IronFixer owns its operation logic and lifecycle state. Cross-context messages carry value data, requests or completion signals, not borrowed engine objects.

## Execution host

`SkinShaker::ExecutionHost` owns the dedicated `std::jthread`, worker execution queue, and plugin-wide stop source. The plugin starts it on load and joins it before destroying diagnostics. The serialized lifecycle owner submits typed operations through `Submit(pipeline, recipe, payload, completion)`; individual consumers retain their own operation handles and receive typed outcomes on the worker. Consumer relevance and delivery to other contexts remain consumer policy.

`RequestShutdown()` rejects new recipes and invalidates the parent scope without joining. Accepted value operations continue to deliver terminal outcomes; an admission hold and one count per accepted operation keep the queue open until both admission and all operations are retired. `Join()` drains the worker without requesting premature thread stop. This is safe only while stages and completion callbacks can finish without engine progress; it is not a native-job or DLL-unload fence.

## Proposed operation flow

```mermaid
sequenceDiagram
    participant S as SkinShaker
    participant W as Domain worker / IronFixer
    participant E as Verified engine context
    S->>W: Request appearance operation
    W->>E: Request assembly snapshot
    E-->>W: Value snapshot
    W->>W: Resolve appearance and plan reconciliation
    Note over W,E: Additional native reads/jobs as needed
    W->>E: Request application
    E->>E: Revalidate assembly and operation, then apply
    E-->>W: Typed outcome
    W-->>S: Completion result
    S->>S: Check consumer relevance before publishing
```

A superseded consumer generation invalidates its operation token. Stop advancing invalid operations, but retain in-flight backing until dependent native work completes. The worker may coordinate retirement during idle time; actual engine-object release must respect verified thread affinity.

## Constraints and open questions

- Never block an engine thread waiting for worker progress or hold internal locks across engine calls or consumer callbacks.
- Native asynchronous submission may itself block (suspected Qb boundary); worker-thread submission and destruction safety must be verified per API, not assumed from an asynchronous name.
- Shutdown must invalidate requests, drain native work and prevent callbacks after unload without joining a worker that still depends on engine progress. Exact shutdown protocol remains open.
- Proposed [pipeline interfaces](pipeline.md) are documented separately; cache policies and resolution strategies are intentionally deferred.

Evidence: [entity assembly lifecycle](refs/entity-assembly-lifecycle.md), [appearance provider relations](refs/appearance-provider-relations.md).
