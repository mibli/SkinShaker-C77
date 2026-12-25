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

SDK-independent core implemented in `include/ironfixer/{Pipeline,ExecutionQueue,OperationHandle}.hpp`. Domain result/failure types and native integration remain operation-specific.

```cpp
struct Advance {};
struct Awaiting {};
template<class Failure> struct StageFailure { Failure reason; };
template<class Failure>
using StageResult = std::variant<Advance, Awaiting, StageFailure<Failure>, PipelineError>;

template<class Recipe, class Payload, class Failure>
class StageContext {
public:
    const Recipe& GetRecipe() const noexcept;
    Payload& GetPayload() noexcept;
    LifecycleToken GetToken() const noexcept;

    template<class Value, class Request, class Resume>
    StageResult<Failure> Await(Request&& request, Resume&& continuation);
};

template<class Recipe, class Payload, class Result, class Failure>
class Pipeline {
public:
    using StageType = Stage<Recipe, Payload, Failure>;
    using Finalize = std::function<Result(Payload&&)>;
    using Outcome = std::variant<Result, OperationFailure<Payload, Failure>, Cancelled<Payload>>;
    using Completion = std::function<void(Outcome)>;

    Pipeline(std::vector<StageType> stages, Finalize finalize);
    std::optional<OperationHandle> Start(Recipe recipe, Payload payload,
                                         PostTask worker, Completion completion,
                                         LifecycleToken scope = {}) const;
};

// Move-only; move assignment cancels a displaced operation.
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

`Await<Value>` registers a one-shot continuation before dispatching its typed request callable `(LifecycleToken, completion(Value)) -> bool`. A rejected dispatch becomes a typed pipeline error. Completion queues a worker resumption with fresh stage context and owned value data; it does not mutate the payload in an engine callback. The continuation may advance, fail or await again. Stage/continuation callables must not retain references to an expired context. `ExecutionQueue` supplies a thread-safe, non-inline `PostTask`; its single consumer is either host-driven `RunOne()` or interruptible `Run(stop_token)`. Use standard C++20 facilities (`std::function`, `std::variant`, `std::stop_source`/`std::stop_token`) initially; avoid custom ownership abstractions without a demonstrated need.

For short native value operations, `MakeNativeRequest` adapts an authorized context poster and callable to the same Await contract. It returns `NativeResult<Value>` (owned value or `NativeRequestError`) so missing context is distinguishable from a domain read failure. A stopped operation skips queued native work. The native execution boundary is host-pumped, not a native-job scheduler or completion fence; see [threads](threads.md).

For in-flight native work, use the context-owned `NativeFlightRegistry::RequestFactory` with `MakeFlightRequest<Backing>(poster, submit, poll, capture)`. The worker retains only a weak request capability and value results. Operation cancellation discards relevance, not the registered backing; polling continues independently through the verified completion fence and releases backing before publishing an outcome. The [standalone ResourceFlight adapter](ai/weapon-appearance-evidence.md#native-rf) is runtime-confirmed; dependent copy/package retention and cancellation were also confirmed in RF4–6. `MakeAppearancePackageRequest(factory, poster, AppearanceDefinitionKey)` composes directly with `Await<AppearancePackageResult>`: it retains native backing through the same dependency chain and returns an owned ordered component list or a typed failure. The extracted list has mesh, local placement and binding descriptor values, not live objects or a complete serialized blueprint. [AP](ai/weapon-appearance-evidence.md#native-ap) confirms both named definitions and the typed missing-definition outcome; a pending-job unload fence remains open.

The initial [authored appearance resolution pipeline](resolution.md#authored-resolution-pipeline) now composes these native request adapters with conditional stages for record, provider and exact-definition recipes. Its result distinguishes available candidates from extracted components; failures carry the accumulated value payload. [AR](ai/weapon-appearance-evidence.md#native-ar) confirmed all three routes and the typed partial failure contracts.

## Operation outcomes and diagnostics

| Outcome | Behaviour |
| --- | --- |
| Advance | Complete current stage; run next stage or success finalizer. |
| Awaiting | Suspend this invocation; other operations can progress on the worker. |
| StageFailure | Complete the failed stage and terminate the pipeline; return typed failure, failed-stage identity and valid accumulated payload values. Do not run later stages or the success finalizer. |
| Cancelled | Stop further progression; discard obsolete continuations. Native retirement may still be pending. |

Stage failure preserves genuine partial results, including any effects of a partially applied operation, rather than inventing missing values or adding diagnostic-only state to the payload. Consumer-facing outcomes expose relevant domain data; SkinShaker owns top-level outcome logging. Summarize failure normally and available partial results at debug level, with bounded counts/identifiers rather than full table or catalogue dumps. Internal IronFixer tracing remains module-filtered where needed. A throwing success finalizer may have moved payload fields; report an internal failure, not a successful result.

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

- SkinShaker owns consumer generations; IronFixer owns operation validity. A superseded operation handle requests cooperative cancellation using a read-only lifecycle token backed by `std::stop_token`. Terminal outcomes also invalidate the token: it represents permission to advance, not the reason for completion or a native job cancellation fence.
- An optional parent scope token lets a host cancel all of its operations while each consumer retains its own move-only handle. A scope already stopped at first execution prevents the first stage from running. Operation cancellation and terminal completion do not propagate back to the parent scope.
- Move transfers cancellation ownership; move assignment cancels the displaced operation, and a moved-from handle is inert. `IsActive()` describes operation progression, not native job retirement. Cancellation is idempotent and non-blocking; stop callbacks only signal/wake, never perform native work.
- Validate token and current continuation before progression and native side effects; duplicate/late completions cannot advance the pipeline. Cancellation cannot undo an already-started native mutation; report actual outcome and reconcile if needed.
- Native in-flight ownership is separate from payload/operation relevance. Retain source resources, copies, loaders and dependencies until verified completion; retire in the correct order and execution context even if the operation is cancelled. Worker idle time may coordinate retirement.
- Hosts must keep worker queues accepting work until accepted operations become terminal; closing a queue rejects new posts and is not a native completion fence. Shutdown must drain native work and prevent late callbacks before unloading. Exact engine-affinity and shutdown protocol remain open; see [threads](threads.md) and [lifecycle evidence](refs/entity-assembly-lifecycle.md).

Test confirmed stage progression, suspension/resumption, failures, cancellation, duplicate completion and retirement coordination through a mockable execution boundary, without mocking engine internals. Run the SDK-free IronFixer and SkinShaker GoogleTest suites with `make native-test` (optional, pinned dependency). Cache policies and actual resolution routes remain deferred.
