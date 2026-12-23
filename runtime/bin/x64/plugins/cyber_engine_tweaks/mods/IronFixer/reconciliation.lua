-- Passive, value-only planner. No native handles, resource loads, callbacks
-- or engine writes. A proposal is not an executable operation or a recipe.
return function()
    local P = {}
    local function value(f)
        if type(f) == "table" and f.status == "available" then
            return f.value
        end
    end
    local function name(f)
        local v = value(f)
        if type(v) == "table" and type(v.key) == "string" and v.key ~= "" then
            return v.key, v.label
        end
    end
    local function uint(f)
        local v = value(f)
        if type(v) == "string" and v:match("^%d+$") then
            return v
        end
    end
    local function validName(f)
        local k, l = name(f)
        if
            k
            and k ~= "words:0:0"
            and k ~= "hash:0"
            and k ~= "label:None"
            and l ~= "None"
            and l ~= ""
        then
            return k
        end
    end
    -- Length-prefix fields so labels or separators cannot collide.
    local function key(...)
        local r = {}
        for i = 1, select("#", ...) do
            local v = select(i, ...)
            if type(v) ~= "string" then
                return nil
            end
            r[#r + 1] = #v .. ":" .. v
        end
        return table.concat(r)
    end
    local function observedName(f)
        if type(f) == "table" and f.status == "unavailable" then
            return "unavailable"
        end
        local k = name(f)
        return k and "name:" .. k
    end
    local function observedBool(f)
        if type(f) == "table" and f.status == "unavailable" then
            return "unavailable"
        end
        local v = value(f)
        if type(v) == "boolean" then
            return tostring(v)
        end
    end
    local function dense(t)
        if type(t) ~= "table" then
            return false
        end
        local n, max = 0, 0
        for i in pairs(t) do
            if type(i) ~= "number" or i < 1 or i % 1 ~= 0 or i > 65536 then
                return false
            end
            n = n + 1
            max = math.max(max, i)
        end
        return n == max
    end
    local function identity(s)
        local it = value(s.item) or {}
        local record, label = name(it.record)
        -- TweakDBID observations also expose a key, not a CName.
        return {
            context = s.context,
            entity = uint(s.entityID),
            host = uint(s.hostEntityID),
            template = uint(s.template),
            attached = value(s.attached),
            record = record,
            recordLabel = label,
            item = uint(it.combinedHash),
            seed = uint(it.rngSeed),
        }
    end
    -- Preserve the logical slot/record layer separately. These are installed
    -- part observations, not proof of which rendered occurrence belongs to
    -- a slot. In particular a dummy scope can coexist with integrated meshes.
    local function logical(s)
        local data = value(s.logicalItem)
        local parts = data and value(data.parts)
        local r = { status = "unavailable", parts = {} }
        if not dense(parts) then
            return r
        end
        r.status = "observed"
        for i, f in ipairs(parts) do
            local part = value(f) or {}
            local item = value(part.item) or {}
            local slot, slotLabel = name(part.slot)
            local record, recordLabel = name(item.record)
            r.parts[i] = {
                index = i,
                slot = slot,
                slotLabel = slotLabel,
                record = record,
                recordLabel = recordLabel,
                item = uint(item.combinedHash),
                seed = uint(item.rngSeed),
            }
            if not slot or not record then
                r.status = "incomplete"
            end
        end
        return r
    end
    local function collect(s)
        local r = { rows = {}, byIndex = {}, unobserved = {}, issues = {}, identity = identity(s) }
        local cs = value(s.components)
        if s.status ~= "observed" or not dense(cs) then
            r.issues[#r.issues + 1] = "snapshot-or-component-list-unavailable"
            return r
        end
        for i, f in ipairs(cs) do
            local c = value(f)
            if type(c) ~= "table" then
                r.issues[#r.issues + 1] = "component-unavailable:" .. i
            else
                local mesh = uint(c.mesh)
                local class, cl = name(c.class)
                local nm, nl = name(c.name)
                if not mesh or mesh == "0" then
                    r.unobserved[#r.unobserved + 1] = {
                        index = i,
                        name = nl,
                        class = cl,
                        meshStatus = c.mesh and c.mesh.status or "unavailable",
                    }
                    -- Absence of a mesh observation isn't proof of a nonvisual component.
                    if
                        not class
                        or cl == "entMeshComponent"
                        or cl == "entSkinnedMeshComponent"
                        or (c.mesh and c.mesh.status ~= "unavailable" and not mesh)
                    then
                        r.issues[#r.issues + 1] = "mesh-observation-incomplete:" .. i
                    end
                else
                    local p = uint(c.appearanceResource)
                    if p == "0" then
                        p = nil
                    end
                    local look, lookLabel = name(c.meshAppearance)
                    local orig, origLabel = name(c.appearanceName)
                    local skin, parent = observedName(c.skinning), observedName(c.parent)
                    local mask, visible = uint(c.chunkMask), observedBool(c.alwaysVisible)
                    local shape = key(validName(c.name), class, mesh, skin, parent, mask, visible)
                    local x = {
                        index = i,
                        name = nl,
                        nameKey = nm,
                        class = cl,
                        classKey = class,
                        mesh = mesh,
                        provider = p,
                        providerAppearance = origLabel,
                        providerAppearanceKey = orig,
                        look = lookLabel,
                        lookKey = look,
                        skinning = skin,
                        parent = parent,
                        mask = mask,
                        alwaysVisible = visible,
                        owner = uint(c.owner),
                        enabled = value(c.enabled),
                        cruid = uint(c.cruid),
                        shape = shape,
                        overlapKey = key(validName(c.name), class, mesh),
                        materialKnown = validName(c.meshAppearance) ~= nil
                            and type(lookLabel) == "string",
                        providerKnown = p ~= nil and validName(c.appearanceName) ~= nil,
                        -- Only our tested skinned mesh route, with actual named bindings.
                        testedClass = cl == "entSkinnedMeshComponent"
                            and validName(c.skinning) ~= nil
                            and validName(c.parent) ~= nil,
                    }
                    r.rows[#r.rows + 1] = x
                    r.byIndex[i] = x
                    if not shape then
                        r.issues[#r.issues + 1] = "incomplete-mesh-descriptor:" .. i
                    end
                end
            end
        end
        return r
    end
    local function buckets(rows, fn, used)
        local b = {}
        for _, x in ipairs(rows) do
            local k = not used[x.index] and fn(x)
            if k then
                b[k] = b[k] or {}
                b[k][#b[k] + 1] = x
            end
        end
        return b
    end
    local function sortedKeys(t)
        local keys = {}
        for k in pairs(t) do
            keys[#keys + 1] = k
        end
        table.sort(keys)
        return keys
    end
    local function compatible(a, b)
        return a.shape
            and a.shape == b.shape
            and a.testedClass
            and b.testedClass
            and a.materialKnown
            and b.materialKnown
            and a.providerKnown
            and b.providerKnown
    end
    local function describe(a, b)
        local status, reason
        if not a.shape or not b.shape then
            status, reason = "unresolved", "incomplete-descriptor"
        elseif a.shape ~= b.shape then
            status, reason = "composition", "different-observed-structure"
        elseif not a.providerKnown or not b.providerKnown then
            status, reason = "unresolved", "provider-unavailable"
        elseif not a.materialKnown or not b.materialKnown then
            status, reason = "unresolved", "material-unavailable"
        elseif a.provider ~= b.provider then
            status, reason = "unresolved", "different-provider-explicit-pair-required"
        elseif a.lookKey == b.lookKey then
            status, reason = "unchanged", "same-observed-material"
        elseif not compatible(a, b) then
            status, reason = "unresolved", "material-route-not-tested-for-descriptor"
        else
            status, reason = "material", "different-mesh-appearance"
        end
        return {
            status = status,
            reason = reason,
            target = a,
            donor = b,
            materialCandidate = compatible(a, b) and a.lookKey ~= b.lookKey or false,
        }
    end
    local function snapshotOK(c)
        local i = c.identity
        return #c.issues == 0
            and i.attached == true
            and i.entity
            and i.entity ~= "0"
            and i.host
            and i.host ~= "0"
            and i.template
            and i.template ~= "0"
            and i.record
            and i.record ~= "0:0"
            and i.item
            and i.item ~= "0"
            and i.seed
    end

    -- Inspect pairs by exact observed structural keys. Prefer identical
    -- provider, then only unique cross-provider candidates. Never collapse
    -- multiplicity or infer semantic roles from naming conventions.
    function P.plan(target, donor, options)
        local report = {
            status = "observed",
            mode = "read-only",
            pairs = {},
            targetOnly = {},
            donorOnly = {},
            unresolved = {},
            overlapCandidates = {},
            selectionStatus = "not-requested",
            selectionIssues = {},
            materialRequests = {},
            counts = { unchanged = 0, material = 0, composition = 0, unresolved = 0 },
        }
        if type(target) ~= "table" or type(donor) ~= "table" then
            report.status = "unavailable"
            return report
        end
        local a, b = collect(target), collect(donor)
        report.target = a.identity
        report.donor = b.identity
        report.logical = { target = logical(target), donor = logical(donor) }
        report.observationIssues = { target = a.issues, donor = b.issues }
        report.unobservedMesh = { target = a.unobserved, donor = b.unobserved }
        if #a.issues > 0 or #b.issues > 0 then
            report.status = "incomplete"
        end
        local ua, ub = {}, {}
        local function addPair(x, y)
            ua[x.index] = true
            ub[y.index] = true
            local p = describe(x, y)
            report.pairs[#report.pairs + 1] = p
            report.counts[p.status] = report.counts[p.status] + 1
        end
        local function pairUnique(fn)
            local aa, bb = buckets(a.rows, fn, ua), buckets(b.rows, fn, ub)
            for _, k in ipairs(sortedKeys(aa)) do
                if #aa[k] == 1 and bb[k] and #bb[k] == 1 then
                    addPair(aa[k][1], bb[k][1])
                end
            end
        end
        pairUnique(function(x)
            return key(x.shape, x.provider)
        end)
        pairUnique(function(x)
            return x.shape
        end)
        -- Remaining equal-shape multiplicities are ambiguous, not additions.
        local aa, bb =
            buckets(a.rows, function(x)
                return x.shape
            end, ua), buckets(b.rows, function(x)
                return x.shape
            end, ub)
        for _, k in ipairs(sortedKeys(aa)) do
            if bb[k] then
                local g = { reason = "ambiguous-occurrences", target = aa[k], donor = bb[k] }
                report.unresolved[#report.unresolved + 1] = g
                report.counts.unresolved = report.counts.unresolved + 1
                for _, x in ipairs(aa[k]) do
                    ua[x.index] = true
                end
                for _, x in ipairs(bb[k]) do
                    ub[x.index] = true
                end
            end
        end
        for _, side in ipairs({
            { a.rows, ua, report.targetOnly, "target" },
            { b.rows, ub, report.donorOnly, "donor" },
        }) do
            for _, x in ipairs(side[1]) do
                if not side[2][x.index] then
                    if x.shape then
                        side[3][#side[3] + 1] = x
                        report.counts.composition = report.counts.composition + 1
                    else
                        report.unresolved[#report.unresolved + 1] =
                            { reason = "incomplete-descriptor", side = side[4], occurrence = x }
                        report.counts.unresolved = report.counts.unresolved + 1
                    end
                end
            end
        end
        table.sort(report.pairs, function(x, y)
            return x.target.index < y.target.index
        end)
        local overlaps = buckets(a.rows, function(x)
            return x.overlapKey
        end, {})
        for _, k in ipairs(sortedKeys(overlaps)) do
            if #overlaps[k] > 1 then
                report.overlapCandidates[#report.overlapCandidates + 1] = overlaps[k]
            end
        end

        -- Explicit pair selection only. This is a conservative material proposal,
        -- never an executor. Require every potentially overlapping occurrence to
        -- be selected with consistent desired looks if any is changing.
        if options == nil then
            return report
        end
        report.selectionStatus = "blocked"
        local function issue(reason)
            report.selectionIssues[#report.selectionIssues + 1] = reason
        end
        if type(options) ~= "table" or not dense(options.pairs) or #options.pairs == 0 then
            issue("invalid-explicit-pairs")
            return report
        end
        if not snapshotOK(a) or not snapshotOK(b) then
            issue("snapshot-preconditions-not-observed")
        end
        if
            a.identity.context ~= b.identity.context
            or a.identity.template ~= b.identity.template
            or (a.identity.context ~= "world" and a.identity.context ~= "inventory")
        then
            issue("context-or-template-mismatch")
        end
        local selected, donors, requests = {}, {}, {}
        for _, p in ipairs(options.pairs) do
            local x = type(p) == "table" and a.byIndex[p.target]
            local y = type(p) == "table" and b.byIndex[p.donor]
            if not x or not y then
                issue("unknown-occurrence")
            elseif selected[x.index] or donors[y.index] then
                issue("duplicate-explicit-pair")
            elseif not compatible(x, y) then
                issue("incompatible-or-unverified-pair:" .. x.index)
            elseif
                x.owner ~= a.identity.entity
                or y.owner ~= b.identity.entity
                or x.enabled ~= true
                or y.enabled ~= true
            then
                issue("invalid-owner-or-enabled:" .. x.index)
            else
                selected[x.index] = y
                donors[y.index] = true
                if x.lookKey ~= y.lookKey then
                    requests[#requests + 1] = { target = x, donor = y, from = x.look, to = y.look }
                end
            end
        end
        for _, request in ipairs(requests) do
            local x, y = request.target, request.donor
            for _, member in ipairs(overlaps[x.overlapKey] or {}) do
                local chosen = selected[member.index]
                if not chosen or chosen.lookKey ~= y.lookKey then
                    issue("overlap-group-not-coordinated:" .. x.index)
                    break
                end
            end
        end
        if #report.selectionIssues == 0 then
            table.sort(requests, function(x, y)
                return x.target.index < y.target.index
            end)
            report.selectionStatus = #requests == 0 and "no-material-change" or "material-proposal"
            report.materialRequests = requests
        end
        return report
    end
    -- Short clipboard view; the full report retains every occurrence and
    -- every observed field used to form its structural comparison.
    function P.summary(r)
        local function str(x)
            return x == nil and "?" or tostring(x)
        end
        local lines = { "Reconciliation: " .. str(r.status) .. " | " .. str(r.selectionStatus) }
        local function add(s)
            lines[#lines + 1] = s
        end
        local function identityLine(label, i)
            if not i then
                return
            end
            add(
                label
                    .. ": "
                    .. str(i.recordLabel)
                    .. " | "
                    .. str(i.context)
                    .. " | item="
                    .. str(i.item)
                    .. " | entity="
                    .. str(i.entity)
                    .. " | template="
                    .. str(i.template)
            )
        end
        identityLine("Target", r.target)
        identityLine("Donor", r.donor)
        for _, side in ipairs({ "target", "donor" }) do
            local l = r.logical and r.logical[side]
            if l then
                add(side .. " logical parts: " .. l.status .. " (" .. #l.parts .. ")")
                for _, x in ipairs(l.parts) do
                    add(
                        "  "
                            .. str(x.slotLabel)
                            .. " | "
                            .. str(x.recordLabel)
                            .. " | seed="
                            .. str(x.seed)
                    )
                end
            end
        end
        local c = r.counts
        add(
            "Unchanged="
                .. c.unchanged
                .. " material-differences="
                .. c.material
                .. " unmatched-occurrences="
                .. c.composition
                .. " unresolved="
                .. c.unresolved
                .. " overlap-groups="
                .. #r.overlapCandidates
        )
        local function row(x)
            return "#"
                .. x.index
                .. " "
                .. str(x.name)
                .. " ["
                .. str(x.provider)
                .. "/"
                .. str(x.providerAppearance)
                .. " | "
                .. str(x.look)
                .. "]"
        end
        for _, p in ipairs(r.pairs) do
            if p.status ~= "unchanged" then
                add(
                    p.status
                        .. " | "
                        .. row(p.target)
                        .. " -> "
                        .. row(p.donor)
                        .. " | "
                        .. p.reason
                )
            end
        end
        for _, x in ipairs(r.targetOnly) do
            add("target-only | " .. row(x))
        end
        for _, x in ipairs(r.donorOnly) do
            add("donor-only | " .. row(x))
        end
        for _, g in ipairs(r.unresolved) do
            add("unpaired | " .. g.reason)
            for _, x in ipairs(g.target or {}) do
                add("  target " .. row(x))
            end
            for _, x in ipairs(g.donor or {}) do
                add("  donor " .. row(x))
            end
            if g.occurrence then
                add("  " .. g.side .. " " .. row(g.occurrence))
            end
        end
        for _, g in ipairs(r.overlapCandidates) do
            local members = {}
            for _, x in ipairs(g) do
                members[#members + 1] = row(x)
            end
            add("overlap candidate | " .. table.concat(members, " + "))
        end
        for _, side in ipairs({ "target", "donor" }) do
            for _, issue in ipairs(r.observationIssues and r.observationIssues[side] or {}) do
                add(side .. " | " .. issue)
            end
        end
        for _, issue in ipairs(r.selectionIssues) do
            add("blocked | " .. issue)
        end
        for _, req in ipairs(r.materialRequests) do
            add("proposal | " .. row(req.target) .. " -> " .. req.to)
        end
        return table.concat(lines, "\n")
    end
    return P
end
