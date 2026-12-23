-- Orchestration only: owned data sets the desired logical composition;
-- native callbacks establish visual readiness. Never synthesize attachments.
return function(model, refresh, weapon, scope, changes, ports, muzzle)
    local function key(entity)
        return entity and tostring(entity:GetEntityID().hash)
    end
    return function(job)
        local id, expected = job.id, job.changes
        local ts, player, puppet = ports.context()
        if
            not ts
            or not player
            or not puppet
            or not puppet:IsAttached()
            or job.puppet ~= key(puppet)
        then
            return true, "preview-context-lost"
        end
        local owned = model.itemData(player, id)
        if not changes.ownedMatches(owned, expected) then
            return true, "owned-data-changed"
        end
        local function ownedMatches(data)
            return changes.ownedMatches(data, expected)
        end
        local function previewMatches(data)
            return changes.previewMatches(data, expected)
        end

        local preview, data = weapon.attachmentPreview(id)
        local same, reason = previewMatches(data)
        local entitySame, entityReason
        if preview then
            entitySame, entityReason = previewMatches(preview:GetItemData())
        end
        local current = key(preview)
        local ready = preview and job.readyEntity == current
        -- A pre-existing attached, non-spawning puppet can already be current
        -- without emitting a new Reassemble. New entities still need the native
        -- readiness signal (logical item data can precede populated components).
        local existing = preview
            and job.stage == "inspect"
            and job.previousEntity == current
            and not ports.spawning(ts, puppet)
        -- If the same entity hosted a skinned scope being replaced, its native
        -- housing may retain our override. Rebuild that representation rather
        -- than guessing the replacement instance's original finish.
        local reset = preview and job.resetEntity == current
        if preview and not reset and (ready or existing) and same and entitySame then
            weapon.reconcileAttachmentPreview(id, preview, data)
            local _, scopeID = model.installedPart(owned, "AttachmentSlots.Scope")
            scope.reconcileAttachmentPreview(preview, scopeID)
            if muzzle then
                local _, muzzleID = model.installedPart(owned, "AttachmentSlots.PowerModule")
                muzzle.reconcileAttachmentPreview(preview, muzzleID)
            end
            job.readiness = ready and "native-reassembly" or "existing-current"
            job.stage = "complete"
            return true, "reconciled"
        end

        if job.stage == "retiring" then
            -- The isolated detach may retire before the registered event is
            -- delivered. One event-queued dispatch can verify direct absence of
            -- that exact entity; if still present, wait for the lifecycle signal.
            if not job.retired and not ports.retired(job.token.entity) then
                return false, "awaiting-retirement"
            end
            job.stage = "awaiting-assembly"
            local result = refresh.finishPreviewCopy(
                ts,
                puppet,
                player,
                id,
                job.token,
                ports.match,
                ownedMatches,
                previewMatches
            )
            job.copyRefresh = result.status
            job.token = nil
            if not result.ok and result.status ~= "slot-busy" then
                return true, "copy-refresh-failed"
            end
            -- A native UI spawn may have won the slot; do not fight it.
            return false, "awaiting-reassembly"
        end
        if job.stage == "awaiting-assembly" then
            return false, "awaiting-reassembly"
        end
        if not preview then
            return false, "awaiting-preview"
        end
        if reason == "unknown" or entityReason == "unknown" then
            return false, "awaiting-preview-data"
        end
        if same and entitySame and not reset then
            return false, "awaiting-reassembly"
        end
        if reason ~= "stale" and entityReason ~= "stale" and not reset then
            return false, "awaiting-preview-data"
        end

        -- A stale copy/entity or possible retained cosmetic override requires
        -- a native refresh. Arm retirement before detaching.
        local result = refresh.beginPreviewCopy(
            ts,
            puppet,
            player,
            preview,
            id,
            ports.match,
            ownedMatches,
            previewMatches,
            function(token)
                job.token = token
                job.stage = "retiring"
                ports.watch(token.entity)
            end,
            reset == true
        )
        job.copyRefresh = result.status
        if result.ok then
            if result.token then
                job.dispatchNext = true
            end
            return false,
                result.status == "already-current" and "awaiting-reassembly"
                    or "awaiting-retirement"
        end
        if result.status == "slot-spawning" or result.status == "preview-changed" then
            return false, "awaiting-preview"
        end
        return true, "copy-refresh-failed"
    end
end
