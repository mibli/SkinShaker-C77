# Recipe, payload, stage and pipeline

> **TODO: Align after implementation.** Proposed C++20 interfaces and lifecycle semantics; not an implemented API contract.

## Model

| Abstraction | Responsibility |
| --- | --- |
| Recipe | Immutable, typed description of the requested outcome, not a resolution algorithm. |
| Payload | Operation-local typed, owned value data accumulated by stages; no borrowed engine objects or native job backing. |
| Stage | Reads the recipe, advances the payload, and completes, suspends or fails. |
| Pipeline | Reusable ordered stage definition and success finalizer; each invocation has independent operation state. |

Use typed recipes/payloads per operation family and type-erased callable stages/continuations, not a universal property bag or inheritance hierarchy. A stage may advance immediately if its required data is already available.

## Proposed interfaces

Illustrative signatures; domain result and failure types are established with their operation families.

```cpp
struct Advance {};
struct Awaiting {};
using StageResult = std::variant<Advance, Awaiting, StageFailure>;

template<class Recipe, class Payload>
class StageContext {
public:
    const Recipe& GetRecipe() const;
    Payload& GetPayload();
    LifecycleToken GetToken() const;

    template<class Request, class Resume>
    StageResult Await(Request request, Resume&& continuation);
};

template<class Recipe, class Payload>
using Stage = std::function<StageResult(StageContext<Recipe, Payload>&)>;

template<class Recipe, class Payload, class Result>
class Pipeline {
public:
    using StageType = Stage<Recipe, Payload>;
    using Finalize = std::function<Result(Payload&&)>;

    Pipeline(std::vector<StageType> stages, Finalize finalize);
};

// Move-only; destruction requests cancellation without waiting.
class OperationHandle {
public:
    OperationHandle(OperationHandle&&) noexcept;
    OperationHandle& operator=(OperationHandle&&) noexcept;
    OperationHandle(const OperationHandle&) = delete;
    OperationHandle& operator=(const OperationHandle&) = delete;

    void Cancel() noexcept;
    bool IsActive() const noexcept;
    ~OperationHandle();
};
```

`Await` registers a one-shot continuation before dispatching its typed request. Completion queues a worker resumption with fresh stage context and owned value data; it does not mutate the payload in an engine callback. The continuation may advance, fail or await again. Stage/continuation callables must not retain references to an expired context. Use standard C++20 facilities (`std::function`, `std::variant`, `std::stop_source`/`std::stop_token`) initially; avoid custom ownership abstractions without a demonstrated need.

## Operation outcomes and diagnostics

| Outcome | Behaviour |
| --- | --- |
| Advance | Complete current stage; run next stage or success finalizer. |
| Awaiting | Suspend this invocation; other operations can progress on the worker. |
| StageFailure | Complete the failed stage and terminate the pipeline; return typed failure, failed-stage identity and valid accumulated payload values. Do not run later stages or the success finalizer. |
| Cancelled | Stop further progression; discard obsolete continuations. Native retirement may still be pending. |

Failure preserves genuine partial results, including any effects of a partially applied operation, rather than inventing missing values or adding diagnostic-only state to the payload. Consumer-facing outcomes expose relevant domain data; SkinShaker owns top-level outcome logging. Summarize failure normally and available partial results at debug level, with bounded counts/identifiers rather than full table or catalogue dumps. Internal IronFixer tracing remains module-filtered where needed.

## Lifecycle and execution

```mermaid
flowchart TD
    Start[Start stage] --> Step[Execute / resume on worker]
    Step -->|Advance| Next[Next stage or finalizer]
    Step -->|Awaiting| Wait[Await completion signal]
    Wait -->|Valid token and continuation| Step
    Step -->|StageFailure| Failure[Return typed failure + partial results]
    Step -.->|Cancellation| Cancel[Stop advancing]
    Wait -.->|Cancellation| Cancel
    Cancel --> Retire[Retire outstanding native flights after completion]
```

- SkinShaker owns consumer generations; IronFixer owns operation validity. A superseded operation handle requests cooperative cancellation using a read-only lifecycle token backed by `std::stop_token` as the initial design.
- Move transfers cancellation ownership; move assignment cancels the displaced operation, and a moved-from handle is inert. `IsActive()` describes operation progression, not native job retirement. Cancellation is idempotent and non-blocking; stop callbacks only signal/wake, never perform native work.
- Validate token and current continuation before progression and native side effects; duplicate/late completions cannot advance the pipeline. Cancellation cannot undo an already-started native mutation; report actual outcome and reconcile if needed.
- Native in-flight ownership is separate from payload/operation relevance. Retain source resources, copies, loaders and dependencies until verified completion; retire in the correct order and execution context even if the operation is cancelled. Worker idle time may coordinate retirement.
- Shutdown must drain native work and prevent late callbacks before unloading. Exact engine-affinity and shutdown protocol remain open; see [threads](threads.md) and [lifecycle evidence](refs/entity-assembly-lifecycle.md).

Test confirmed stage progression, suspension/resumption, failures, cancellation, duplicate completion and retirement coordination through a mockable execution boundary, without mocking engine internals. Cache policies and actual resolution routes remain deferred.
