-- IronFixer: stateless component appearance operations. Never changes inventory,
-- item IDs, entity ownership, TweakDB or saved preferences.
local Iron = {}

function Iron.name(value)
    if type(value) == "string" then
        return value
    end
    if not value then
        return ""
    end
    local ok, name = pcall(function()
        return value.value
    end)
    if ok and type(name) == "string" and name ~= "" then
        return name
    end
    return tostring(value):match("%[%[%s*(.-)%s*%-%-%]%]") or ""
end

function Iron.hash(value)
    if value == nil then
        return nil
    end
    local key = tostring(value):gsub("[Uu][Ll][Ll]$", "")
    if key == "0" or not key:match("^%d+$") then
        return nil
    end
    return key
end

-- Discover actual rendered item entities, not compiled assembly parts.
-- Transient references belong to the caller. Never retain this result across
-- a redraw; a missing child object is normal for merged attachment meshes.
-- Ports are optional, injected for offline tests or custom render contexts.
function Iron.renderedParts(root, ports)
    ports = ports or {}
    local slots = ports.slots
        or function(item)
            return IronFixerRenderedParts.UsedSlots(item)
        end
    local childAt = ports.childAt
        or function(item, slot)
            return Game.GetTransactionSystem():GetItemInSlot(item, slot)
        end
    local identity = ports.identity
        or function(item)
            return Iron.hash(item:GetEntityID().hash)
        end
    local attached = ports.attached or function(item)
        return item:IsAttached()
    end
    local report = { parts = {}, unresolved = 0, failed = 0, truncated = false, lookups = 0 }
    local seen, queue = {}, {}
    local function add(item, parent, slot, depth)
        local ok, ready = pcall(attached, item)
        if not ok then
            report.failed = report.failed + 1
            return
        end
        if not ready then
            report.unresolved = report.unresolved + 1
            return
        end
        local hasID, id = pcall(identity, item)
        if not hasID or not id then
            report.failed = report.failed + 1
            return
        end
        if seen[id] then
            return
        end
        if #queue >= 32 then
            report.truncated = true
            return
        end
        seen[id] = true
        local row = { entity = item, entityKey = id, parent = parent, slot = slot, depth = depth }
        queue[#queue + 1] = row
        report.parts[#report.parts + 1] = row
    end
    if not root then
        return report
    end
    add(root, nil, nil, 0)
    local index = 1
    while index <= #queue and not report.truncated do
        local row = queue[index]
        local ok, used = pcall(slots, row.entity)
        if not ok or type(used) ~= "table" then
            report.failed = report.failed + 1
        else
            for _, slot in ipairs(used) do
                if report.lookups >= 128 then
                    report.truncated = true
                    break
                end
                report.lookups = report.lookups + 1
                local found, child = pcall(childAt, row.entity, slot)
                if not found then
                    report.failed = report.failed + 1
                elseif not child then
                    report.unresolved = report.unresolved + 1
                else
                    add(child, row.entity, slot, row.depth + 1)
                end
                if report.truncated then
                    break
                end
            end
        end
        index = index + 1
    end
    return report
end

function Iron.describe(component, allowUnknownAppearance)
    local ok, hash, rawAppearance = pcall(function()
        return component.mesh.hash, component.meshAppearance
    end)
    if not ok or not Iron.hash(hash) or not rawAppearance then
        return nil
    end
    local appearance = Iron.name(rawAppearance)
    -- A generated CName may have no text. Applying an explicit mesh rule
    -- remains safe; capturing a value-only baseline still requires a name.
    if appearance == "None" or (appearance == "" and not allowUnknownAppearance) then
        return nil
    end
    local named, name = pcall(function()
        return Iron.name(component:GetName())
    end)
    return { hash = Iron.hash(hash), name = named and name or "", appearance = appearance }
end

local function matches(rule, d)
    return rule.hash == d.hash and (not rule.name or rule.name == d.name)
end

-- Rules are value-only tables: { hash="decimal uint64", name=optional, appearance="..." }.
-- An absent name is an explicit opt-in to affect every component of that mesh.
local function plan(entity, recipe)
    if not entity or not entity:IsAttached() then
        return nil, "entity-not-ready"
    end
    if type(recipe) ~= "table" or #recipe == 0 then
        return nil, "empty-recipe"
    end
    for _, r in ipairs(recipe) do
        if
            type(r.hash) ~= "string"
            or not Iron.hash(r.hash)
            or type(r.appearance) ~= "string"
            or r.appearance == ""
            or r.appearance == "None"
            or (r.name ~= nil and (type(r.name) ~= "string" or r.name == ""))
        then
            return nil, "invalid-rule"
        end
    end
    local targets = {}
    for _, c in ipairs(entity:GetComponents()) do
        local d = Iron.describe(c, true)
        if d then
            local desired
            for _, rule in ipairs(recipe) do
                if matches(rule, d) then
                    if desired and desired ~= rule.appearance then
                        return nil, "conflicting-rules"
                    end
                    desired = rule.appearance
                end
            end
            if desired then
                targets[#targets + 1] = { component = c, descriptor = d, desired = desired }
            end
        end
    end
    if #targets == 0 then
        return nil, "no-matching-components"
    end
    return targets
end

-- Exact per-component capture; no native handles are retained in the recipe.
-- Ambiguous duplicates are rejected, rather than restoring an incorrect look.
function Iron.capture(entity, filter)
    local seen, result = {}, {}
    if not entity or not entity:IsAttached() then
        return nil, "entity-not-ready"
    end
    for _, c in ipairs(entity:GetComponents()) do
        local d = Iron.describe(c)
        if d and d.name ~= "" and (not filter or filter(d)) then
            local key = d.hash .. "\t" .. d.name
            if seen[key] and seen[key] ~= d.appearance then
                return nil, "ambiguous-component"
            end
            if not seen[key] then
                result[#result + 1] = d
                seen[key] = d.appearance
            end
        end
    end
    if #result == 0 then
        return nil, "no-matching-components"
    end
    return result
end

-- Apply a finish to a component already selected by the caller's exact matcher.
-- The result reports the native call's return value, not a visual guarantee.
function Iron.applyComponent(component, appearance, options)
    options = options or {}
    if type(appearance) ~= "string" or appearance == "" or appearance == "None" then
        return "invalid-appearance"
    end
    local ok, result = pcall(function()
        local same = Iron.name(component.meshAppearance) == appearance
        if same and not options.force then
            return "unchanged"
        end
        -- Reset the destination bank, not the currently selected appearance.
        -- A newly assigned mesh (e.g. a decal clone) may not be readable yet;
        -- retain the original native application path in that case.
        local readable, appearances = pcall(function()
            return component.meshResource.appearances
        end)
        local destination
        if readable and type(appearances) == "table" then
            for _, candidate in ipairs(appearances) do
                if Iron.name(candidate.name) == appearance then
                    destination = candidate
                    break
                end
            end
        end
        if destination then
            meshMeshAppearance.ResetMaterialCache(destination)
        elseif same then
            component:ResetMaterialCache()
        end
        return component:ChangeAppearance(CName.new(appearance), options.wait ~= false) == true
                and "changed"
            or "change-rejected"
    end)
    return ok and result or "change-rejected"
end

-- Cache resource appearance names, not weapons or rendered component handles.
-- Each caller owns its bank and can discard pending tokens on session change.
function Iron.newAppearanceBank(load, limit)
    limit = limit or 256
    local entries, count, sequence = {}, 0, 0
    local bank = {}
    function bank.reset()
        entries, count, sequence = {}, 0, 0
    end
    function bank.names(hash)
        local key = Iron.hash(hash)
        if not key then
            return nil
        end
        sequence = sequence + 1
        local entry = entries[key]
        if not entry then
            if count >= limit then
                local oldest, age
                for k, e in pairs(entries) do
                    if not e.token and (not age or e.used < age) then
                        oldest, age = k, e.used
                    end
                end
                if not oldest then
                    return nil
                end
                entries[oldest], count = nil, count - 1
            end
            local token = load(hash)
            entry = { token = token, used = sequence }
            if not token then
                entry.names = {}
            end
            entries[key], count = entry, count + 1
        end
        entry.used = sequence
        if entry.token then
            if entry.token:IsLoaded() then
                local resource, names = entry.token:GetResource(), {}
                if resource then
                    for _, a in ipairs(resource.appearances or {}) do
                        local name = Iron.name(a.name)
                        if name ~= "" and name ~= "None" then
                            names[name] = true
                        end
                    end
                end
                entry.names, entry.token = names, nil
            elseif entry.token:IsFailed() then
                entry.names, entry.token = {}, nil
            end
        end
        return entry.names
    end
    return bank
end

-- Reconcile an exact donor key -> appearance map with a rendered entity.
-- The supplied matcher defines the eligible component set (e.g. excludes attachments).
-- Only appearances confirmed by the mesh resource are ever requested.
function Iron.reconcileMap(entity, map, bank, keyFor, change)
    local report =
        { compatible = 0, pending = false, changed = 0, unchanged = 0, failed = 0, rejected = {} }
    if not entity or not entity:IsAttached() or type(map) ~= "table" then
        return report
    end
    for _, component in ipairs(entity:GetComponents()) do
        local key = keyFor(component)
        local target = key and map[key]
        if target then
            local names = bank.names(component.mesh.hash)
            if not names then
                report.pending = true
            elseif names[target] then
                report.compatible = report.compatible + 1
                if change then
                    local result = Iron.applyComponent(component, target)
                    if result == "changed" then
                        report.changed = report.changed + 1
                    elseif result == "unchanged" then
                        report.unchanged = report.unchanged + 1
                    else
                        report.failed = report.failed + 1
                        report.rejected[#report.rejected + 1] = { key = key, appearance = target }
                    end
                end
            end
        end
    end
    return report
end

-- Set only existing mesh appearances, never mutate shared mesh/material arrays.
-- force=true is explicitly for refreshing an already selected material bank.
-- Normal repeated reconciliation is a no-op, not a material cache flush.
function Iron.apply(entity, recipe, options)
    options = options or {}
    local targets, reason = plan(entity, recipe)
    local report =
        { status = reason or "applied", matched = 0, changed = 0, unchanged = 0, failed = 0 }
    if not targets then
        return report
    end
    report.matched = #targets
    for _, t in ipairs(targets) do
        local result = Iron.applyComponent(t.component, t.desired, options)
        if result == "unchanged" then
            report.unchanged = report.unchanged + 1
        elseif result == "changed" then
            report.changed = report.changed + 1
        else
            report.failed = report.failed + 1
        end
    end
    if report.failed > 0 then
        report.status = "change-rejected"
    end
    return report
end

-- Restore caller-owned value-only snapshots. Refuse to overwrite third-party
-- changes: a component must still show the last requested finish (or baseline).
function Iron.restore(entity, baseline, applied)
    if type(baseline) ~= "table" or type(applied) ~= "table" then
        return { status = "missing-snapshot", matched = 0, changed = 0, failed = 0 }
    end
    local targets, reason = plan(entity, baseline)
    if not targets then
        return { status = reason, matched = 0, changed = 0, failed = 0 }
    end
    local safe = {}
    for _, t in ipairs(targets) do
        local d = t.descriptor
        local desired
        for _, r in ipairs(applied) do
            if matches(r, d) then
                if desired and desired ~= r.appearance then
                    return { status = "conflicting-rules", matched = 0, changed = 0, failed = 0 }
                end
                desired = r.appearance
            end
        end
        if not desired or (d.appearance ~= desired and d.appearance ~= t.desired) then
            return { status = "external-change", matched = 0, changed = 0, failed = 0 }
        end
        safe[#safe + 1] = { hash = d.hash, name = d.name, appearance = t.desired }
    end
    return Iron.apply(entity, safe)
end

-- Match exact native preview IDs; optionally use the REDscript bridge which
-- normalizes ONLY uniqueCounter and verifies the explicit Preview flag.
-- Candidate enumeration belongs to the caller; ambiguity fails closed.
function Iron.previewSource(ts, actual, candidates, key, normalize)
    if not ts or not actual then
        return nil
    end
    local actualKey = key(actual)
    if not actualKey or actualKey == "" then
        return nil
    end
    local found, seen = nil, {}
    for _, source in ipairs(candidates or {}) do
        local sourceKey = key(source)
        if sourceKey and sourceKey ~= "" and not seen[sourceKey] then
            seen[sourceKey] = true
            local ok, expected = pcall(function()
                return ts:CreatePreviewItemID(source)
            end)
            if ok and expected then
                local match = key(expected) == actualKey
                if not match and normalize then
                    local success, result = pcall(normalize, expected, actual)
                    match = success and result == true
                end
                if match then
                    if found then
                        return nil, "ambiguous-preview"
                    end
                    found = source
                end
            end
        end
    end
    return found
end

return Iron
