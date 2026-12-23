-- Explicit, session-only reconciliation. No callbacks installed here, no
-- equipment refresh, saved preferences, or shared resource writes.
-- The caller owns captures, plans and resource tickets. Native integers are
-- copied from live components; never reconstructed through Lua doubles.
return function(V, M, probe, ports)
    local E = {}
    ports = ports or {}
    local function value(f)
        if type(f) == "table" then
            return V.value(f)
        end
    end
    local function key(f)
        local v = value(f)
        return type(v) == "table" and v.key or nil
    end
    local function label(f)
        local v = value(f)
        return type(v) == "table" and v.label or nil
    end
    local function named(f)
        local v = label(f)
        return v and v ~= "" and v ~= "None" and key(f)
    end
    local function fail(reason)
        return { status = "blocked", reason = reason }
    end
    local function dense(t)
        if type(t) ~= "table" or #t > 128 then
            return false
        end
        for k in pairs(t) do
            if type(k) ~= "number" or k % 1 ~= 0 or k < 1 or k > #t then
                return false
            end
        end
        for i = 1, #t do
            if t[i] == nil then
                return false
            end
        end
        return true
    end
    local function resolve(context)
        if ports.resolve then
            return ports.resolve(context)
        end
        if context == "world" then
            local p = Game.GetPlayer()
            return p and p:GetWeaponRight(), p
        end
        if context == "inventory" then
            local p = Game.GetPlayerSystem():GetInventoryPuppet()
            return p and Game.GetTransactionSystem()
                :GetItemInSlot(p, TweakDBID.new("AttachmentSlots.WeaponRight")),
                p
        end
    end
    local function identity(s, previewReceiver)
        if not s or s.status ~= "observed" or value(s.attached) ~= true then
            return
        end
        local item = value(s.item) or {}
        local i = {
            context = s.context,
            host = value(s.hostEntityID),
            record = key(item.record),
            item = value(item.combinedHash),
            seed = value(item.rngSeed),
            template = value(s.template),
        }
        if
            (i.context ~= "world" and i.context ~= "inventory")
            or not value(s.entityID)
            or value(s.entityID) == "0"
            or not value(s.hostEntityID)
            or value(s.hostEntityID) == "0"
            or not i.record
            or i.record == "0:0"
            or not i.item
            or i.item == "0"
            or not i.seed
            or not i.template
            or i.template == "0"
        then
            return
        end
        local logical = value(s.logicalItem) or {}
        local parts = value(logical.parts)
        if not dense(parts) or #parts == 0 then
            return
        end
        i.parts = {}
        local receiverCount = 0
        if previewReceiver and i.context ~= "inventory" then
            return
        end
        for _, f in ipairs(parts) do
            local p = value(f) or {}
            local id = value(p.item) or {}
            local row = {
                slot = key(p.slot),
                record = key(id.record),
                item = value(id.combinedHash),
                seed = value(id.rngSeed),
            }
            if not row.slot or not row.record or not row.item or not row.seed then
                return
            end
            if previewReceiver and label(p.slot) == "AttachmentSlots.Receiver" then
                -- Explicit rebind exception only for the preview Receiver mirroring
                -- the root record and seed. Not a claim that the native IDs are equal.
                if row.record ~= i.record or row.seed ~= i.seed then
                    return
                end
                receiverCount = receiverCount + 1
                row.item = "preview-receiver-hash-not-compared"
            end
            i.parts[#i.parts + 1] = V.format(row)
        end
        if previewReceiver and receiverCount ~= 1 then
            return
        end
        table.sort(i.parts)
        return V.format(i), i
    end
    local function selector(d)
        if
            type(d) ~= "table"
            or label(d.class) ~= "entSkinnedMeshComponent"
            or not named(d.name)
            or not named(d.skinning)
            or not named(d.parent)
            or not named(d.appearanceName)
            or not value(d.cruid)
            or value(d.cruid) == "0"
            or not value(d.appearanceResource)
            or value(d.appearanceResource) == "0"
        then
            return
        end
        return V.format({
            name = key(d.name),
            class = key(d.class),
            cruid = value(d.cruid),
            provider = value(d.appearanceResource),
            appearance = key(d.appearanceName),
            skin = key(d.skinning),
            parent = key(d.parent),
        })
    end
    local function state(d)
        local mesh = value(d.mesh)
        local look = label(d.meshAppearance)
        local mask = value(d.chunkMask)
        local enabled = value(d.enabled)
        if
            not mesh
            or mesh == "0"
            or not named(d.meshAppearance)
            or not mask
            or type(enabled) ~= "boolean"
        then
            return
        end
        return {
            mesh = mesh,
            look = look,
            lookKey = key(d.meshAppearance),
            mask = mask,
            enabled = enabled,
        }
    end
    local function same(a, b)
        return a and b and V.format(a) == V.format(b)
    end
    local function live(context)
        local w, h = resolve(context)
        if not w or not h then
            return
        end
        local snap = M.entity(w, context, false, h)
        local id = identity(snap)
        if not id then
            return
        end
        return w, snap, id
    end
    function E.capture(context)
        local ok, result = pcall(function()
            local w, s, id = live(context)
            if not w then
                return fail("context-not-ready")
            end
            local raw, rows = {}, value(s.components)
            if not dense(rows) then
                return fail("components-unavailable")
            end
            local cs = w:GetComponents()
            -- Same enumeration is not assumed across captures. Raw scalars are
            -- retained only when the entire descriptor at that index still agrees.
            for n, c in ipairs(cs) do
                local d = value(rows[n])
                if d and selector(d) and same(d, M.component(c)) then
                    raw[n] = { mesh = c.mesh.hash, mask = c.chunkMask }
                end
            end
            return { status = "captured", snapshot = s, raw = raw }
        end)
        return ok and result or fail(tostring(result))
    end
    local function occurrence(c, n)
        if type(n) ~= "number" or n % 1 ~= 0 or n < 1 then
            return
        end
        local s = c and c.snapshot
        local ds = s and value(s.components)
        local d = ds and value(ds[n])
        local raw = c and c.raw and c.raw[n]
        local sel = selector(d)
        local st = state(d or {})
        if
            not sel
            or not st
            or not raw
            or V.uint(raw.mesh) ~= st.mesh
            or V.uint(raw.mask) ~= st.mask
            or value(d.owner) ~= value(s.entityID)
        then
            return
        end
        local matches = 0
        for _, f in ipairs(ds) do
            if selector(value(f)) == sel then
                matches = matches + 1
            end
        end
        if matches ~= 1 then
            return
        end
        return {
            selector = sel,
            state = st,
            raw = raw,
            name = label(d.name),
            index = n,
            descriptor = d,
        }
    end
    local function copy(t)
        local r = {}
        for k, v in pairs(t) do
            r[k] = v
        end
        return r
    end
    -- Explicit indices address selections in the supplied snapshots only.
    -- No automatic pairing of unmatched/ambiguous assets by name or role.
    function E.plan(target, donor, choices)
        local a, ai = identity(target and target.snapshot)
        local b, bi = identity(donor and donor.snapshot)
        if
            not a
            or not b
            or ai.context ~= bi.context
            or ai.template ~= bi.template
            or not dense(choices)
            or #choices == 0
        then
            return fail("invalid-snapshots-or-selection")
        end
        local p = {
            status = "planned",
            context = ai.context,
            target = a,
            donor = b,
            targetIdentity = ai,
            donorIdentity = bi,
            targetPreviewReceiver = identity(target.snapshot, true),
            ops = {},
            issues = {},
        }
        local seen, addCount = {}, 0
        for choiceIndex, spec in ipairs(choices) do
            local kind = type(spec) == "table" and spec.kind
            local x = type(spec) == "table" and occurrence(target, spec.target)
            local y = type(spec) == "table" and occurrence(donor, spec.donor)
            local op
            if kind == "copy" and x and y then
                local wanted = copy(x.state)
                wanted.mesh = y.state.mesh
                wanted.look = y.state.look
                wanted.lookKey = y.state.lookKey
                op =
                    { kind = kind, target = x, donor = y, wanted = wanted, nativeMesh = y.raw.mesh }
            elseif kind == "hide-mask" and x then
                local wanted = copy(x.state)
                wanted.mask = "0"
                op = { kind = kind, target = x, wanted = wanted, nativeMask = 0 }
            elseif kind == "toggle" and x and type(spec.enabled) == "boolean" then
                local wanted = copy(x.state)
                wanted.enabled = spec.enabled
                op = { kind = kind, target = x, wanted = wanted }
            elseif kind == "add" and y and y.state.enabled == true then
                addCount = addCount + 1
                op = { kind = kind, target = y, donor = y, wanted = copy(y.state) }
            end
            if not op then
                p.issues[#p.issues + 1] = "invalid-or-ambiguous-operation:" .. tostring(choiceIndex)
            elseif seen[op.target.selector] then
                p.issues[#p.issues + 1] = "duplicate-target:" .. op.target.name
            else
                seen[op.target.selector] = true
                p.ops[#p.ops + 1] = op
            end
        end
        if addCount > 1 then
            p.issues[#p.issues + 1] = "one-addition-per-probe"
        end
        if #p.issues > 0 then
            p.status = "blocked"
        end
        return p
    end
    local function find(w, s, op)
        local found, count, nameMatches, idMatches = nil, 0, 0, 0
        local cs = w:GetComponents()
        for _, c in ipairs(cs) do
            local d = M.component(c)
            if op.kind == "add" then
                if key(d.name) == key(op.target.descriptor.name) then
                    nameMatches = nameMatches + 1
                end
                if value(d.cruid) == value(op.target.descriptor.cruid) then
                    idMatches = idMatches + 1
                end
            end
            if selector(d) == op.target.selector then
                count = count + 1
                if value(d.owner) == value(s.entityID) then
                    found = { component = c, descriptor = d, state = state(d) }
                end
            end
        end
        if op.kind == "add" and (nameMatches ~= count or idMatches ~= count) then
            return nil, "ambiguous-or-unowned"
        end
        if count == 0 then
            return nil, "missing"
        end
        if count ~= 1 or not found or not found.state then
            return nil, "ambiguous-or-unowned"
        end
        return found
    end
    -- A desired recipe is independent of the current assembly. It retains
    -- captured native scalars, never entity/component handles. It does not
    -- automatically authorize a new target or perform native operations.
    local function clone(v)
        if type(v) ~= "table" then
            return v
        end
        local out = {}
        for k, x in pairs(v) do
            out[k] = clone(x)
        end
        return out
    end
    function E.intent(p)
        if not p or p.status ~= "planned" then
            return fail("plan-unavailable")
        end
        local recipe = clone(p)
        recipe.sourcePlan = nil
        return { status = "intent", recipe = recipe, sourcePlan = p.sourcePlan or p }
    end
    -- Bind only to a freshly observed assembly. The narrow inventory receiver
    -- exception requires explicit authorization and preserves every other ID.
    -- Rebinding never changes desired state or adopts an arbitrary new baseline.
    function E.bind(intent, capture, options)
        if
            not intent
            or intent.status ~= "intent"
            or not capture
            or capture.status ~= "captured"
        then
            return fail("intent-or-capture-unavailable")
        end
        local root = intent.recipe
        local actual, detail = identity(capture.snapshot)
        if not actual then
            return fail("target-identity-unavailable")
        end
        local binding = "exact-observation"
        if actual ~= root.target then
            if
                not (
                    options
                    and options.allowPreviewReceiverHashChange == true
                    and root.targetPreviewReceiver
                    and identity(capture.snapshot, true) == root.targetPreviewReceiver
                )
            then
                return fail("target-identity-changed")
            end
            binding = "explicit-preview-receiver-hash-change"
        end
        local p = clone(root)
        p.sourcePlan = intent.sourcePlan
        p.target = actual
        p.targetIdentity = detail
        p.boundEntity = value(capture.snapshot.entityID)
        p.binding = binding
        p.readiness = {}
        for _, op in ipairs(p.ops) do
            local matches, names, ids, selected = 0, 0, 0, nil
            for n, row in ipairs(value(capture.snapshot.components) or {}) do
                local d = value(row)
                if d then
                    if key(d.name) == key(op.target.descriptor.name) then
                        names = names + 1
                    end
                    if value(d.cruid) == value(op.target.descriptor.cruid) then
                        ids = ids + 1
                    end
                    if selector(d) == op.target.selector then
                        matches = matches + 1
                        selected = n
                    end
                end
            end
            local st
            if matches == 1 then
                local x = occurrence(capture, selected)
                st = x and x.state
            end
            local status
            if op.kind == "add" and matches == 0 and names == 0 and ids == 0 then
                status = "needs-assembly"
            elseif matches ~= 1 or not st or (op.kind == "add" and (names ~= 1 or ids ~= 1)) then
                status = "ambiguous-or-unavailable"
            elseif same(st, op.wanted) then
                status = "unchanged"
            else
                local baseline = copy(op.target.state)
                if op.kind == "add" then
                    baseline.enabled = false
                end
                status = same(st, baseline) and "ready" or "state-drift"
            end
            p.readiness[#p.readiness + 1] =
                { kind = op.kind, name = op.target.name, status = status, index = selected }
            if status == "ambiguous-or-unavailable" or status == "state-drift" then
                p.issues[#p.issues + 1] = status .. ":" .. op.target.name
            end
        end
        if #p.issues > 0 then
            p.status = "blocked"
        end
        return p
    end
    -- Reuse resource leases only within the exact original selection lineage.
    -- The native probe remains one-shot: a consumed addition is not rearmed.
    function E.ticketFor(p, t)
        if
            not p
            or p.status ~= "planned"
            or not t
            or t.status ~= "prepared"
            or not t.plan
            or (p.sourcePlan or p) ~= (t.plan.sourcePlan or t.plan)
        then
            return fail("ticket-lineage-mismatch")
        end
        return { status = "prepared", plan = p, resources = t.resources, addition = t.addition }
    end
    -- Load only requested resources, from captured native hashes. Tokens live
    -- on the caller's ticket, not on the value-only selection/report.
    function E.prepare(p)
        if not p or p.status ~= "planned" then
            return fail("plan-unavailable")
        end
        local ok, t = pcall(function()
            local ticket = { status = "prepared", plan = p, resources = {} }
            for _, op in ipairs(p.ops) do
                if op.kind == "copy" and not same(op.target.state, op.wanted) then
                    local function load(hash, raw)
                        if not ticket.resources[hash] then
                            if ports.load then
                                ticket.resources[hash] = ports.load(raw)
                            else
                                ticket.resources[hash] = Game.GetResourceDepot():LoadResource(raw)
                            end
                        end
                    end
                    load(op.wanted.mesh, op.nativeMesh)
                    load(op.target.state.mesh, op.target.raw.mesh)
                elseif op.kind == "add" then
                    local w, s, id = live(p.context)
                    if id ~= p.donor then
                        return fail("draw-selected-donor-before-preparing-addition")
                    end
                    local c = find(w, s, op)
                    if not c or not same(c.state, op.donor.state) then
                        return fail("donor-occurrence-changed")
                    end
                    local status, tokens = probe.prepare(op.donor.name, p.context)
                    if status ~= "prepared" then
                        return fail(status)
                    end
                    ticket.addition = tokens
                end
            end
            return ticket
        end)
        return ok and t or fail(tostring(t))
    end
    local function ready(t, hash)
        local ok, result = pcall(function()
            if not t or not t:IsLoaded() or t:IsFailed() or V.uint(t:GetHash()) ~= hash then
                return
            end
            return t:GetResource()
        end)
        return ok and result or nil
    end
    local function lookExists(resource, look)
        local ok, result = pcall(function()
            for _, a in ipairs(resource.appearances) do
                if V.name(a.name).label == look then
                    return true
                end
            end
            return false
        end)
        return ok and result == true
    end
    function E.arm(p, t)
        if not p or p.status ~= "planned" or not t or t.plan ~= p or not t.addition then
            return fail("addition-ticket-unavailable")
        end
        local ok, result = pcall(function()
            local w, s, id = live(p.context)
            if id ~= p.target or (p.boundEntity and value(s.entityID) ~= p.boundEntity) then
                return fail("draw-selected-target")
            end
            for _, op in ipairs(p.ops) do
                if op.kind == "add" then
                    local c, why = find(w, s, op)
                    if c or why ~= "missing" then
                        return fail("addition-already-present-or-ambiguous")
                    end
                end
            end
            local status = probe.arm(
                t.addition,
                p.context == "inventory" and "exact-preview" or "exact-nonpreview"
            )
            return { status = status }
        end)
        return ok and result or fail(tostring(result))
    end
    local function readyComponent(c)
        local ok, b = pcall(function()
            return c.meshResource ~= nil
        end)
        return ok and b
    end
    local function mutation(c, kind, wanted, raw, events)
        local function step(name, fn)
            local ok, r = pcall(fn)
            events[#events + 1] = {
                call = name,
                returned = ok and tostring(r) or "exception",
                accepted = ok and r ~= false,
            }
            return ok and r ~= false
        end
        if kind == "copy" then
            local current = state(M.component(c))
            if current.mesh ~= wanted.mesh then
                if current.look ~= "default" then
                    if
                        not step("normalize", function()
                            return c:ChangeAppearance(CName.new("default"), true)
                        end)
                    then
                        return
                    end
                    current = state(M.component(c))
                    if not current or current.look ~= "default" then
                        return
                    end
                end
                if
                    not step("resource", function()
                        return c:ChangeResource(raw, true)
                    end)
                then
                    return
                end
            end
            current = state(M.component(c))
            if
                current
                and current.mesh == wanted.mesh
                and readyComponent(c)
                and current.look ~= wanted.look
            then
                step("appearance", function()
                    return c:ChangeAppearance(CName.new(wanted.look), true)
                end)
            end
        elseif kind == "hide-mask" then
            if step("mask", function()
                c.chunkMask = raw
            end) then
                step("refresh", function()
                    return c:RefreshAppearance()
                end)
            end
        else
            step("toggle", function()
                return c:Toggle(wanted.enabled)
            end)
        end
    end
    function E.apply(p, t)
        local report = { status = "observed", operations = {} }
        if not p or p.status ~= "planned" or not t or t.plan ~= p or t.status ~= "prepared" then
            return fail("plan-or-ticket-unavailable")
        end
        for _, op in ipairs(p.ops) do
            local r = { kind = op.kind, name = op.target.name, events = {} }
            report.operations[#report.operations + 1] = r
            local ok, err = pcall(function()
                local w, s, id = live(p.context)
                if id ~= p.target or (p.boundEntity and value(s.entityID) ~= p.boundEntity) then
                    r.status = "target-changed"
                    return
                end
                r.entity = value(s.entityID)
                local found, why = find(w, s, op)
                if not found then
                    r.status = op.kind == "add" and why == "missing" and "needs-assembly" or why
                    return
                end
                r.before = found.state
                if same(found.state, op.wanted) then
                    if op.kind == "add" and not readyComponent(found.component) then
                        r.status = "component-resource-unavailable"
                        return
                    end
                    -- A desired but already enabled occurrence may have been supplied by
                    -- the engine. Observe it, do not toggle or claim we initialized it.
                    r.status = "unchanged"
                    return
                end
                local base = copy(op.target.state)
                if op.kind == "add" then
                    base.enabled = false
                end
                if not same(found.state, base) then
                    r.status = "state-drift"
                    return
                end
                if not readyComponent(found.component) then
                    r.status = "component-resource-unavailable"
                    return
                end
                if
                    op.kind == "add"
                    and not probe.confirmed(
                        t.addition,
                        r.entity,
                        op.target.name,
                        value(op.target.descriptor.cruid),
                        p.context
                    )
                then
                    r.status = "addition-attach-unconfirmed"
                    return
                end
                if op.kind == "hide-mask" and not found.state.enabled then
                    r.status = "component-disabled"
                    return
                end
                if op.kind == "copy" then
                    if found.state.enabled ~= true then
                        r.status = "component-disabled"
                        return
                    end
                    local target = ready(t.resources[op.wanted.mesh], op.wanted.mesh)
                    local original = ready(t.resources[base.mesh], base.mesh)
                    if not target or not original then
                        r.status = "waiting-resource"
                        return
                    end
                    if
                        not lookExists(target, op.wanted.look)
                        or not lookExists(original, base.look)
                        or (base.mesh ~= op.wanted.mesh and not lookExists(original, "default"))
                    then
                        r.status = "appearance-unavailable"
                        return
                    end
                end
                mutation(
                    found.component,
                    op.kind,
                    op.wanted,
                    op.nativeMesh or op.nativeMask,
                    r.events
                )
                local again, ss, current = live(p.context)
                if current ~= p.target or value(ss.entityID) ~= r.entity then
                    r.status = "assembly-changed-during-operation"
                    return
                end
                local after = find(again, ss, op)
                r.after = after and after.state
                local verified = same(r.after, op.wanted)
                for _, e in ipairs(r.events) do
                    if not e.accepted then
                        verified = false
                    end
                end
                r.status = verified and "applied" or "unconfirmed"
                -- Do not attempt blind recovery of a partially mutated component.
                -- The report keeps the baseline and actual state for investigation.
            end)
            if not ok then
                r.status = "exception"
                r.error = tostring(err)
            end
            if r.status ~= "applied" and r.status ~= "unchanged" then
                report.status = "partial"
            end
            -- Unconfirmed native writes invalidate further edits in this invocation.
            if
                r.status == "unconfirmed"
                or r.status == "exception"
                or r.status == "assembly-changed-during-operation"
            then
                break
            end
        end
        return report
    end
    function E.summary(p)
        local lines = {
            "Executor: "
                .. tostring(p.status)
                .. (p.reason and " | " .. p.reason or "")
                .. (p.binding and " | " .. p.binding .. " | entity=" .. p.boundEntity or ""),
        }
        for _, r in ipairs(p.readiness or {}) do
            lines[#lines + 1] = "bind | "
                .. r.kind
                .. " | "
                .. r.name
                .. " | "
                .. r.status
                .. " | #"
                .. tostring(r.index or "-")
        end
        for _, issue in ipairs(p.issues or {}) do
            lines[#lines + 1] = "blocked | " .. issue
        end
        for _, op in ipairs(p.ops or {}) do
            lines[#lines + 1] = op.kind
                .. " | "
                .. op.target.name
                .. " -> "
                .. op.wanted.mesh
                .. "/"
                .. op.wanted.look
                .. " | mask="
                .. op.wanted.mask
                .. " | enabled="
                .. tostring(op.wanted.enabled)
        end
        for _, r in ipairs(p.operations or {}) do
            lines[#lines + 1] = r.kind
                .. " | "
                .. r.name
                .. " | "
                .. tostring(r.status)
                .. " | entity="
                .. tostring(r.entity or "-")
                .. (r.error and " | " .. r.error or "")
        end
        return table.concat(lines, "\n")
    end
    return E
end
