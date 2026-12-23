-- Pure correlation of selected extraction observations. No engine operations,
-- ownership inference, component matching by position, or cache policy.
return function(V)
    local D = {}
    local function value(f)
        if type(f) == "table" and f.status == "available" then
            return f.value
        end
    end
    local function key(f)
        local n = value(f)
        return type(n) == "table" and n.key or nil
    end
    local function label(f)
        local n = value(f)
        return type(n) == "table" and n.label or nil
    end
    local function digits(v)
        return type(v) == "string" and v:match("^%d+$") ~= nil
    end
    local function nonzero(v)
        return digits(v) and v ~= "0"
    end
    local function present(v)
        return type(v) == "string" and v ~= ""
    end
    local function bool(v)
        return type(v) == "boolean"
    end
    local function finite(v)
        return type(v) == "number" and v == v and v ~= math.huge and v ~= -math.huge
    end
    local function identity(g)
        local i = value(g.item)
        if type(i) ~= "table" or value(g.hasItem) ~= true then
            return
        end
        local record, groupRecord = key(i.record), key(g.record)
        local hash, seed, entity, template =
            value(i.combinedHash), value(i.rngSeed), value(g.entityID), value(g.templateHash)
        if
            not present(record)
            or record == "0:0"
            or record ~= groupRecord
            or not nonzero(hash)
            or not digits(seed)
            or not nonzero(entity)
            or not nonzero(template)
        then
            return
        end
        -- Preserve optional ID observations too. Their absence is not a value.
        return {
            record = record,
            combinedHash = hash,
            rngSeed = seed,
            entityID = entity,
            templateHash = template,
            uniqueCounter = value(i.uniqueCounter),
            flags = value(i.flags),
        }
    end
    -- A projection of the native probe's shared reported fields. Origin and
    -- meshResource presence are intentionally not part of this comparison.
    -- Not all classes have mesh fields in the current native probe.
    local function descriptor(c)
        if type(c) ~= "table" or value(c.defined) ~= true then
            return
        end
        local d = {
            name = key(c.name),
            className = key(c.className),
            cruid = value(c.cruid),
            enabled = value(c.enabled),
            meshObserved = value(c.meshObserved),
        }
        if
            not present(d.name)
            or not present(d.className)
            or not digits(d.cruid)
            or not bool(d.enabled)
            or not bool(d.meshObserved)
        then
            return
        end
        if not d.meshObserved then
            return d
        end
        d.meshHash = value(c.meshHash)
        d.meshAppearance = key(c.meshAppearance)
        d.chunkMask = value(c.chunkMask)
        d.lod = value(c.lod)
        if
            not nonzero(d.meshHash)
            or not present(d.meshAppearance)
            or not digits(d.chunkMask)
            or not present(d.lod)
        then
            return
        end
        d.skinPresent = value(c.skinPresent)
        d.parentPresent = value(c.parentPresent)
        if not bool(d.skinPresent) or not bool(d.parentPresent) then
            return
        end
        if d.skinPresent then
            d.skinName = key(c.skinName)
            d.skinEnabled = value(c.skinEnabled)
            if not present(d.skinName) or not bool(d.skinEnabled) then
                return
            end
        end
        if d.parentPresent then
            d.parentName = key(c.parentName)
            d.parentSlot = key(c.parentSlot)
            d.parentEnabled = value(c.parentEnabled)
            if
                not present(d.parentName)
                or not present(d.parentSlot)
                or not bool(d.parentEnabled)
            then
                return
            end
        end
        local t = value(c.transform)
        if type(t) ~= "table" then
            return
        end
        d.transform = {}
        for _, k in ipairs({ "x", "y", "z", "i", "j", "k", "r" }) do
            local v = value(t[k])
            if not finite(v) then
                return
            end
            d.transform[k] = v
        end
        return d
    end
    local function array(a, limit)
        if type(a) ~= "table" then
            return false
        end
        local n, extent = 0, 0
        for k in pairs(a) do
            if type(k) ~= "number" or k % 1 ~= 0 or k < 1 or k > limit then
                return false
            end
            n = n + 1
            extent = math.max(extent, k)
        end
        return n == extent
    end
    local function project(g)
        local cs = value(g.components)
        if not array(cs, 128) then
            return
        end
        local out = {}
        for i, f in ipairs(cs) do
            local c = value(f)
            local d = descriptor(c)
            if not d then
                return
            end
            out[i] = d
        end
        return out
    end
    local function count(list, counts)
        for _, d in ipairs(list) do
            local k = V.format(d)
            counts[k] = (counts[k] or 0) + 1
        end
    end
    local function diff(a, b)
        local out = {}
        for k, n in pairs(a) do
            if n > (b[k] or 0) then
                out[k] = n - (b[k] or 0)
            end
        end
        return out
    end
    local function fail(reason)
        return { status = "incomplete", reason = reason, scope = "selected-observations-only" }
    end
    -- Explicit indices are one-based into the structured snapshot, chosen by
    -- the caller. A positive comparison shows multiset correspondence only.
    -- It never attributes zero-ID groups independently or resolves a target.
    function D.correlate(snapshot, baselineIndex, extractIndices, liveIndex)
        if
            type(snapshot) ~= "table"
            or snapshot.schema ~= "ironfixer-extraction-v1"
            or snapshot.status ~= "observed"
        then
            return fail("invalid-snapshot")
        end
        local rows = value(snapshot.rows)
        if not array(rows, 14) or not array(extractIndices, 8) or #extractIndices == 0 then
            return fail("invalid-selection")
        end
        if
            type(baselineIndex) ~= "number"
            or baselineIndex % 1 ~= 0
            or type(liveIndex) ~= "number"
            or liveIndex % 1 ~= 0
        then
            return fail("invalid-selection")
        end
        local b, l = value(rows[baselineIndex]), value(rows[liveIndex])
        if
            type(b) ~= "table"
            or type(l) ~= "table"
            or label(b.phase) ~= "AfterAttachExactItem"
            or label(l.phase) ~= "ReassembleExactItem"
        then
            return fail("invalid-live-phases")
        end
        local bid, lid = identity(b), identity(l)
        if not bid or not lid or V.format(bid) ~= V.format(lid) then
            return fail("live-identity-mismatch")
        end
        local found, expected = {}, {}
        local base, live = project(b), project(l)
        if not base or not live then
            return fail("unobserved-live-descriptor")
        end
        count(base, expected)
        count(live, found)
        local groups, seen, total = {}, {}, #base
        for _, index in ipairs(extractIndices) do
            if type(index) ~= "number" or index % 1 ~= 0 or seen[index] then
                return fail("duplicate-or-invalid-selection")
            end
            seen[index] = true
            local g = value(rows[index])
            if
                type(g) ~= "table"
                or label(g.phase) ~= "ExtractCandidate"
                or value(g.templateHash) ~= bid.templateHash
                or not present(key(g.definition))
                or label(g.definition) == "None"
            then
                return fail("invalid-extract-candidate")
            end
            local extractEntity = value(g.entityID)
            if
                not digits(extractEntity)
                or (extractEntity ~= "0" and extractEntity ~= bid.entityID)
                or value(g.hasItem) ~= false
            then
                return fail("extract-identity-conflict-or-unobserved")
            end
            local list = project(g)
            if not list or #list == 0 then
                return fail("unobserved-extract-descriptor")
            end
            count(list, expected)
            total = total + #list
            groups[#groups + 1] = {
                row = index,
                definition = key(g.definition),
                definitionLabel = label(g.definition),
                components = list,
            }
        end
        local missing, extra = diff(expected, found), diff(found, expected)
        return {
            status = not next(missing) and not next(extra) and "descriptor-correspondence"
                or "descriptor-mismatch",
            scope = "selected-observations-only",
            identity = lid,
            baselineRow = baselineIndex,
            liveRow = liveIndex,
            baselineCount = #base,
            expectedCount = total,
            liveCount = #live,
            groups = groups,
            missing = missing,
            extra = extra,
            attribution = "unresolved",
            operationReadiness = "not-assessed",
        }
    end
    return D
end
