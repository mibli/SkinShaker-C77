-- Inventory operations authorize a single job; native lifecycle signals
-- schedule one-shot delivery outside the engine callback stack.
return function(model, ports)
    local A = {}
    local slots = { "AttachmentSlots.Scope", "AttachmentSlots.PowerModule" }
    local frames, pending, installed = {}, nil, false
    local last = { status = "idle", changes = {} }
    local hooks = {}
    local delivering, scheduled = false, false
    local function value(field)
        return field and field.status == "available" and field.value or nil
    end
    local function snapshot(data)
        local result, ids = {}, {}
        if not data then
            return result, ids
        end
        for _, slot in ipairs(slots) do
            local observed, native = model.installedPart(data, slot)
            if observed.status == "not-observed" then
                result[slot] = { status = "empty" }
            elseif observed.status == "observed" then
                local item = value(observed.matches[1].item)
                local record = item and value(item.record)
                local hash = item and value(item.combinedHash)
                if record and record.key and hash then
                    result[slot] = {
                        status = "installed",
                        key = hash,
                        record = record.key,
                        seed = value(item.rngSeed),
                    }
                    ids[slot] = native
                end
            end
        end
        return result, ids
    end
    local function equal(a, b)
        return a
            and b
            and a.status == b.status
            and a.key == b.key
            and a.record == b.record
            and (not a.seed or not b.seed or a.seed == b.seed)
    end
    local function compare(before, after)
        local changes = {}
        for _, slot in ipairs(slots) do
            local a, b = before[slot], after[slot]
            if a and b and not equal(a, b) then
                changes[#changes + 1] = { slot = slot, before = a, after = b }
            end
        end
        return changes
    end
    -- Native scope and muzzle copies preserved the owned part hash and seed.
    -- Record equality alone is insufficient for a same-model instance swap.
    function A.previewMatches(data, expected)
        local observed = snapshot(data)
        local stale = false
        for _, change in ipairs(expected) do
            local actual, wanted = observed[change.slot], change.after
            if not actual then
                return false, "unknown"
            end
            if not equal(actual, wanted) then
                stale = true
            end
        end
        if stale then
            return false, "stale"
        end
        return true
    end
    function A.ownedMatches(data, expected)
        local observed = snapshot(data)
        for _, change in ipairs(expected) do
            if not equal(observed[change.slot], change.after) then
                return false
            end
        end
        return true
    end
    local function complete(status, detail)
        last.status = status
        last.detail = detail
        pending = nil
        scheduled = false
        pcall(ports.disarm)
        if A.onComplete then
            pcall(A.onComplete, status)
        end
    end

    -- A single queued turn of the existing CET update callback. No repeated
    -- reads while pending; only a new engine signal queues another turn.
    function A.flush()
        if not scheduled or delivering or not pending then
            return
        end
        scheduled = false
        local valid, open = pcall(function()
            return ports.enabled() and ports.inventoryOpen()
        end)
        if not valid then
            complete("refresh-error", tostring(open))
            return
        end
        if not open then
            A.clear()
            return
        end
        local job = pending
        delivering = true
        local ok, done, status = pcall(ports.refresh, job)
        delivering = false
        if pending ~= job then
            return
        end
        last.copyRefresh = job.copyRefresh
        last.stage = job.stage
        last.readiness = job.readiness
        if not ok then
            complete("refresh-error", tostring(done))
            return
        end
        last.status = status or (done and "refreshed" or "awaiting-preview")
        if done then
            complete(last.status)
        elseif job.dispatchNext then
            job.dispatchNext = nil
            scheduled = true
        end
    end

    function A.nativeReady(entity)
        if not pending or not entity then
            return
        end
        pending.readyEntity = tostring(entity.hash)
        scheduled = true
    end
    function A.nativeRetired(entity)
        if
            not pending
            or not pending.token
            or not entity
            or tostring(entity.hash) ~= tostring(pending.token.entity.hash)
        then
            return
        end
        pending.retired = true
        scheduled = true
    end
    function A.nativeAborted(reason)
        if pending then
            complete("native-aborted", tostring(reason))
        end
    end
    local function before(owner, id, slot)
        local frame = {}
        frames[#frames + 1] = frame
        -- Swap can call remove/install internally. Capture only the outer
        -- operation and compare its final result, not intermediate empty slots.
        if
            #frames ~= 1
            or not ports.enabled()
            or not ports.inventoryOpen()
            or not ports.isPlayer(owner, id)
            or not ports.slotRelevant(slot)
        then
            return
        end
        frame.id = id
        frame.owner = owner
        local ids
        frame.before, ids = snapshot(model.itemData(owner, id))
        frame.previewEntity = ports.previewEntity(id)
        frame.skinned = {}
        if frame.previewEntity then
            for slot, part in pairs(ids) do
                if ports.attachmentSkinned then
                    frame.skinned[slot] = ports.attachmentSkinned(part)
                elseif slot == slots[1] and ports.scopeSkinned then
                    frame.skinned[slot] = ports.scopeSkinned(part)
                end
            end
        end
    end
    local function after()
        local frame = table.remove(frames)
        if not frame or not frame.before or not ports.enabled() or not ports.inventoryOpen() then
            return
        end
        local final = snapshot(model.itemData(frame.owner, frame.id))
        local changes = compare(frame.before, final)
        if #changes == 0 then
            return
        end
        -- The latest exact owned item state supersedes earlier changes. Preserve
        -- an already-detached copy lease for the same item, never detach twice.
        local expected = {}
        for _, slot in ipairs(slots) do
            if final[slot] then
                expected[#expected + 1] = { slot = slot, after = final[slot] }
            end
        end
        local resetEntity
        for _, change in ipairs(changes) do
            if frame.skinned[change.slot] then
                resetEntity = frame.previewEntity
            end
        end
        local key = ports.key(frame.id)
        local same = pending
            and ports.key(pending.id) == key
            and pending.stage ~= "awaiting-assembly"
        last = { status = "changed", item = key, changes = changes }
        if #expected ~= #slots then
            complete("attachment-data-unavailable")
            return
        end
        if same then
            pending.changes = expected
            pending.readyEntity = nil
            pending.resetEntity = resetEntity or pending.resetEntity
        else
            if pending then
                pcall(ports.disarm)
            end
            pending = {
                id = frame.id,
                changes = expected,
                stage = "inspect",
                previousEntity = frame.previewEntity,
                resetEntity = resetEntity,
            }
            local ok, armed, puppet = pcall(ports.arm, frame.id)
            if
                not ok
                or not armed
                or not hooks.nativeReady
                or not hooks.nativeRetired
                or not hooks.nativeAborted
            then
                complete("native-unavailable", not ok and tostring(armed) or nil)
                return
            end
            pending.puppet = puppet
        end
        scheduled = true
    end
    function A.clear()
        if pending then
            complete("cancelled")
        end
        pending = nil
        scheduled = false
        frames = {}
    end
    function A.isPending(id)
        return pending ~= nil and ports.key(pending.id) == ports.key(id)
    end
    function A.status()
        return {
            status = last.status,
            item = last.item,
            changes = last.changes,
            detail = last.detail,
            pending = pending ~= nil,
            hooks = hooks,
            copyRefresh = last.copyRefresh,
            stage = last.stage,
            readiness = last.readiness,
        }
    end
    function A.install()
        if installed then
            return true
        end
        for _, method in ipairs({ "InstallItemPart", "RemoveItemPart", "SwapItemPart" }) do
            local remove = method == "RemoveItemPart"
            local registered = false
            local okBefore = pcall(
                ports.before,
                "ItemModificationSystem",
                method,
                function(_, owner, id, partOrSlot, slot)
                    if not registered then
                        return
                    end
                    local ok, err = pcall(before, owner, id, remove and partOrSlot or slot)
                    if not ok then
                        last.status = "callback-error"
                        last.detail = tostring(err)
                    end
                end
            )
            local okAfter = pcall(ports.after, "ItemModificationSystem", method, function()
                if not registered then
                    return
                end
                local ok, err = pcall(after)
                if not ok then
                    last.status = "callback-error"
                    last.detail = tostring(err)
                end
            end)
            registered = okBefore and okAfter
            hooks[method] = registered
        end
        -- Native service is armed only for the exact pending preview. These
        -- observation endpoints carry value IDs, never retained entity handles.
        hooks.nativeReady = pcall(
            ports.after,
            "IFInventoryPreviewLifecycle",
            "Ready",
            function(_, id)
                A.nativeReady(id)
            end
        )
        hooks.nativeRetired = pcall(
            ports.after,
            "IFInventoryPreviewLifecycle",
            "Retired",
            function(_, id)
                A.nativeRetired(id)
            end
        )
        hooks.nativeAborted = pcall(
            ports.after,
            "IFInventoryPreviewLifecycle",
            "Aborted",
            function(_, reason)
                A.nativeAborted(reason)
            end
        )
        hooks.defaultMode =
            pcall(ports.before, "gameuiInventoryGameController", "OpenDefaultMode", A.clear)
        hooks.uninitialize =
            pcall(ports.before, "InventoryItemModeLogicController", "OnUninitialize", A.clear)
        installed = true
        return true
    end
    return A
end
