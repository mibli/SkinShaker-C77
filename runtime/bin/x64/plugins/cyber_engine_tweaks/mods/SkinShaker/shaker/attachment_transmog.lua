-- Shared runtime-only attachment finishes. The REDscript catalogue resolves
-- opaque selection IDs; IronFixer applies only relative live capabilities.
return function(utils, model, logger, iron, resolver, sourceIDs, profile)
    local Runtime = { previewStatus = "idle" }
    local kind = profile.kind
    local slot = profile.slot
    local function family(part)
        if not part then
            return nil
        end
        local entry = SSAttachmentCatalogue.Family(part.record)
        if entry and entry.role == kind then
            return entry
        end
    end
    local function base_model(part)
        local entry = family(part)
        return entry and entry.model
    end

    local reportedErrors = {}
    local missingProviders = {}
    local resetRequested = {}

    local function state()
        return Game.GetScriptableSystemsContainer():Get("SSRuntimeAttachmentSystem")
    end

    local function fitted_part(data)
        if not data then
            return nil
        end
        local observed, id = model.installedPart(data, slot)
        if not observed or observed.status ~= "observed" or not id then
            return nil
        end
        local part = { itemID = id, record = ItemID.GetTDBID(id) }
        if family(part) then
            return part
        end
    end

    local function resolve_choice(part, target)
        local entry = family(part)
        if not entry or type(target) ~= "string" or target == "" then
            return nil
        end
        local option = SSAttachmentCatalogue.Resolve(part.record, target)
        if option then
            return entry.model, option.tag
        end
    end

    local function resolve_look(part, system)
        if not part then
            return nil
        end
        return resolve_choice(part, system:VariantName(part.itemID))
    end

    local function apply_to_entity(entity, part, system, context)
        if not entity or not entity:IsAttached() then
            return
        end
        if not part then
            return
        end
        local key = utils.item_instance_key(part.itemID)
        if key == "" then
            return
        end
        local reset = resetRequested[key]
        local resetting = reset and reset[context]
        local model, tag = resolve_look(part, system)
        if resetting then
            model, tag = base_model(part), nil
        end
        if not model then
            return
        end
        local report = resolver.apply(entity, model, tag, iron)
        if
            resetting
            and report.status == "observed"
            and report.failed == 0
            and report.unsupported == 0
        then
            reset[context] = nil
            if not next(reset) then
                resetRequested[key] = nil
            end
        end
        if report.status == "unavailable" and not missingProviders[model] then
            missingProviders[model] = true
            if logger then
                logger.trace("scope", "native " .. kind .. " provider unavailable for " .. model)
            end
        elseif report.failed > 0 and not reportedErrors[model .. ":change-rejected"] then
            reportedErrors[model .. ":change-rejected"] = true
            if logger then
                logger.warn("scope", "IronFixer rejected a mesh appearance for " .. model)
            end
        end
    end

    Runtime.fitted = fitted_part
    function Runtime.hasPreference(partID)
        local system = state()
        return partID ~= nil
                and (resetRequested[utils.item_instance_key(partID)] ~= nil or (system and system:VariantName(
                    partID
                ) ~= ""))
            or false
    end

    -- The attachment-change callback passes the real owned part instance.
    -- No model/name fallback to a different weapon's part.
    function Runtime.reconcileAttachmentPreview(entity, partID)
        if not partID then
            return
        end
        local system = state()
        if not system or (not system:HasPreferences() and next(resetRequested) == nil) then
            return
        end
        apply_to_entity(
            entity,
            { itemID = partID, record = ItemID.GetTDBID(partID) },
            system,
            "inventory"
        )
    end

    local function item_data(ts, owner, entity)
        local data = ts:GetItemData(owner, entity:GetItemID())
        return data
    end

    local function preview_part(ts, preview, entity, liveWeapon)
        local part = fitted_part(ts:GetItemData(preview, entity:GetItemID()))
        local candidates = {}
        if sourceIDs then
            for _, id in ipairs(sourceIDs() or {}) do
                candidates[#candidates + 1] = id
            end
        end
        if liveWeapon then
            candidates[#candidates + 1] = liveWeapon:GetItemID()
        end
        local source, reason = iron.previewSource(
            ts,
            entity:GetItemID(),
            candidates,
            utils.item_instance_key,
            function(expected, actual)
                return IronFixerPreviewIdentity.Matches(expected, actual)
            end
        )
        if reason == "ambiguous-preview" then
            return nil
        end
        if source then
            local original = fitted_part(ts:GetItemData(Game.GetPlayer(), source))
            local entityPart = fitted_part(entity:GetItemData())
            -- A native reconstruction lease owns the copy lifecycle, not cosmetic
            -- application. Both native observations must still agree with the
            -- exact owned instance before touching the currently mounted preview.
            if not part or not original or not entityPart then
                return nil
            end
            local key = utils.item_instance_key(original.itemID)
            if
                key == ""
                or key ~= utils.item_instance_key(part.itemID)
                or key ~= utils.item_instance_key(entityPart.itemID)
            then
                return nil
            end
            return original
        end
        -- Unmatched preview can only use an actual stored part identity, never
        -- borrow a selection from the drawn weapon by model.
        local entityPart = fitted_part(entity:GetItemData())
        if not part or not entityPart then
            return nil
        end
        local key = utils.item_instance_key(part.itemID)
        if key == "" or key ~= utils.item_instance_key(entityPart.itemID) then
            return nil
        end
        return part
    end

    local function refresh()
        local player = Game.GetPlayer()
        if not player then
            return "player-unavailable"
        end
        local system = state()
        if not system or (not system:HasPreferences() and next(resetRequested) == nil) then
            return "idle"
        end
        local ts = Game.GetTransactionSystem()
        if not ts then
            return "transaction-unavailable"
        end
        local right = TweakDBID.new("AttachmentSlots.WeaponRight")
        local weapon = ts:GetItemInSlot(player, right)
        local part
        if weapon then
            part = fitted_part(item_data(ts, player, weapon))
            local entityPart = fitted_part(weapon:GetItemData())
            if
                part
                and entityPart
                and utils.item_instance_key(part.itemID)
                    == utils.item_instance_key(entityPart.itemID)
            then
                apply_to_entity(weapon, part, system, "world")
            end
        end

        local defs = Game.GetAllBlackboardDefs()
        local boards = Game.GetBlackboardSystem()
        local ui = defs and defs.UI_System
        local board = boards and ui and boards:Get(ui)
        if not board or not board:GetBool(ui.IsInMenu) then
            return "menu-closed"
        end
        local ps = Game.GetPlayerSystem()
        local preview = ps and ps:GetInventoryPuppet()
        if not preview then
            return "puppet-unavailable"
        end
        if not preview:IsAttached() then
            return "puppet-detached"
        end

        -- Logical identity can be current before the native slot is visually
        -- ready. Yield this event, not the reconstruction lease; existing
        -- menu/assembly signals will schedule the next ordinary reconciliation.
        -- Do not even read the preview slot while native spawning is in flight.
        local spawning = ts:IsSlotSpawningAnyItem(preview, right)
        if spawning == true then
            return "slot-spawning"
        end
        if spawning ~= false then
            return "slot-readiness-unavailable"
        end
        local previewWeapon = ts:GetItemInSlot(preview, right)
        if not previewWeapon then
            return "weapon-unavailable"
        end
        if not previewWeapon:IsAttached() then
            return "weapon-detached"
        end
        local previewPart = preview_part(ts, preview, previewWeapon, weapon)
        if not previewPart then
            return "identity-unresolved"
        end
        apply_to_entity(previewWeapon, previewPart, system, "inventory")
        return "eligible"
    end

    local function report_error(err)
        local message = tostring(err)
        if not reportedErrors[message] then
            reportedErrors[message] = true
            if logger then
                logger.warn("scope", message)
            else
                print("[SkinShaker] Attachment transmog: " .. message)
            end
        end
    end

    local dirty = false
    function Runtime.invalidate()
        dirty = true
    end
    function Runtime.cancel()
        dirty = false
        resetRequested = {}
        Runtime.previewStatus = "idle"
    end
    function Runtime.tick()
        if not dirty then
            return false
        end
        dirty = false
        Runtime.workCount = (Runtime.workCount or 0) + 1
        local ok, result = pcall(refresh)
        Runtime.previewStatus = ok and result or "refresh-error"
        if not ok then
            report_error(result)
        end
        return true
    end

    function Runtime.select(weapon, target, label)
        if target == "original" then
            local ok = Runtime.forget(weapon.itemID)
            return {
                ok = ok,
                message = ok and ("Original " .. kind .. " finish requested.")
                    or ("No supported fitted " .. kind .. "."),
            }
        end
        local system = state()
        if not system then
            return { ok = false, message = "Attachment transmog storage unavailable." }
        end
        local player = Game.GetPlayer()
        local part = player
            and fitted_part(Game.GetTransactionSystem():GetItemData(player, weapon.itemID))
        local model, tag = resolve_choice(part, target)
        if not model then
            return { ok = false, message = "Finish is not declared for the fitted " .. kind .. "." }
        end
        if not system:Remember(part.itemID, target) then
            return { ok = false, message = "Could not store " .. kind .. " finish." }
        end
        resetRequested[utils.item_instance_key(part.itemID)] = nil
        Runtime.invalidate()
        return { ok = true, message = "Runtime " .. kind .. " finish: " .. (label or tag) }
    end

    -- Explicit reset even when this was the last saved preference. Keep only
    -- unresolved context flags for this exact instance until a relevant event
    -- exposes it, or session cancellation; no entity refs and no polling.
    function Runtime.forget(weaponID)
        local player = Game.GetPlayer()
        local system = state()
        if not player or not system then
            return false
        end
        local part = fitted_part(Game.GetTransactionSystem():GetItemData(player, weaponID))
        if not part or not base_model(part) then
            return false
        end
        local key = utils.item_instance_key(part.itemID)
        if key == "" then
            return false
        end
        system:Forget(part.itemID)
        resetRequested[key] = { world = true, inventory = true }
        Runtime.invalidate()
        return true
    end

    return Runtime
end
