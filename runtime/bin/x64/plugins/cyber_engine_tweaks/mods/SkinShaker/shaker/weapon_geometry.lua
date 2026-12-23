-- SkinShaker's per-rendered-item reconciliation policy. The reusable
-- planner, resource replacement and rollback operations are in IronFixer.
return function(Geometry)
    local Adapter = { plan = Geometry.plan }
    function Adapter.new(resolver, runtime, utils, logger)
        local function log(s, warning)
            if logger then
                if warning then
                    logger.warn("geometry", s)
                else
                    logger.trace("geometry", s)
                end
            else
                print("[SkinShaker] Geometry: " .. s)
            end
        end
        -- Session-only, scalar descriptions; never retain an entity or component.
        local states, count, enabled, sequence = {}, 0, false, 0
        local keyFor = resolver.geometry_key or resolver.mesh_key
        local LIMIT = 64
        local function identity(w)
            if not w or not w:IsAttached() then
                return nil
            end
            local item = utils.item_instance_key(w:GetItemID())
            local entity = tostring(w:GetEntityID().hash):gsub("[Uu][Ll][Ll]$", "")
            if item == "" or entity == "0" then
                return nil
            end
            return entity .. ":" .. item
        end
        local function current()
            local player = Game.GetPlayer()
            return player and player:GetWeaponRight()
        end
        local function drop(id)
            if states[id] then
                states[id] = nil
                count = count - 1
            end
        end
        local function get(id)
            sequence = sequence + 1
            local state = states[id]
            if not state then
                if count >= LIMIT then
                    local oldest, age
                    for key, entry in pairs(states) do
                        if #entry.changes == 0 and (not age or entry.used < age) then
                            oldest, age = key, entry.used
                        end
                    end
                    if oldest then
                        drop(oldest)
                    end
                end
                if count >= LIMIT then
                    return nil
                end
                state = { changes = {} }
                states[id] = state
                count = count + 1
            end
            state.used = sequence
            return state
        end
        local function restore(w, state)
            local result = Geometry.restore(w, state.changes, keyFor, resolver.geometry_cohort)
            state.changes = result.ledger
            for _, pair in ipairs(state.changes) do
                if not pair.reported then
                    log("restore pending: " .. pair.source.name)
                    pair.reported = true
                end
            end
            return result.pending == 0
        end
        local function execute(w, state, plan)
            local result =
                Geometry.execute(w, state.changes, plan, keyFor, resolver.geometry_cohort)
            state.changes = result.ledger
            for _, event in ipairs(result.diagnostics) do
                if event.code == "changed" then
                    log("changed " .. event.source .. " -> " .. event.target)
                elseif event.code == "cohort-changed" then
                    log(
                        "changed geometry cohort ("
                            .. tostring(event.sourceCount)
                            .. "): "
                            .. event.source
                            .. " -> "
                            .. event.target
                    )
                elseif event.code == "rollback-incomplete" then
                    log("rollback incomplete; re-equip the weapon", true)
                elseif event.code == "change-rejected" then
                    log("resource or appearance refused: " .. event.source)
                elseif event.code == "source-unavailable" then
                    log(
                        "geometry source "
                            .. tostring(event.reason)
                            .. ": "
                            .. event.source
                            .. " | source hash "
                            .. tostring(event.sourceHash)
                            .. " | target hash "
                            .. tostring(event.targetHash)
                            .. " | snapshot count "
                            .. tostring(event.sourceCount or "?")
                            .. " | entity "
                            .. tostring(w:GetEntityID().hash)
                    )
                    if
                        resolver.geometry_candidates
                        and (not logger or logger.isEnabled("geometry"))
                    then
                        local ok, rows = pcall(resolver.geometry_candidates, w, event.source)
                        if ok then
                            for _, row in ipairs(rows) do
                                log(
                                    "geometry candidate: "
                                        .. event.source
                                        .. " | hash="
                                        .. row.hash
                                        .. " | class="
                                        .. row.class
                                        .. " | skin="
                                        .. row.binding
                                        .. " | CRUID="
                                        .. row.cruid
                                        .. " | parent="
                                        .. tostring(row.parent)
                                        .. " | app="
                                        .. tostring(row.app)
                                )
                            end
                        end
                    end
                end
            end
            return result.changed, result.skipped
        end
        local function snapshot(w)
            local source = resolver.geometry_snapshot(w)
            -- Injected decals belong to the separate visibility reconciler; never
            -- let a cached extra decal become the source of a geometry replacement.
            if runtime.decals and runtime.decals.filterSource then
                return runtime.decals.filterSource(w, source)
            end
            return source
        end
        local signature = Geometry.signature
        local self = {}
        function self.reset_session()
            states, count, sequence = {}, 0, 0
        end
        function self.enable(value)
            enabled = value == true
            return enabled
        end
        function self.hasWork()
            return count > 0
        end
        function self.isEnabled()
            return enabled
        end
        function self.restore()
            -- Explicit restore also opts out so the poller cannot reapply the test.
            enabled = false
            local w = current()
            local id = identity(w)
            if not id then
                return false
            end
            local state = states[id]
            if not state then
                return true
            end
            if restore(w, state) then
                drop(id)
                return true
            end
            return false
        end
        function self.reconcile(w, variant)
            local id = identity(w)
            if not id then
                return
            end
            local state = states[id]
            local target = enabled and variant and variant ~= "" and resolver.geometry(variant)
                or nil
            if state and state.manual and not enabled then
                return
            end
            if not target then
                if state and restore(w, state) then
                    drop(id)
                end
                return
            end
            state = get(id)
            if not state then
                return
            end
            if state.variant ~= variant or state.manual then
                if not restore(w, state) then
                    return true
                end
                state.variant, state.manual, state.signature, state.previous, state.done, state.retries =
                    variant, false, nil, nil, false, 0
            end
            local source = snapshot(w)
            local sig = signature(source)
            if sig == "" then
                return
            end
            -- Wait for two matching assemblies; native weapon parts arrive in stages.
            if state.previous ~= sig then
                state.previous = sig
                state.retries = 0
                return true
            end
            if state.done and state.signature == sig then
                return
            end
            -- An assembly can be rebuilt in-place. If its known changed slots are
            -- already back to original, restore treats those as complete.
            if #state.changes > 0 then
                if not restore(w, state) then
                    return true
                end
                source = snapshot(w)
            end
            local plan, _, unmatched = Geometry.plan(source, target)
            local changed, skipped = execute(w, state, plan)
            if not logger or logger.isEnabled("geometry") then
                local actual = resolver.geometry_snapshot(w)
                for name, entry in pairs(unmatched) do
                    if actual[name] and actual[name].hashKey == entry.hashKey then
                        log("target already present (excluded from replacements): " .. name)
                    else
                        log(
                            "target not paired for replacement; may need assembly addition: "
                                .. name
                        )
                    end
                end
            end
            -- Save the post-change signature to avoid repeatedly swapping geometry.
            state.signature = signature(snapshot(w))
            state.previous = state.signature
            -- A partially assembled preview can temporarily expose ambiguous sources.
            -- Retry only an entirely skipped replacement pass, not refused mutations
            -- or partially successful plans; topology changes also invalidate done.
            if skipped > 0 and skipped == #plan and changed == 0 and (state.retries or 0) < 2 then
                state.retries = (state.retries or 0) + 1
                state.done = false
            else
                state.done = true
            end
            return not state.done
        end
        function self.test(apply)
            local w = current()
            local id = identity(w)
            if not id then
                log("draw the intended weapon")
                return false
            end
            local existing = states[id]
            if existing and #existing.changes > 0 then
                log("restore previous test first")
                return false
            end
            local variant = runtime.current(w:GetItemID())
            local target = resolver.geometry(variant)
            if not target then
                log("select and resolve the target finish first")
                return false
            end
            local plan, unusedSource, unusedTarget = Geometry.plan(snapshot(w), target)
            for _, pair in ipairs(plan) do
                log(pair.source.name .. " -> " .. pair.target.name)
            end
            for name in pairs(unusedSource) do
                log("unmatched source: " .. name)
            end
            for name in pairs(unusedTarget) do
                log("unmatched target: " .. name)
            end
            if not apply then
                log("dry run; " .. #plan .. " candidate replacements")
                return #plan
            end
            local state = get(id)
            if not state then
                return false
            end
            state.manual = true
            local changed = execute(w, state, plan)
            return changed
        end
        return self
    end
    return Adapter
end
