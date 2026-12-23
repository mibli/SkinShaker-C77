# Manual reconciliation executor (experimental)

This is the operation layer above the value-only weapon model and reconciliation
planner. It does not interpret all appearances, decide which parts to replace,
or enable the legacy engine intervention workers. The caller selects operations
from observed occurrences. For the evidence motivating these operations, see
[addition probes](weapon-appearance-addition-probe.md) and
[lifecycle experiments](weapon-appearance-lifecycle-experiments.md) and
[live executor evidence](weapon-reconciliation-executor-evidence.md). For
definitions and unresolved terminology, see [the model](weapon-appearance-model.md)
and [documentation audit](weapon-appearance-documentation-audit.md).

## Contract

- `executor.capture(context)` captures a ready, attached world or inventory
  weapon, its logical item and parts, and live component descriptors. Native
  mesh hashes and chunk masks are copied as scalars, without float conversion.
  No entity or component handles are retained in a capture.
- `executor.plan(target, donor, choices)` requires the same context and
  observed template, and explicit indices into those particular captures.
  Index is not runtime identity. An occurrence selector comprises class, name,
  CRUID, appearance resource and appearance name, skinning and parent; the
  reported origin fields are not proof of immutable lineage. The target's
  observed record, combined ItemID hash, seed, host, and logical part identity
  multiset must agree at execution time. These observations are not a substitute
  for native ItemID equality; the addition service separately checks that.
- Choices: `{kind="copy",target=...,donor=...}` copies mesh and mesh appearance,
  not bindings, identity, mask or enablement; `{kind="hide-mask",target=...}`
  sets chunkMask to zero and refreshes; `{kind="toggle",target=...,enabled=false}`
  toggles an initialized occurrence; `{kind="add",donor=...}` requests one
  context-specific one-shot addition through the existing explicit probe.
  No automatic name-based replacement or completeness filter is imposed.
  Only uniquely observed, owned skinned mesh occurrences with complete
  selector and state are supported in this initial executor.
- `executor.prepare(plan)` requests only selected mesh resources (including
  original mesh for validation); for addition, select the donor in the plan's
  context first. Retain the
  returned session-local ticket. Resource loading is asynchronous. Do not mix
  independent addition probe preparations while a ticket is pending.
- `executor.arm(plan,ticket)` is optional and only for addition. Draw the target
  first. The world exact-nonpreview experimental gate or the inventory
  exact-preview gate registers a disabled component during natural Reassemble,
  not by inserting it into a populated assembly. Exact-preview requires
  a confirmed inventory baseline, Preview flag and native ItemID equality
  at registration, plus positive puppet-slot identity; it never accepts an
  unknown context. No automatic activation.
- `executor.apply(plan,ticket)` resolves the current selected target again,
  matches full occurrence selectors independently of array order, checks current
  owner and either captured baseline or desired state, and checks loaded mesh
  resources and available look names for copy. It requires the addition probe's
  matching positive AfterAttach observation (world), or registered occurrence
  plus a later positive selected-inventory inspection (inventory), and initialized
  mesh resource before enabling a disabled addition. Already enabled desired
  occurrences with initialized resources are observed unchanged; no toggle is
  issued or claim made about how they became enabled. For a missing addition, it returns
  `needs-assembly`. If a resource is not ready, retry manually. A successfully
  changed native field is not proof of a visibly correct rendered result.
- `executor.summary(planOrReport)` is a compact reporting view. The complete
  report retains per-operation baseline, after-state and native call results.
  An `unconfirmed`, `exception` or assembly change interrupts further writes.
  There is no transactional rollback or removal operation; use a clean save
  for first tests. Suppression and activation remain separate operations from
  registration. An already desired occurrence is reported unchanged.

## Lifecycle and next gates

Keep desired appearance, resource readiness, assembly identity, and applied
state separate. Startup may assemble before the observer is armed. Prior
experiments show manual changes can persist while the same entity is reused,
yet disappear when it reconstructs; none establish that early resource
preloading or forced reassembly is reliable. The old refresh module offers
equipment and preview operations, but accepted calls are not confirmation of
new assembly. This executor neither calls those operations nor forces
Reassemble.

For the first test use live target/donor captures, prepare while the donor is
held, select the target, arm the addition (if requested), let a normal inventory
unequip/reequip produce the next assembly, then apply manually. Compare before
and after observations and visual result in both contexts independently.
An inventory duplicate is not equivalent to a world occurrence. Persistent
desired appearances, startup resource scheduling, automatic reapplication,
and forced reassembly are subsequent gates. No DLL, addresses,
debugger, or changes to the saved schema are involved.


## Desired intent and fresh assembly binding

The APIs below are session-local and caller-driven. Neither binding nor
inspection installs an intervention worker. Keep the existing lifecycle
observer running as needed; it provides callback and periodic context
observations, not complete coverage or authorization to mutate.

- `executor.intent(plan)` stores the selected occurrence recipes and desired
  mesh/material/mask/enabled state from a valid plan. It retains native scalar
  values but no live component handles and is not a serialized save format.
- `executor.bind(intent, capture, options)` checks the freshly captured
  target, then reports per-occurrence readiness (ready, unchanged,
  needs-assembly, state-drift, ambiguous-or-unavailable). It does not write.
  A binding pins the new plan to that entity and strict current logical identity.
  It never silently adopts new baseline visual fields or matches solely by
  name; it blocks drift and ambiguous selection. Rebind again on reconstruction.
- By default a changed item/part identity blocks binding. The separately
  selected option `{allowPreviewReceiverHashChange=true}` allows only the
  observed inventory Receiver combined-hash difference when exactly one
  Receiver mirrors the root record and seed, all other part identities and
  root/host/template/context agree. The report labels this
  explicit-preview-receiver-hash-change; no native ID equivalence is implied.
  The subsequent apply still uses the full fresh identity, including the
  newly observed Receiver hash. World bindings do not allow this exception.
- `executor.ticketFor(boundPlan, originalTicket)` reuses loaded resource
  tokens within the original plan lineage. Resource readiness is still
  checked on use. It does not rearm the one-shot native addition service.
  If a new assembly needs another addition after the prior probe was consumed,
  prepare again with the selected donor in the appropriate context.
- To test: prepare the original plan while the donor is selected; form its
  intent; select the target and bind; transfer the ticket; arm explicitly
  if the binding requires addition; permit natural reconstruction; capture
  and bind again; transfer the original ticket and apply. If the inventory
  Receiver hash changes, inspect the difference before explicitly opting in
  to the narrow binding exception. An already-enabled and initialized
  desired addition requires no activation. Both contexts share the one-shot
  native probe; perform addition experiments sequentially.
- Current live evidence validates manual world and inventory operations
  separately; the exact-preview gate, donor preparation directly from the
  puppet, and intent binding path still require in-game validation. The
  separate photo-mode puppet and other previews are candidate construction
  contexts, not supported targets. A weapon callback without a positively
  supported host association must not be interpreted as permission to write.
  Existing observation coverage is deliberately retained for further discovery.

No default engine-intervention switch is changed. No disk persistence,
automatic retry/rearm, startup preload policy or forced-reassembly capability
is included in this stage.
