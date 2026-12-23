-- Passive bridge to the explicitly armed Codeware extraction probe.
-- No retained native component/group refs and no native calls at module load.
return function(V)
    local M = {}
    local function service()
        local c = Game.GetScriptableServiceContainer()
        return c and c:GetService(CName.new("IFAppearanceExtractionProbe"))
    end
    local function text(f)
        local v = V.value(f)
        if type(v) == "table" then
            return v.label or v.key or "unavailable"
        end
        return v == nil and "unavailable" or tostring(v)
    end
    local function read(fn, convert)
        return text(V.capture(fn, convert))
    end
    local function name(v)
        return read(function()
            return v
        end, V.name)
    end
    local function hash(v)
        return read(function()
            return v
        end, V.uint)
    end
    function M.armPreview(item, template, definition, marker)
        local s = service()
        return s and s:ArmPreview(item, template, CName.new(definition), CName.new(marker)) or false
    end
    function M.armPreviewRecordAgnostic(item, template, definition, marker)
        local s = service()
        return s
                and s:ArmPreviewRecordAgnostic(
                    item,
                    template,
                    CName.new(definition),
                    CName.new(marker)
                )
            or false
    end
    function M.armWorld(item, entity, template, definition, marker)
        local s = service()
        return s and s:ArmWorld(item, entity, template, CName.new(definition), CName.new(marker))
            or false
    end
    function M.watchResource(resourceHash)
        local s = service()
        return s and s:WatchResource(resourceHash) or false
    end
    function M.stop()
        local s = service()
        if not s then
            return false
        end
        s:Disarm()
        return true
    end
    -- Value-only sibling of the existing human report. Call stop() before
    -- reading a completed run; this is not an atomic engine observation.
    -- Never expose the script row refs or native ItemID/WorldTransform values.
    function M.snapshot()
        local s = service()
        if not s then
            return { schema = "ironfixer-extraction-v1", status = "unavailable" }
        end
        local function fields(raw, keys, convert)
            local out = {}
            for _, k in ipairs(keys) do
                out[k] = V.field(raw, k, convert)
            end
            return out
        end
        local function add(out, raw, keys, convert)
            for k, v in pairs(fields(raw, keys, convert)) do
                out[k] = v
            end
        end
        local function identity(raw)
            return {
                record = V.capture(function()
                    return ItemID.GetTDBID(raw)
                end, V.record),
                combinedHash = V.capture(function()
                    return ItemID.GetCombinedHash(raw)
                end, V.uint),
                rngSeed = V.capture(function()
                    return ItemID.GetRngSeed(raw)
                end, V.uint),
                uniqueCounter = V.field(raw, "uniqueCounter", V.uint),
                flags = V.field(raw, "flags", V.uint),
            }
        end
        local function entity(raw)
            return V.capture(function()
                return raw.entityID.hash
            end, V.uint)
        end
        local function transform(raw)
            local p = WorldTransform.GetWorldPosition(raw)
            local q = WorldTransform.GetOrientation(raw)
            return {
                x = V.capture(function()
                    return WorldPosition.GetX(p)
                end),
                y = V.capture(function()
                    return WorldPosition.GetY(p)
                end),
                z = V.capture(function()
                    return WorldPosition.GetZ(p)
                end),
                i = V.field(q, "i"),
                j = V.field(q, "j"),
                k = V.field(q, "k"),
                r = V.field(q, "r"),
            }
        end
        local function component(raw, index)
            local out = { occurrence = index, defined = V.field(raw, "defined") }
            if V.value(out.defined) ~= true then
                return out
            end
            add(out, raw, { "name", "className" }, V.name)
            add(out, raw, { "cruid" }, V.uint)
            add(out, raw, { "enabled", "meshObserved" })
            if V.value(out.meshObserved) == true then
                add(out, raw, { "meshHash", "appearanceHash", "chunkMask" }, V.uint)
                add(out, raw, { "meshAppearance", "appearanceName" }, V.name)
                add(out, raw, { "meshResourcePresent", "skinPresent", "parentPresent" })
                out.lod = V.field(raw, "lod", tostring)
                out.transform = V.field(raw, "transform", transform)
                if V.value(out.skinPresent) == true then
                    out.skinName = V.field(raw, "skinName", V.name)
                    out.skinEnabled = V.field(raw, "skinEnabled")
                end
                if V.value(out.parentPresent) == true then
                    add(out, raw, { "parentName", "parentSlot" }, V.name)
                    out.parentEnabled = V.field(raw, "parentEnabled")
                end
            end
            return out
        end
        local function group(raw)
            local out = fields(raw, { "phase", "definition" }, V.name)
            add(out, raw, { "hasItem", "groupIndex", "wrapperObserved" })
            out.entityID = entity(raw)
            out.record = V.field(raw, "record", V.record)
            out.templateHash = V.field(raw, "templateHash", V.uint)
            if V.value(out.hasItem) == true then
                out.item = V.field(raw, "item", identity)
            end
            out.resourceLoadSeen = V.field(raw, "resourceLoadSeen", V.list(V.uint))
            out.resourcePostLoadSeen = V.field(raw, "resourcePostLoadSeen", V.list(V.uint))
            if V.value(out.wrapperObserved) == true then
                add(out, raw, { "wrapperResourcePresent", "definitionDependencyCount" })
                if V.value(out.wrapperResourcePresent) == true then
                    add(out, raw, { "wrapperBaseEntityType", "wrapperPartType" }, V.name)
                    out.wrapperAppearanceCount = V.field(raw, "wrapperAppearanceCount")
                end
            end
            out.components = V.field(raw, "components", V.list(component))
            return out
        end
        local function phase(raw)
            local out = fields(raw, { "pathHash" }, V.uint)
            add(out, raw, { "resourcePresent", "appearanceResource", "meshResource" })
            if V.value(out.appearanceResource) == true then
                out.appearanceCount = V.field(raw, "appearanceCount")
                add(out, raw, { "baseEntityType", "partType" }, V.name)
            end
            return out
        end
        local function watch(raw)
            return {
                pathHash = V.field(raw, "pathHash", V.uint),
                load = V.field(raw, "loadObservation", phase),
                postLoad = V.field(raw, "postLoadObservation", phase),
            }
        end
        local function sample(raw)
            local out = fields(raw, { "record", "expected" }, V.record)
            out.entityID = entity(raw)
            add(out, raw, { "valid", "equalsEmpty", "equalsExpected", "accepted" })
            return out
        end
        local function bounded(count, at, limit, convert)
            return V.capture(function()
                local n = count()
                if type(n) ~= "number" or n % 1 ~= 0 or n < 0 or n > limit then
                    error("invalid observation count")
                end
                local out = {}
                for i = 0, n - 1 do
                    out[i + 1] = V.capture(function()
                        return at(i)
                    end, convert)
                end
                return out
            end, function(value)
                return value
            end)
        end
        local counters = {
            scanned = function()
                return s:Scanned()
            end,
            skippedIdentity = function()
                return s:SkippedIdentity()
            end,
            skippedBudget = function()
                return s:SkippedBudget()
            end,
            entries = function()
                return s:Entries()
            end,
            entryCapReached = function()
                return s:EntryCapReached()
            end,
            atCaptureLimit = function()
                return s:AtCaptureLimit()
            end,
            missingBuilder = function()
                return s:MissingBuilder()
            end,
            zeroTemplate = function()
                return s:ZeroTemplate()
            end,
            wrongTemplate = function()
                return s:WrongTemplate()
            end,
            wrongRecord = function()
                return s:WrongRecord()
            end,
            noCustom = function()
                return s:NoCustom()
            end,
            emptyRecord = function()
                return s:EmptyRecord()
            end,
            invalidRecord = function()
                return s:InvalidRecord()
            end,
            nullGroup = function()
                return s:NullGroup()
            end,
            missingDefinition = function()
                return s:MissingDefinition()
            end,
            wrongDefinition = function()
                return s:WrongDefinition()
            end,
            missingMarker = function()
                return s:MissingMarker()
            end,
            matchedGroup = function()
                return s:MatchedGroup()
            end,
        }
        local out = {
            schema = "ironfixer-extraction-v1",
            status = "observed",
            consistency = "non-atomic",
            recordAgnostic = V.capture(function()
                return s:RecordAgnostic()
            end),
            counters = {},
        }
        for key, fn in pairs(counters) do
            out.counters[key] = V.capture(fn)
        end
        out.rows = bounded(function()
            return s:Count()
        end, function(i)
            return s:At(i)
        end, 14, group)
        out.records = bounded(function()
            return s:RecordSampleCount()
        end, function(i)
            return s:RecordSampleAt(i)
        end, 16, sample)
        out.watches = bounded(function()
            return s:ResourceWatchCount()
        end, function(i)
            return s:ResourceWatchAt(i)
        end, 4, watch)
        return out
    end
    function M.report()
        local s = service()
        if not s then
            return "extraction probe unavailable"
        end
        local out = {
            "Extraction observation only; candidate groups are not attributed by order.",
            "record-agnostic preview=" .. tostring(s:RecordAgnostic()),
            "scanned="
                .. s:Scanned()
                .. " | skipped identity="
                .. s:SkippedIdentity()
                .. " | skipped budget="
                .. s:SkippedBudget()
                .. " | rows="
                .. s:Count(),
            "extract entries=" .. s:Entries() .. " | entry cap reached=" .. tostring(
                s:EntryCapReached()
            ) .. " | capture limit=" .. s:AtCaptureLimit(),
            "early gates: missing builder="
                .. s:MissingBuilder()
                .. " | zero template="
                .. s:ZeroTemplate()
                .. " | other template="
                .. s:WrongTemplate()
                .. " | other record="
                .. s:WrongRecord()
                .. " | no custom appearances="
                .. s:NoCustom(),
            "empty comparison="
                .. s:EmptyRecord()
                .. " | invalid record="
                .. s:InvalidRecord()
                .. " | null group="
                .. s:NullGroup()
                .. " | missing definition="
                .. s:MissingDefinition()
                .. " | other definition="
                .. s:WrongDefinition()
                .. " | missing marker="
                .. s:MissingMarker()
                .. " | matched group="
                .. s:MatchedGroup(),
        }
        local function phaseText(phase, row)
            if not row then
                return phase .. "=not-observed"
            end
            return phase
                .. " | event path="
                .. hash(row.pathHash)
                .. " | resource present="
                .. tostring(row.resourcePresent)
                .. " | mesh="
                .. tostring(row.meshResource)
                .. " | appearance resource="
                .. tostring(row.appearanceResource)
                .. (
                    row.appearanceResource
                        and (" | appearances=" .. row.appearanceCount .. " | base entity type=" .. name(
                            row.baseEntityType
                        ) .. " | part type=" .. name(row.partType))
                    or ""
                )
        end
        out[#out + 1] = "exact resource watches="
            .. s:ResourceWatchCount()
            .. " | first event per phase; no event does not imply unloaded"
        for i = 0, s:ResourceWatchCount() - 1 do
            local w = s:ResourceWatchAt(i)
            out[#out + 1] = "watch path=" .. hash(w.pathHash)
            out[#out + 1] = phaseText("Resource/Load", w.loadObservation)
            out[#out + 1] = phaseText("Resource/PostLoad", w.postLoadObservation)
        end
        local function hashList(values)
            local result = {}
            for _, v in ipairs(values) do
                result[#result + 1] = hash(v)
            end
            return #result > 0 and table.concat(result, ",") or "-"
        end
        local function recordDetails(id)
            local f = V.capture(function()
                return id
            end, V.record)
            local v = V.value(f)
            if not v then
                return "unavailable"
            end
            return (v.label or "unlabelled") .. " [" .. (v.key or "unavailable") .. "]"
        end
        for i = 0, s:RecordSampleCount() - 1 do
            local r = s:RecordSampleAt(i)
            out[#out + 1] = "record gate | entity="
                .. hash(r.entityID.hash)
                .. " | actual="
                .. recordDetails(r.record)
                .. " | expected="
                .. recordDetails(r.expected)
                .. " | valid="
                .. tostring(r.valid)
                .. " | equals empty="
                .. tostring(r.equalsEmpty)
                .. " | equals expected="
                .. tostring(r.equalsExpected)
                .. " | accepted="
                .. tostring(r.accepted)
        end
        for i = 0, s:Count() - 1 do
            local g = s:At(i)
            local cs = g.components
            out[#out + 1] = name(g.phase)
                .. " | entity="
                .. hash(g.entityID.hash)
                .. " | record="
                .. read(function()
                    return g.record
                end, V.record)
                .. " | item="
                .. (g.hasItem and read(function()
                    return ItemID.GetCombinedHash(g.item)
                end, V.uint) or "unavailable")
                .. " | definition="
                .. name(g.definition)
                .. " | group="
                .. g.groupIndex
                .. " | template="
                .. hash(g.templateHash)
                .. " | count="
                .. #cs
            if s:ResourceWatchCount() > 0 then
                out[#out + 1] = "at capture | load seen="
                    .. hashList(g.resourceLoadSeen)
                    .. " | postload seen="
                    .. hashList(g.resourcePostLoadSeen)
            end
            if g.wrapperObserved then
                out[#out + 1] = "wrapper resource present="
                    .. tostring(g.wrapperResourcePresent)
                    .. " | resolved dependency count="
                    .. g.definitionDependencyCount
                    .. (
                        g.wrapperResourcePresent
                            and (" | base entity type=" .. name(g.wrapperBaseEntityType) .. " | part type=" .. name(
                                g.wrapperPartType
                            ) .. " | resource appearances=" .. g.wrapperAppearanceCount)
                        or ""
                    )
            end
            for j, c in ipairs(cs) do
                if not c.defined then
                    out[#out + 1] = j .. " | null component"
                else
                    local line = j
                        .. " | "
                        .. name(c.name)
                        .. " | "
                        .. name(c.className)
                        .. " | cruid="
                        .. hash(c.cruid)
                        .. " | enabled="
                        .. tostring(c.enabled)
                    if c.meshObserved then
                        local transform = read(function()
                            local p = WorldTransform.GetWorldPosition(c.transform)
                            local q = WorldTransform.GetOrientation(c.transform)
                            return table.concat({
                                WorldPosition.GetX(p),
                                WorldPosition.GetY(p),
                                WorldPosition.GetZ(p),
                                q.i,
                                q.j,
                                q.k,
                                q.r,
                            }, ",")
                        end)
                        line = line
                            .. " | mesh="
                            .. hash(c.meshHash)
                            .. "/"
                            .. name(c.meshAppearance)
                            .. " | origin="
                            .. hash(c.appearanceHash)
                            .. "/"
                            .. name(c.appearanceName)
                            .. " | meshResource present="
                            .. tostring(c.meshResourcePresent)
                            .. " | mask="
                            .. hash(c.chunkMask)
                            .. " | lod="
                            .. tostring(c.lod)
                            .. " | skin="
                            .. (c.skinPresent and name(c.skinName) .. ":" .. tostring(c.skinEnabled) or "unavailable")
                            .. " | parent="
                            .. (c.parentPresent and name(c.parentName) .. ":" .. name(c.parentSlot) .. ":" .. tostring(
                                c.parentEnabled
                            ) or "unavailable")
                            .. " | transform="
                            .. transform
                    end
                    out[#out + 1] = line
                end
            end
        end
        return table.concat(out, "\n")
    end
    return M
end
