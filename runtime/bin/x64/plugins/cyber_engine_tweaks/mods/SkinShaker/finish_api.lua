-- Slot-based entry points for the isolation build. The native palette picker
-- will use exact ItemIDs instead; no inventory replacements or legacy fallback.
return function(reader, parts, weapon, scope, catalogue, muzzle)
    local api = {}
    local function slot_entry(slot)
        local entry, err = reader.slot(slot)
        if not entry then
            return nil, err
        end
        return entry
    end
    local function formatted(options)
        local lines = { "original | Original appearance" }
        for _, v in ipairs(options or {}) do
            lines[#lines + 1] = v.id .. " | " .. v.label
        end
        return table.concat(lines, "\n")
    end
    function api.weapon_looks(slot)
        local entry, err = slot_entry(slot)
        if not entry then
            return err
        end
        local record = type(entry.itemID) ~= "string" and (entry.itemID.id or entry.itemID.tdbid)
        local variants
        if record and catalogue.GetVariantsById then
            variants = catalogue.GetVariantsById(record)
            if #variants == 0 then
                variants = catalogue.GetIconicVariantsById(record)
            end
        else
            variants = catalogue.GetVariants(entry.baseId)
            if #variants == 0 then
                variants = catalogue.GetIconicVariants(entry.baseId)
            end
        end
        return formatted(variants)
    end
    function api.weapon_skin(slot, target)
        local entry, err = slot_entry(slot)
        if not entry then
            return { ok = false, message = err }
        end
        return weapon.select(entry, target)
    end
    local function fitted_scope(slot)
        local entry, err = slot_entry(slot)
        if not entry then
            return nil, err
        end
        local player = Game.GetPlayer()
        local data = Game.GetTransactionSystem():GetItemData(player, entry.itemID)
        local fitted = scope.fitted(data)
        if not fitted then
            return nil, "No supported fitted scope."
        end
        return fitted
    end
    function api.scope_looks(slot)
        local fitted, err = fitted_scope(slot)
        if not fitted then
            return err
        end
        local variants = catalogue.AttachmentVariants(fitted.record)
        if not variants or #variants == 0 then
            return "original | Original appearance\nNo available cosmetic records for "
                .. tostring(fitted.record)
                .. ". Run scope_diagnostics("
                .. tostring(slot)
                .. ")."
        end
        return formatted(variants)
    end
    function api.scope_diagnostics(slot)
        local fitted, err = fitted_scope(slot)
        if not fitted then
            return err
        end
        local candidates = catalogue.AttachmentCandidates(fitted.record) or {}
        local options = catalogue.AttachmentVariants(fitted.record) or {}
        local lines = {
            "Fitted scope: " .. tostring(fitted.record),
            "Candidates: " .. #candidates .. " | Available: " .. #options,
        }
        local visible = {}
        for _, v in ipairs(options) do
            visible[v.id] = true
        end
        for _, v in ipairs(candidates) do
            lines[#lines + 1] = v.id
                .. " | "
                .. (visible[v.id] and v.provenance or "covered or filtered")
        end
        return table.concat(lines, "\n")
    end
    function api.scope_skin(slot, target)
        local entry, err = slot_entry(slot)
        if not entry then
            return { ok = false, message = err }
        end
        return scope.select(entry, target)
    end
    function api.muzzle_looks(slot)
        local entry, err = slot_entry(slot)
        if not entry then
            return err
        end
        local player = Game.GetPlayer()
        local fitted = muzzle
            and player
            and muzzle.fitted(Game.GetTransactionSystem():GetItemData(player, entry.itemID))
        if not fitted then
            return "No supported fitted muzzle."
        end
        return formatted(catalogue.AttachmentVariants(fitted.record))
    end
    function api.muzzle_skin(slot, target)
        local entry, err = slot_entry(slot)
        if not entry then
            return { ok = false, message = err }
        end
        if not muzzle then
            return { ok = false, message = "Muzzle support unavailable." }
        end
        return muzzle.select(entry, target)
    end
    return api
end
