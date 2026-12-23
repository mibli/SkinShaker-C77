-- IronFixer geometry planner and caller-owned rollback ledger.
-- No item records, inventory data, or global resources are modified.
local Geometry = {}
local function prefix(name)
    -- A convention shared by many meshes; not a model/family lookup table.
    return name:match("^(.+__)")
end
local function role(name)
    return name:lower():find("decal", 1, true) and "decal" or "mesh"
end
local function common(a, b)
    local n = 0
    while n < #a and n < #b and a:sub(n + 1, n + 1) == b:sub(n + 1, n + 1) do
        n = n + 1
    end
    return n
end
function Geometry.plan(source, target)
    local a, b, pairs_, paired, parents = {}, {}, {}, {}, {}
    for name, e in pairs(target) do
        if e.parentBind and target[e.parentBind] then
            -- A native name is part of the child binding contract. Do not
            -- disguise a renamed parent or child as a simple resource swap.
            parents[e.parentBind], parents[name] = true, true
        end
    end
    for name, value in pairs(source) do
        a[name] = value
    end
    for name, value in pairs(target) do
        b[name] = value
    end
    local function take(s, t)
        a[s.name], b[t.name] = nil, nil
        paired[t.name] = s
        if s.hashKey ~= t.hashKey then
            pairs_[#pairs_ + 1] = { source = s, target = t }
        end
    end
    -- Same name is a direct identity match. Unchanged resource is not a swap.
    for name, s in pairs(source) do
        if b[name] then
            take(s, b[name])
        end
    end
    -- First pair mutually unique strongest name stems, within a common asset
    -- namespace and decal/mesh role. Never pair an ambiguous tie.
    local function best(entry, candidates, fromSource)
        local p, winner, score, tied = prefix(entry.name), nil, 0, false
        if not p then
            return nil
        end
        for _, candidate in pairs(candidates) do
            local donorName = fromSource and candidate.name or entry.name
            if
                not parents[donorName]
                and prefix(candidate.name) == p
                and role(candidate.name) == role(entry.name)
            then
                local n = common(entry.name, candidate.name)
                if n > #p + 3 then
                    if n > score then
                        winner, score, tied = candidate, n, false
                    elseif n == score then
                        tied = true
                    end
                end
            end
        end
        return not tied and winner or nil
    end
    local changed = true
    while changed do
        changed = false
        for _, s in pairs(a) do
            local t = best(s, b, true)
            if t and best(t, a, false) == s then
                take(s, t)
                changed = true
                break
            end
        end
    end
    -- A remaining one-to-one role in the same asset namespace is a candidate.
    -- This is only an opt-in experiment: binding differences may still matter.
    for _, s in pairs(a) do
        local p, countA, countB, t = prefix(s.name), 0, 0, nil
        if p then
            for _, other in pairs(a) do
                if prefix(other.name) == p and role(other.name) == role(s.name) then
                    countA = countA + 1
                end
            end
            for _, other in pairs(b) do
                if prefix(other.name) == p and role(other.name) == role(s.name) then
                    countB = countB + 1
                    t = other
                end
            end
            if countA == 1 and countB == 1 and not parents[t.name] then
                take(s, t)
            end
        end
    end
    table.sort(pairs_, function(x, y)
        return x.source.name < y.source.name
    end)
    return pairs_, a, b, paired
end

-- Signatures describe only resource identity, as in the assembly stability
-- checks. Appearance changes alone do not trigger resource replacements.
function Geometry.signature(source)
    local names = {}
    for name, value in pairs(source) do
        local suffix = ""
        if (value.count or 1) > 1 then
            local owners = {}
            for owner, count in pairs(value.cohortOwners or {}) do
                owners[#owners + 1] = owner .. ":" .. tostring(count)
            end
            table.sort(owners)
            suffix = "\t" .. (value.cohortKey or "") .. "\t" .. table.concat(owners, ",")
        end
        names[#names + 1] = name
            .. "\t"
            .. value.hashKey
            .. "\t"
            .. tostring(value.count or 1)
            .. suffix
    end
    table.sort(names)
    return table.concat(names, "\n")
end

local function find(entity, name, hash, keyFor)
    local found
    local ready, components = pcall(function()
        return entity:GetComponents()
    end)
    if not ready or not components then
        return nil, "unavailable"
    end
    for _, component in ipairs(components) do
        local ok, key = pcall(keyFor, component)
        if not ok then
            return nil, "unavailable"
        end
        if key == name .. "\t" .. hash then
            -- The native enumeration can repeat the very same handle. Distinct
            -- eligible components remain ambiguous; do not guess between them.
            if found and found ~= component then
                return nil, "ambiguous"
            end
            found = component
        end
    end
    if found then
        return found
    end
    return nil, "missing"
end

-- Collect independently mutable instances of the same *definition*. A
-- cohort is never inferred from CRUID alone or from a duplicate name.
-- Only a caller-verified descriptor with a stable count authorizes this path.
local function collectCohort(entity, pair, keyFor, cohortFor, restoring)
    local source = pair.source
    local rows, owners = {}, {}
    if not source.cohortOwners then
        return nil, "cohort-owners-unavailable"
    end
    local ready, components = pcall(function()
        return entity:GetComponents()
    end)
    if not ready or not components then
        return nil, "unavailable"
    end
    for _, c in ipairs(components) do
        local ok, key = pcall(keyFor, c)
        if not ok then
            return nil, "unavailable"
        end
        if key and key:sub(1, #source.name + 1) == source.name .. "\t" then
            local isSource = key == source.name .. "\t" .. source.hashKey
            local isTarget = key == source.name .. "\t" .. pair.target.hashKey
            if not isSource and not (restoring and isTarget) then
                return nil, "cohort-resource-mismatch"
            end
            local verified, identity, look, owner = pcall(cohortFor, c)
            if
                not verified
                or identity ~= source.cohortKey
                or (not restoring and look ~= source.look)
            then
                return nil, "cohort-identity-mismatch"
            end
            local duplicate = false
            for _, row in ipairs(rows) do
                if row.component == c then
                    duplicate = true
                    break
                end
            end
            if not duplicate then
                local limit = owner and source.cohortOwners[owner]
                if not limit then
                    return nil, "cohort-owner-mismatch"
                end
                owners[owner] = (owners[owner] or 0) + 1
                if owners[owner] > limit then
                    return nil, "cohort-owner-count-mismatch"
                end
                rows[#rows + 1] = { component = c, isSource = isSource }
            end
        end
    end
    if #rows == 0 or #rows > source.count or (not restoring and #rows ~= source.count) then
        return nil, "cohort-count-mismatch"
    end
    return rows
end

local function change(component, entry)
    return component:ChangeResource(entry.hash, true)
        and component:ChangeAppearance(CName.new(entry.look), true)
end

local function entryCopy(entry)
    local owners
    if entry.cohortOwners then
        owners = {}
        for owner, count in pairs(entry.cohortOwners) do
            owners[owner] = count
        end
    end
    return {
        name = entry.name,
        hashKey = entry.hashKey,
        hash = entry.hash,
        look = entry.look,
        count = entry.count,
        cohortKey = entry.cohortKey,
        cohortOwners = owners,
    }
end

local function ledgerEntry(pair, rollbackPending)
    return {
        source = entryCopy(pair.source),
        target = entryCopy(pair.target),
        rollbackPending = rollbackPending,
    }
end

-- Apply a plan to one rendered entity. The caller owns the returned ledger;
-- only primitive descriptors are retained, never components or entity handles.
function Geometry.execute(entity, ledger, plan, keyFor, cohortFor)
    local result = { changed = 0, failed = 0, skipped = 0, ledger = {}, diagnostics = {} }
    for _, pair in ipairs(ledger or {}) do
        result.ledger[#result.ledger + 1] = pair
    end
    if not entity or not entity:IsAttached() then
        return result
    end
    local function event(code, pair, warning, reason)
        result.diagnostics[#result.diagnostics + 1] = {
            code = code,
            source = pair.source.name,
            target = pair.target.name,
            warning = warning == true,
            reason = reason,
            sourceHash = pair.source.hashKey,
            targetHash = pair.target.hashKey,
            sourceCount = pair.source.count,
        }
    end
    for _, pair in ipairs(plan) do
        if (pair.source.count or 1) > 1 then
            local rows, reason
            if cohortFor and pair.source.cohortKey then
                rows, reason = collectCohort(entity, pair, keyFor, cohortFor, false)
            else
                reason = "ambiguous"
            end
            if not rows then
                result.skipped = result.skipped + 1
                event("source-unavailable", pair, false, reason)
            else
                local attempted, success = {}, true
                for _, row in ipairs(rows) do
                    local c = row.component
                    attempted[#attempted + 1] = c
                    local ok, accepted = pcall(change, c, pair.target)
                    if not ok or not accepted then
                        success = false
                        break
                    end
                end
                if success then
                    result.ledger[#result.ledger + 1] = ledgerEntry(pair, false)
                    result.changed = result.changed + 1
                    event("cohort-changed", pair)
                else
                    local restored = true
                    for _, c in ipairs(attempted) do
                        local ok, accepted = pcall(change, c, pair.source)
                        if not ok or not accepted then
                            restored = false
                        end
                    end
                    if not restored then
                        result.ledger[#result.ledger + 1] = ledgerEntry(pair, true)
                        event("rollback-incomplete", pair, true)
                    end
                    event("change-rejected", pair)
                    result.failed = result.failed + 1
                end
            end
        else
            local c, reason = find(entity, pair.source.name, pair.source.hashKey, keyFor)
            if c then
                local ok, accepted = pcall(change, c, pair.target)
                if ok and accepted then
                    result.ledger[#result.ledger + 1] = ledgerEntry(pair, false)
                    result.changed = result.changed + 1
                    event("changed", pair)
                else
                    local restored, success = pcall(change, c, pair.source)
                    if not restored or not success then
                        result.ledger[#result.ledger + 1] = ledgerEntry(pair, true)
                        event("rollback-incomplete", pair, true)
                    end
                    event("change-rejected", pair)
                    result.failed = result.failed + 1
                end
            else
                result.skipped = result.skipped + 1
                event("source-unavailable", pair, false, reason)
            end
        end
    end
    return result
end

-- Do not restore onto an unrelated or ambiguous component. If a rollback
-- reached the original resource but failed to restore its appearance, keep
-- retrying that appearance instead of treating the hash alone as success.
function Geometry.restore(entity, ledger, keyFor, cohortFor)
    local result = { restored = 0, pending = 0, ledger = {} }
    for _, pair in ipairs(ledger or {}) do
        local ok, accepted = false, false
        if entity and entity:IsAttached() then
            if pair.source.cohortKey and (pair.source.count or 1) > 1 then
                local rows = cohortFor and collectCohort(entity, pair, keyFor, cohortFor, true)
                if rows then
                    local hadPending = pair.rollbackPending
                    local allOK = true
                    for _, row in ipairs(rows) do
                        local restored, success = true, true
                        if not row.isSource then
                            restored, success = pcall(change, row.component, pair.source)
                        elseif hadPending then
                            restored, success = pcall(function()
                                return row.component:ChangeAppearance(
                                    CName.new(pair.source.look),
                                    true
                                )
                            end)
                        end
                        if not restored or not success then
                            allOK = false
                        end
                    end
                    if not allOK then
                        pair.rollbackPending = true
                    end
                    ok, accepted = true, allOK
                end
            else
                local target, targetReason =
                    find(entity, pair.source.name, pair.target.hashKey, keyFor)
                local source, sourceReason =
                    find(entity, pair.source.name, pair.source.hashKey, keyFor)
                if
                    targetReason ~= "ambiguous"
                    and sourceReason ~= "ambiguous"
                    and targetReason ~= "unavailable"
                    and sourceReason ~= "unavailable"
                    and not (target and source)
                then
                    if target then
                        pair.rollbackPending = true
                        ok, accepted = pcall(change, target, pair.source)
                    elseif source then
                        if pair.rollbackPending then
                            ok, accepted = pcall(function()
                                return source:ChangeAppearance(CName.new(pair.source.look), true)
                            end)
                        else
                            -- Native rebuild already restored the resource; keep its own look.
                            ok, accepted = true, true
                        end
                    end
                end
            end
        end
        if ok and accepted then
            result.restored = result.restored + 1
        else
            result.pending = result.pending + 1
            result.ledger[#result.ledger + 1] = pair
        end
    end
    return result
end

return Geometry
