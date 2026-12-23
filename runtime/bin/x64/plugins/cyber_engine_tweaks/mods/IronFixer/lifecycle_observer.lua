-- Passive factory: no hooks or game calls until caller starts a recording.
-- Native callback order and asynchronous context samples are separate axes.
return function(V, model)
    local M = {}
    local contexts = { "world", "inventory" }
    local function value(f)
        if f and f.status == "available" then
            return f.value
        end
    end
    local function label(f)
        local v = value(f)
        if type(v) == "table" then
            return v.label or v.key or "unlabelled"
        end
        return v == nil and (f and f.status or "unavailable") or tostring(v)
    end
    local function summary(s)
        local item = value(s.item) or {}
        return table.concat({
            s.context or "?",
            s.status or "?",
            "host=" .. label(s.hostEntityID),
            "entity=" .. label(s.entityID),
            "record=" .. label(item.record),
            "hash=" .. label(item.combinedHash),
            "seed=" .. label(item.rngSeed),
            "attached=" .. label(s.attached),
            "appearance=" .. label(s.appearance),
            "components="
                .. (value(s.components) and tostring(#value(s.components)) or label(s.components)),
        }, " | ")
    end
    local function totals(rows)
        local n = 0
        for _, r in ipairs(rows or {}) do
            n = n + r.count
        end
        return n
    end
    function M.new(getService, getPolicy)
        local self = {}
        local service, trace, last, elapsed, since, running
        local function read(fn, convert)
            return V.capture(fn, convert)
        end
        local function number(fn)
            return read(fn)
        end
        local function call(fn)
            local ok, r = pcall(fn)
            if not ok then
                return nil, tostring(r)
            end
            return r
        end
        local function policy()
            return read(function()
                if getPolicy then
                    return getPolicy()
                end
            end)
        end
        local function anchor()
            return number(function()
                return service:Count()
            end)
        end
        local function sample(force)
            if not running then
                return
            end
            for _, ctx in ipairs(contexts) do
                local ok, s = pcall(model.capture, ctx, false)
                if not ok then
                    s = { context = ctx, status = "error", detail = tostring(s) }
                end
                local old = last[ctx]
                if force or not old or model.format(old) ~= model.format(s) then
                    if #trace.samples >= 96 then
                        trace.droppedSamples = trace.droppedSamples + 1
                    else
                        local row = {
                            elapsed = elapsed,
                            afterNativeCount = anchor(),
                            intervention = policy(),
                            context = ctx,
                            snapshot = s,
                        }
                        if old then
                            row.difference = model.compare(old, s)
                        end
                        trace.samples[#trace.samples + 1] = row
                    end
                    last[ctx] = s
                end
            end
        end
        local function rows()
            local count = number(function()
                return service:Count()
            end)
            trace.nativeCount = count
            trace.nativeDropped = number(function()
                return service:Dropped()
            end)
            trace.ignoredNonWeaponLifecycle = number(function()
                return service:Ignored()
            end)
            trace.registration = read(function()
                return service:Coverage()
            end, V.list(V.scalar))
            trace.events = {}
            local n = value(count)
            if type(n) ~= "number" or n < 0 or n > 256 then
                trace.nativeReadStatus = "unavailable"
                return
            end
            trace.nativeReadStatus = "observed"
            for i = 0, n - 1 do
                local row = read(function()
                    return service:At(i)
                end, function(r)
                    local out = {
                        sequence = i + 1,
                        phase = V.field(r, "phase", V.name),
                        entityID = read(function()
                            return r.entityID.hash
                        end, V.uint),
                        entityType = V.field(r, "entityType", V.name),
                        record = V.field(r, "record", V.record),
                        definition = V.field(r, "definition", V.name),
                        templateHash = V.field(r, "templateHash", V.uint),
                        componentCount = V.field(r, "componentCount"),
                        truncated = V.field(r, "truncated"),
                        lines = V.field(r, "lines", V.list(V.scalar)),
                        hasItem = V.field(r, "hasItem"),
                    }
                    if value(out.hasItem) == true then
                        out.item = read(function()
                            return r.item
                        end, function(id)
                            return {
                                record = read(function()
                                    return ItemID.GetTDBID(id)
                                end, V.record),
                                combinedHash = read(function()
                                    return ItemID.GetCombinedHash(id)
                                end, V.uint),
                                rngSeed = read(function()
                                    return ItemID.GetRngSeed(id)
                                end, V.uint),
                            }
                        end)
                    else
                        out.item = { status = "unavailable" }
                    end
                    return out
                end)
                trace.events[#trace.events + 1] = row
            end
        end
        function self.start()
            if running then
                return false, "already recording"
            end
            service = nil
            local s, err = call(getService)
            if not s then
                return false, err or "lifecycle recorder service unavailable"
            end
            local armed, why = call(function()
                return s:Arm()
            end)
            if armed ~= true then
                pcall(function()
                    s:Disarm()
                end)
                return false, why or "no callbacks registered"
            end
            service = s
            trace = {
                status = "recording",
                coverage = "sampled public callbacks and periodic context observations; not exhaustive",
                samples = {},
                marks = {},
                events = {},
                droppedSamples = 0,
                droppedMarks = 0,
                interventionStart = policy(),
            }
            last = {}
            elapsed = 0
            since = 0
            running = true
            sample(true)
            return true
        end
        function self.mark(labelText)
            if not running then
                return false, "not recording"
            end
            if #trace.marks >= 64 then
                trace.droppedMarks = trace.droppedMarks + 1
                return false, "mark limit"
            end
            trace.marks[#trace.marks + 1] = {
                label = tostring(labelText):sub(1, 256),
                elapsed = elapsed,
                afterNativeCount = anchor(),
            }
            return true
        end
        function self.stop()
            if not running then
                return false, "not recording"
            end
            local armed = number(function()
                return service:IsArmed()
            end)
            if value(armed) == true then
                sample(true)
            end
            local _, err = call(function()
                service:Disarm()
                return true
            end)
            trace.disarmError = err
            if err then
                return false, err
            end
            rows()
            trace.interventionEnd = policy()
            trace.status = value(armed) == true and "stopped" or "callback-service-ended"
            running = false
            service = nil
            last = nil
            return true
        end
        function self.tick(dt)
            if not running then
                return
            end
            local armed = number(function()
                return service:IsArmed()
            end)
            if value(armed) ~= true then
                self.stop()
                return
            end
            dt = type(dt) == "number" and math.max(0, dt) or 0
            elapsed = elapsed + dt
            since = since + dt
            if since >= 0.25 then
                since = 0
                sample(false)
            end
        end
        function self.status()
            if not trace then
                return "idle"
            end
            return trace.status
                .. " | samples="
                .. #trace.samples
                .. " | native="
                .. (running and label(anchor()) or label(trace.nativeCount))
                .. " | dropped samples="
                .. trace.droppedSamples
        end
        function self.report(full)
            if running then
                return "Stop recording before exporting."
            end
            if not trace then
                return "No recording."
            end
            if full == true then
                return model.format(trace)
            end
            local verboseEvents = full == "events"
            local lines = {
                "Lifecycle observation | " .. trace.status,
                trace.coverage,
                "Automatic intervention start="
                    .. label(trace.interventionStart)
                    .. " | end="
                    .. label(trace.interventionEnd),
                "Native events=" .. label(trace.nativeCount) .. " | dropped=" .. label(
                    trace.nativeDropped
                ) .. " | ignored non-weapon lifecycle=" .. label(
                    trace.ignoredNonWeaponLifecycle
                ),
                "Samples="
                    .. #trace.samples
                    .. " | dropped="
                    .. trace.droppedSamples
                    .. " | dropped marks="
                    .. trace.droppedMarks,
            }
            for _, f in ipairs(value(trace.registration) or {}) do
                lines[#lines + 1] = label(f)
            end
            lines[#lines + 1] = "-- Manual anchors (not inferred engine actions) --"
            for _, m in ipairs(trace.marks) do
                lines[#lines + 1] = string.format("%.3f", m.elapsed)
                    .. " | after native #"
                    .. label(m.afterNativeCount)
                    .. " | "
                    .. m.label
            end
            lines[#lines + 1] = "-- Native callbacks in captured order --"
            for i, f in ipairs(trace.events) do
                local e = value(f)
                if e then
                    local id = value(e.item) or {}
                    lines[#lines + 1] = "#"
                        .. i
                        .. " | "
                        .. label(e.phase)
                        .. " | entity="
                        .. label(e.entityID)
                        .. " | type="
                        .. label(e.entityType)
                        .. " | record="
                        .. label(e.record)
                        .. " | item="
                        .. label(id.combinedHash)
                        .. " | seed="
                        .. label(id.rngSeed)
                        .. " | definition="
                        .. label(e.definition)
                        .. " | template="
                        .. label(e.templateHash)
                        .. " | count="
                        .. label(e.componentCount)
                        .. " | truncated="
                        .. label(e.truncated)
                    for _, l in ipairs(value(e.lines) or {}) do
                        local line = label(l)
                        if
                            verboseEvents
                            or line:find(" | count=", 1, true)
                            or line:find("unavailable", 1, true)
                            or line:find("null", 1, true)
                        then
                            lines[#lines + 1] = "  " .. line
                        end
                    end
                else
                    lines[#lines + 1] = "#" .. i .. " | " .. label(f)
                end
            end
            lines[#lines + 1] = "-- Periodic context samples (not exact callback-time snapshots) --"
            for i, r in ipairs(trace.samples) do
                local d = r.difference
                lines[#lines + 1] = string.format("%.3f", r.elapsed)
                    .. " | after native #"
                    .. label(r.afterNativeCount)
                    .. " | intervention="
                    .. label(r.intervention)
                    .. " | "
                    .. summary(r.snapshot)
                local logical = value(r.snapshot.logicalItem) or {}
                if not d or d.logicalItemComparison ~= "same-observation" then
                    for _, f in ipairs(value(logical.parts) or {}) do
                        local p = value(f) or {}
                        local id = value(p.item) or {}
                        lines[#lines + 1] = "  part "
                            .. label(p.slot)
                            .. " | "
                            .. label(id.record)
                            .. " | hash="
                            .. label(id.combinedHash)
                            .. " | seed="
                            .. label(id.rngSeed)
                    end
                end
                for _, g in ipairs(r.snapshot.groups and r.snapshot.groups.origins or {}) do
                    lines[#lines + 1] = "  origin "
                        .. g.resource
                        .. " / "
                        .. label(g.appearance)
                        .. " | occurrences="
                        .. #g.members
                end
                if d then
                    lines[#lines + 1] = "  comparison="
                        .. d.status
                        .. " | added="
                        .. totals(d.added)
                        .. " | removed="
                        .. totals(d.removed)
                        .. " | logical="
                        .. tostring(d.logicalItemComparison or "unavailable")
                    for _, side in ipairs({ "added", "removed" }) do
                        for _, x in ipairs(d[side] or {}) do
                            local c = x.descriptor
                            lines[#lines + 1] = "  "
                                .. side
                                .. " x"
                                .. x.count
                                .. " | "
                                .. label(c.name)
                                .. " | "
                                .. label(c.appearanceResource)
                                .. " | "
                                .. label(c.appearanceName)
                                .. " | "
                                .. label(c.meshAppearance)
                                .. " | mask="
                                .. label(c.chunkMask)
                        end
                    end
                end
            end
            return table.concat(lines, "\n")
        end
        return self
    end
    return M
end
