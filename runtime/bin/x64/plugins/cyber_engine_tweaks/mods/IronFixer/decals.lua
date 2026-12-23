-- IronFixer addition planning and component operations; no item ownership or save state.
-- Resource hashes are read from the resolved preview; never converted to Lua numbers.
return function(iron)
    local Decals = {}
    local function name_of(c)
        return iron.name(c:GetName())
    end
    local function hash_of(c)
        local ok, h = pcall(function()
            return c.mesh.hash
        end)
        return ok and h and tostring(h):gsub("[Uu][Ll][Ll]$", "") or ""
    end
    local function namespace(s)
        return s:match("^(.+__)")
    end
    local cname_value = iron.name
    Decals.nameOf, Decals.hashOf = name_of, hash_of
    -- One native plan for both additions and replacement topology. The live
    -- geometry worker still owns resource swaps; only residual meshes need
    -- extraction. An incomplete donor can omit an entire group (e.g. magazines
    -- on a Lexington preview), so do not suppress a group we never observed.
    function Decals.plan(source, target, recipes, geometry, prototypes)
        if not next(source) or not next(target) then
            return nil, nil, "missing composition input"
        end
        local _, removed, missing, paired = geometry.plan(source, target)
        if not next(missing) then
            return {}, nil, "no additional geometry"
        end
        recipes, prototypes = recipes or {}, prototypes or {}
        local function binding(v)
            local n = cname_value(v)
            return n ~= "" and n ~= "None" and n or nil
        end
        local function provider(e)
            return e.appearanceHashKey
                or (e.appearanceHash and tostring(e.appearanceHash):gsub("[Uu][Ll][Ll]$", ""))
        end
        -- Follow component parents to the structural attachment group. A rigid
        -- child inherits its parent's extraction marker, not its skinning binding.
        local function anchor(entries, name, visiting)
            local e = entries[name]
            if not e then
                return nil
            end
            visiting = visiting or {}
            if visiting[name] then
                return nil
            end
            visiting[name] = true
            local skin, parent = binding(e.skinBind), binding(e.parentBind)
            if not parent then
                return nil
            end
            if entries[parent] then
                return anchor(entries, parent, visiting)
            end
            return (skin or "") .. "\t" .. parent
        end
        local from, plan = {}, {}
        local function marker(e, name, k)
            local app = provider(e)
            local winner, score
            for n, v in pairs(source) do
                if not source[binding(v.parentBind)] then
                    local sameGroup = k and anchor(source, n) == k
                    local sameProvider = app and provider(v) == app
                    -- A root-bound addition may share the body appearance provider
                    -- without sharing its skin/parent binding. Provider identity is
                    -- evidence of the extraction group, not a model eligibility test.
                    if sameGroup or sameProvider then
                        local common = 0
                        while
                            common < #n
                            and common < #name
                            and n:sub(common + 1, common + 1)
                                == name:sub(common + 1, common + 1)
                        do
                            common = common + 1
                        end
                        local retained = paired[n] == v
                        local rank = (sameGroup and 4 or 0)
                            + (sameProvider and 2 or 0)
                            + (retained and 1 or 0)
                        -- A complete existing name is a useful tie-breaker, not an
                        -- eligibility rule (root-bound additions often extend it).
                        local prefixBonus = name:sub(1, #n + 1) == n .. "_" and 1024 or 0
                        local value = rank * 4096 + prefixBonus + common
                        if not score or value > score or (value == score and n < winner) then
                            winner, score = n, value
                        end
                    end
                end
            end
            return winner
        end
        -- Use captured recipe bindings when a cached descriptor lacks them.
        local donor = {}
        for name, e in pairs(target) do
            donor[name] = e
            if missing[name] then
                local r = recipes[name]
                if not r then
                    return nil, nil, "missing donor recipe: " .. name
                end
                donor[name] = r
                if
                    (e.skinBind ~= nil and binding(e.skinBind) ~= binding(r.skinBind))
                    or (e.parentBind ~= nil and binding(e.parentBind) ~= binding(r.parentBind))
                then
                    return nil, nil, "donor binding mismatch: " .. name
                end
                local app = provider(r)
                if not app or app == "" or app == "0" or (provider(e) and provider(e) ~= app) then
                    return nil, nil, "donor recipe provider mismatch: " .. name
                end
            elseif paired[name] and not binding(e.parentBind) then
                donor[name] = paired[name]
            end
        end
        local visiting, done = {}, {}
        local function add(name)
            if done[name] then
                return true
            end
            if visiting[name] then
                return false, "cyclic donor parent: " .. name
            end
            visiting[name] = true
            local e = missing[name]
            local parent = binding(donor[name].parentBind)
            if missing[parent] then
                local ok, reason = add(parent)
                if not ok then
                    return false, reason
                end
            elseif paired[parent] and paired[parent].name ~= parent then
                return false, "donor parent name unavailable: " .. parent
            end
            local k = anchor(donor, name)
            if not k then
                return false, "invalid donor parent chain: " .. name
            end
            local extraction = done[parent]
                or (paired[parent] and paired[parent].name)
                or marker(donor[name], name, k)
            if not extraction then
                return false, "no source marker for " .. name
            end
            plan[#plan + 1] = {
                name = name,
                hash = e.hash,
                hashKey = e.hashKey,
                look = e.look,
                nativeMarker = extraction,
            }
            visiting[name], done[name] = nil, extraction
            return true
        end
        local names = {}
        for name in pairs(missing) do
            names[#names + 1] = name
        end
        table.sort(names)
        for _, name in ipairs(names) do
            local ok, reason = add(name)
            if not ok then
                return nil, nil, reason
            end
        end
        local represented = {}
        for name in pairs(donor) do
            local k = anchor(donor, name)
            if k then
                represented[k] = true
            end
        end
        for name, e in pairs(removed) do
            local k = anchor(source, name)
            if k and represented[k] then
                from[#from + 1] = e
            end
        end
        if #plan > 32 or #from > 128 then
            return nil, nil, "composition limit"
        end
        table.sort(from, function(a, b)
            return a.name < b.name
        end)
        -- A clone is only a fallback for an additive captured prototype; it
        -- cannot reconstruct parent dependencies or suppress original geometry.
        if #from == 0 then
            for _, e in ipairs(plan) do
                local parent = binding(donor[e.name].parentBind)
                e.cloneFallback = prototypes[e.name] ~= nil and not donor[parent]
            end
        end
        return plan, from
    end

    -- The old preview-only clone bridge is intentionally a fallback, not a
    -- second native planner. It only accepts already captured decal prototypes
    -- in the source model namespace and never hides source geometry.
    function Decals.clonePlan(source, target, prototypes, geometry)
        local _, _, missing = geometry.plan(source, target)
        local spaces, resources, result = {}, {}, {}
        for name, e in pairs(source) do
            local ns = namespace(name)
            if ns then
                spaces[ns] = true
            end
            resources[e.hashKey] = true
        end
        for name, e in pairs(missing) do
            if
                prototypes[name]
                and name:lower():find("decal", 1, true)
                and spaces[namespace(name)]
                and not resources[e.hashKey]
            then
                result[#result + 1] = e
            end
        end
        table.sort(result, function(a, b)
            return a.name < b.name
        end)
        return result
    end

    -- Arm a caller-supplied native bridge, never retain it or its prototypes.
    function Decals.cloneEligibility(plan, prototypes)
        for _, entry in ipairs(plan) do
            if (entry.nativeMarker and not entry.cloneFallback) or not prototypes[entry.name] then
                return { ok = false, status = "native-only", name = entry.name }
            end
        end
        if #plan > 8 then
            return { ok = false, status = "too-many-additions" }
        end
        return { ok = true, status = "eligible" }
    end

    function Decals.armClone(bridge, id, variantId, plan, prototypes)
        local eligible = Decals.cloneEligibility(plan, prototypes)
        if not eligible.ok then
            return eligible
        end
        if not bridge then
            return { ok = false, status = "bridge-refused" }
        end
        local stage, name = "bridge-refused", nil
        local ok, result = pcall(function()
            if not bridge:Arm(id, variantId) then
                return false
            end
            stage = "prototype-refused"
            for _, entry in ipairs(plan) do
                name = entry.name
                if not bridge:AddPrototype(prototypes[name]) then
                    return false
                end
            end
            return true
        end)
        if not ok or not result then
            -- Clean up a partially armed bridge, including native exceptions.
            local cleanupFailed = false
            if stage == "prototype-refused" or not ok then
                local cleared, result = pcall(function()
                    return bridge:Clear()
                end)
                cleanupFailed = not cleared or result == false
            end
            return { ok = false, status = stage, name = name, cleanupFailed = cleanupFailed }
        end
        return { ok = true, status = "armed" }
    end

    -- Caller must authorize the component and own its visibility lifecycle.
    function Decals.visibility(c, desired)
        local ok, actual = pcall(function()
            return c:IsEnabled()
        end)
        if ok and type(actual) == "boolean" and actual == desired then
            return true
        end
        return pcall(function()
            c:Toggle(desired)
        end)
    end

    -- Only a unique empty clone may be filled; caller is responsible for
    -- authorization and duplicate checks. Record successful resource assignment
    -- even when visibility or appearance fails, for caller-owned cleanup.
    function Decals.loadClone(c, entry)
        local report = { ok = false, status = "not-empty", resourceChanged = false }
        if hash_of(c) ~= "0" then
            return report
        end
        local ok, result = pcall(function()
            if not c:ChangeResource(entry.hash, true) then
                return false
            end
            report.resourceChanged = true
            c:Toggle(true)
            local outcome = iron.applyComponent(c, entry.look)
            return outcome == "changed" or outcome == "unchanged"
        end)
        -- A native resource call may throw or report failure after assigning the
        -- resource. Never lose ownership of a component that now has the target hash.
        if not report.resourceChanged and hash_of(c) == entry.hashKey then
            report.resourceChanged = true
        end
        report.ok = ok and result == true
        report.status = report.ok and "loaded" or "load-rejected"
        return report
    end

    function Decals.reconcileCached(c, entry)
        if hash_of(c) ~= entry.hashKey then
            return "resource-mismatch"
        end
        return iron.applyComponent(c, entry.look)
    end

    -- The native CRUID is a second identity check for adopted saved components.
    function Decals.componentIdentity(c)
        local ok, cruid = pcall(function()
            return Game.CRUIDToHash(c.id)
        end)
        return {
            name = name_of(c),
            hash = hash_of(c),
            id = ok and tostring(cruid):gsub("[Uu][Ll][Ll]$", "") or nil,
        }
    end

    return Decals
end
