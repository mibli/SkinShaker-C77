-- Runtime weapon finishes. No inventory transactions or resource replacement.
-- Typed donor identity and catalogue membership are the authority.
local function same_record(a, b)
    return a
        and b
        and tostring(a.hash) == tostring(b.hash)
        and tostring(a.length) == tostring(b.length)
end

-- Use the exact same catalogue and typed record IDs as the picker.
local function item_record(itemID)
    local ok, id = pcall(function()
        if ItemID and ItemID.GetTDBID then
            return ItemID.GetTDBID(itemID)
        end
        return itemID.id or itemID.tdbid
    end)
    return ok and id or nil
end

local function native_key(id)
    if not id then
        return nil
    end
    local ok, known = pcall(function()
        return SSNativeWeapons.IsKnown(id)
    end)
    if ok and known then
        return "native:"
            .. string.format("%.0f", tonumber(id.hash) + tonumber(id.length) * 4294967296)
    end
end

local function catalogue_option(baseId, target, itemID)
    local record = item_record(itemID)
    local getters = record
            and {
                function()
                    return SSInventoryVariants.GetVariantsById(record)
                end,
                function()
                    return SSInventoryVariants.GetIconicVariantsById(record)
                end,
            }
        or {
            function()
                return SSInventoryVariants.GetVariants(baseId)
            end,
            function()
                return SSInventoryVariants.GetIconicVariants(baseId)
            end,
        }
    for _, getter in ipairs(getters) do
        local ok, variants = pcall(getter)
        if ok then
            for _, variant in ipairs(variants or {}) do
                if variant.id == target then
                    return variant
                end
            end
        end
    end
end

return function(utils, weaponData, resolver, logger, iron)
    local Runtime = { sessionEpoch = 0 }
    local dirty, remaining, due = true, 0, 0
    function Runtime.invalidate()
        dirty, remaining, due = true, 8, 0
    end
    function Runtime.cancel()
        dirty, remaining, due = false, 0, 0
    end
    local bank = iron.newAppearanceBank(function(hash)
        return Game.GetResourceDepot():LoadResource(hash)
    end, 256)
    local appearances = bank.names
    local name_string = iron.name
    local reported = {}
    local variantKeys = {}

    local function report_once(message, warning)
        if not reported[message] then
            reported[message] = true
            if logger then
                if warning then
                    logger.warn("weapon", message)
                else
                    logger.trace("weapon", message)
                end
            else
                print("[SkinShaker] Weapon transmog: " .. message)
            end
        end
    end

    local function state()
        local container = Game.GetScriptableSystemsContainer()
        return container and container:Get("SSRuntimeWeaponSystem")
    end

    -- SkinShaker requests the donor; IronFixer checks and applies its mesh map.
    local function inspect_assembly(entity, data, variant, change)
        if not entity or not data or not entity:IsAttached() or not variant or variant == "" then
            return 0, false
        end
        local map = resolver.get(variant)
        if not map then
            resolver.request(variant)
            return nil, false -- donor callback will invalidate
        end
        local report = iron.reconcileMap(entity, map, bank, resolver.mesh_key, change)
        for _, rejected in ipairs(report.rejected) do
            report_once("mesh refused " .. rejected.appearance .. " on " .. rejected.key, true)
        end
        return report.compatible, report.pending
    end

    local function apply(entity, data, variant)
        local geometryPending = Runtime.geometry
            and Runtime.geometry.reconcile(entity, variant) == true
        if not variant or variant == "" then
            return geometryPending
        end
        local count, pending = inspect_assembly(entity, data, variant, true)
        if count == 0 and not pending then
            report_once(
                "no compatible meshes for "
                    .. variant
                    .. " on "
                    .. utils.base_id_from_item_id(entity:GetItemID())
            )
        end
        return pending or geometryPending
    end

    -- A copied preview must correspond to this exact inventory item.
    -- Absence of a rendered assembly is normal for an inventory item.
    local function ui_board()
        local defs = Game.GetAllBlackboardDefs()
        local system = Game.GetBlackboardSystem()
        local ui = defs and defs.UI_System
        return system and ui and system:Get(ui), ui
    end

    -- A save reload can temporarily leave the player or UI blackboard undefined.
    -- Missing world context is not a request to discard an armed decal plan.
    function Runtime.ready()
        if not Game.GetPlayer() or not state() or not Game.GetTransactionSystem() then
            return false
        end
        local board = ui_board()
        return not not board
    end

    function Runtime.owns(id)
        local player, ts = Game.GetPlayer(), Game.GetTransactionSystem()
        return player and ts and ts:HasItem(player, id) or false
    end

    function Runtime.menuOpen()
        local board, ui = ui_board()
        return board and board:GetBool(ui.IsInMenu) == true or false
    end

    function Runtime.preview()
        if not Runtime.menuOpen() then
            return nil
        end
        local system = Game.GetPlayerSystem()
        local puppet = system and system:GetInventoryPuppet()
        local ts = Game.GetTransactionSystem()
        if not puppet or not puppet:IsAttached() or not ts then
            return nil
        end
        return ts:GetItemInSlot(puppet, TweakDBID.new("AttachmentSlots.WeaponRight")), puppet
    end

    -- Preview copies can have a different ItemID. Map only the currently
    -- displayed entity to one unambiguous original equipped inventory instance.
    function Runtime.previewOriginalID(w)
        if not w then
            return nil
        end
        local preview = Runtime.preview()
        if not preview or not preview.GetEntityID or not w.GetEntityID then
            return nil
        end
        local hash = preview:GetEntityID().hash
        if
            not hash
            or tostring(hash):gsub("[Uu][Ll][Ll]$", "") == "0"
            or tostring(hash) ~= tostring(w:GetEntityID().hash)
        then
            return nil
        end
        local id = w:GetItemID()
        if Runtime.owns(id) then
            return id
        end
        return iron.previewSource(
            Game.GetTransactionSystem(),
            id,
            Runtime.equippedIDs(),
            utils.item_instance_key,
            function(expected, actual)
                return IronFixerPreviewIdentity.Matches(expected, actual)
            end
        )
    end

    local function selected_assembly(player, ts, id)
        local key = utils.item_instance_key(id)
        local weapon = player:GetWeaponRight()
        if
            weapon
            and weapon:IsAttached()
            and key ~= ""
            and key == utils.item_instance_key(weapon:GetItemID())
        then
            return weapon
        end
        local preview = Runtime.preview()
        if preview then
            local previewKey = utils.item_instance_key(preview:GetItemID())
            local expected = utils.item_instance_key(ts:CreatePreviewItemID(id))
            if previewKey ~= "" and (previewKey == key or previewKey == expected) then
                return preview
            end
        end
    end

    function Runtime.assemblyFor(id)
        local player = Game.GetPlayer()
        local ts = Game.GetTransactionSystem()
        return player and ts and selected_assembly(player, ts, id)
    end

    -- Resolve only the exact visible inventory preview. A stale copy may
    -- need replacement; never alter the player's mounted attachments.
    function Runtime.attachmentPreview(original, eventEntity)
        local preview, puppet = Runtime.preview()
        if not preview or not preview:IsAttached() then
            return nil
        end
        if
            eventEntity
            and tostring(eventEntity:GetEntityID().hash) ~= tostring(preview:GetEntityID().hash)
        then
            return nil
        end
        local ts = Game.GetTransactionSystem()
        local actual = preview:GetItemID()
        local mapped, reason = Runtime.previewOriginalID(preview)
        if reason == "ambiguous-preview" then
            return nil
        end
        local wanted = utils.item_instance_key(original)
        if mapped then
            if utils.item_instance_key(mapped) ~= wanted then
                return nil
            end
        else
            local expected = ts:CreatePreviewItemID(original)
            local actualKey = utils.item_instance_key(actual)
            if actualKey ~= wanted and actualKey ~= utils.item_instance_key(expected) then
                local ok, match = pcall(function()
                    return IronFixerPreviewIdentity.Matches(expected, actual)
                end)
                if not ok or not match then
                    return nil
                end
            end
        end
        return preview, ts:GetItemData(puppet, actual), puppet
    end

    function Runtime.reconcileAttachmentPreview(original, preview, data)
        local variant = Runtime.current(original)
        if
            Runtime.decals
            and Runtime.decals.deferPreview
            and Runtime.decals.deferPreview(original, variant)
        then
            return
        end
        if apply(preview, data, variant) then
            Runtime.invalidate()
        end
    end

    local function refresh()
        local player = Game.GetPlayer()
        if not player then
            return
        end
        local system = state()
        if
            not system
            or (
                not system:HasPreferences()
                and not (Runtime.geometry and Runtime.geometry.hasWork())
            )
        then
            return
        end
        local ts = Game.GetTransactionSystem()
        if not ts then
            return
        end
        local weapon = player:GetWeaponRight()
        local liveID = weapon and weapon:GetItemID()
        local pending = false
        if liveID then
            pending = apply(weapon, ts:GetItemData(player, liveID), Runtime.current(liveID))
        end

        local preview, puppet = Runtime.preview()
        if not preview then
            return pending
        end
        local id = preview:GetItemID()
        local mapped, reason = Runtime.previewOriginalID(preview)
        if reason == "ambiguous-preview" then
            return pending
        end
        local original = mapped or id
        local variant = Runtime.current(original)
        local data = ts:GetItemData(puppet, id) or preview:GetItemData()
        -- Never apply the held gun's skin to an unrelated preview copy.
        if not mapped and variant == "" and liveID then
            local source = iron.previewSource(
                ts,
                id,
                { liveID },
                utils.item_instance_key,
                function(expected, actual)
                    return IronFixerPreviewIdentity.Matches(expected, actual)
                end
            )
            if source then
                original = liveID
                variant = Runtime.current(liveID)
                data = ts:GetItemData(player, liveID)
            end
        end
        -- Leave the current preview visually intact until the reconstruction
        -- is armed. The refresh bridge detaches/rebuilds it at that point.
        if
            Runtime.decals
            and Runtime.decals.deferPreview
            and Runtime.decals.deferPreview(original, variant)
        then
            return pending
        end
        return apply(preview, data, variant) or pending
    end

    resolver.onResolved = function()
        Runtime.invalidate()
        if Runtime.decals and Runtime.decals.invalidate then
            Runtime.decals.invalidate()
        end
    end

    -- Read the real equipped slots before the rendered weapon is attached. This
    -- only requests target previews; it never changes the loadout or arms decals.
    function Runtime.equippedIDs(allowEmpty)
        local player = Game.GetPlayer()
        local container, ts = Game.GetScriptableSystemsContainer(), Game.GetTransactionSystem()
        local es = container and container:Get("EquipmentSystem")
        local equipment = player and es and es:GetPlayerData(player)
        if not equipment or not ts then
            return nil
        end
        local ids = {}
        for slot = 0, 2 do
            local id = equipment:GetItemInEquipSlot(gamedataEquipmentArea.Weapon, slot)
            if id and ItemID.IsValid(id) and ts:HasItem(player, id) then
                ids[#ids + 1] = id
            end
        end
        -- Do not prune saved data on a transient empty equipment view during load.
        return (#ids > 0 or allowEmpty == true) and ids or nil
    end

    function Runtime.equippedFinishes()
        local player, system = Game.GetPlayer(), state()
        if not player or not system or not system:HasPreferences() then
            return nil
        end
        local container, ts = Game.GetScriptableSystemsContainer(), Game.GetTransactionSystem()
        local es = container and container:Get("EquipmentSystem")
        local equipment = es and es:GetPlayerData(player)
        if not equipment or not ts then
            return nil
        end
        local result, seen, found = {}, {}, false
        local function add(id)
            if not id or not ItemID.IsValid(id) or not ts:HasItem(player, id) then
                return
            end
            found = true
            local variant = Runtime.current(id)
            if variant ~= "" and not seen[variant] then
                seen[variant] = true
                result[#result + 1] = variant
            end
        end
        local held = player:GetWeaponRight()
        if held then
            add(held:GetItemID())
        end
        for slot = 0, 2 do
            add(equipment:GetItemInEquipSlot(gamedataEquipmentArea.Weapon, slot))
        end
        if not found then
            return nil
        end
        return result, held and held:IsAttached() or false
    end

    function Runtime.tick(dt)
        if not dirty and remaining <= 0 then
            return false
        end
        due = due - (dt or 0)
        if not dirty and due > 0 then
            return false
        end
        dirty = false
        if remaining > 0 then
            remaining = remaining - 1
        end
        due = 0.15
        Runtime.workCount = (Runtime.workCount or 0) + 1
        local system = state()
        if system and system.ClaimRuntimeSession and system:ClaimRuntimeSession() then
            Runtime.sessionEpoch = Runtime.sessionEpoch + 1
            bank.reset()
            reported, variantKeys = {}, {}
            if resolver.reset_session then
                resolver.reset_session()
            end
            if Runtime.geometry and Runtime.geometry.reset_session then
                Runtime.geometry.reset_session()
            end
            if Runtime.decals and Runtime.decals.reset_session then
                Runtime.decals.reset_session()
            end
            if Runtime.refreshBridge and Runtime.refreshBridge.reset_session then
                Runtime.refreshBridge.reset_session()
            end
            if system.RestoreEquippedFinishes and system:SavedFinishCount() > 0 then
                system:RestoreEquippedFinishes()
            end
        end
        if Runtime.decals and Runtime.decals.prewarm then
            local ok, err = pcall(Runtime.decals.prewarm)
            if not ok then
                report_once("equipped prewarm unavailable: " .. tostring(err), true)
            end
        end
        local ok, pending = pcall(refresh)
        if not ok then
            report_once(tostring(pending), true)
        end
        if not ok or not pending then
            remaining = 0
        end
        return true
    end

    function Runtime.current(weaponID)
        local system = state()
        if not system or system:LookName(weaponID) == "" then
            return ""
        end
        local raw = system:Variant(weaponID)
        -- Hash and length are the actual identity; ToStringDEBUG is only a label.
        -- Preserve the same cache/queue key even if a later lookup registers a name.
        local rawKey = tostring(raw.hash) .. ":" .. tostring(raw.length)
        local key = variantKeys[rawKey]
        if not key then
            local native = native_key(raw)
            local name = native or system:VariantName(weaponID)
            if not native then
                local ok, named = pcall(TweakDBID.new, name)
                if not ok or not same_record(named, raw) then
                    -- The exact registered ID is recoverable even when debug names
                    -- were not interned on a cold start.
                    local base = utils.base_id_from_item_id(weaponID)
                    local record = item_record(weaponID)
                    local getters = {
                        function()
                            if record then
                                return SSInventoryVariants.GetVariantsById(record)
                            end
                        end,
                        function()
                            if record then
                                return SSInventoryVariants.GetIconicVariantsById(record)
                            end
                        end,
                        function()
                            return SSInventoryVariants.GetVariants(base)
                        end,
                        function()
                            return SSInventoryVariants.GetIconicVariants(base)
                        end,
                    }
                    for _, getter in ipairs(getters) do
                        local available, options = pcall(getter)
                        if available then
                            for _, option in ipairs(options or {}) do
                                local candidate = option.record or TweakDBID.new(option.id)
                                if same_record(candidate, raw) then
                                    name = option.id
                                    break
                                end
                            end
                        end
                        local valid, candidate = pcall(TweakDBID.new, name)
                        if valid and same_record(candidate, raw) then
                            break
                        end
                    end
                    report_once(
                        "recovered saved variant " .. tostring(name) .. " from native ID " .. rawKey
                    )
                end
            end
            key = name
            variantKeys[rawKey] = key
        end
        resolver.bind_id(key, raw)
        return key
    end

    function Runtime.select(weapon, target)
        local originalRecord = item_record(weapon.itemID)
        if not originalRecord and type(weapon.baseId) == "string" then
            originalRecord = TweakDBID.new(weapon.baseId)
        end
        local originalKnown = originalRecord and TweakDB:GetRecord(originalRecord)
        local declared
        if originalRecord and TweakDB.GetFlat then
            local ok, value = pcall(function()
                return TweakDB:GetFlat(originalRecord .. ".skinShakerSourceID")
            end)
            if ok then
                declared = value
            end
        end
        if declared then
            return { ok = false, message = "Cosmetic donor records are not original weapons." }
        end
        local reset = target == "original"
            or (
                type(weapon.baseId) == "string"
                and target == weapon.baseId
                and same_record(originalRecord, TweakDBID.new(weapon.baseId))
            )
        if originalKnown and reset then
            if not Runtime.forget(weapon.itemID) then
                return { ok = false, message = "Weapon transmog storage unavailable." }
            end
            if Runtime.refreshBridge then
                if Runtime.refreshBridge.noteSelection then
                    Runtime.refreshBridge.noteSelection(weapon.itemID)
                end
                -- Forgetting a preference does not restore materials on an existing
                -- rendered entity. Rebuild the exact original item and its preview.
                if
                    Runtime.refreshBridge.queue
                    and Runtime.refreshBridge.queue(weapon.itemID, "", {}, "reset")
                then
                    return { ok = true, message = "Original weapon finish queued for restoration." }
                end
            end
            return { ok = true, message = "Original weapon finish restored on re-equip." }
        end
        local look
        local isNative = type(target) == "string" and target:match("^native:%d+$") ~= nil
        if type(target) ~= "string" or target == "" then
            return { ok = false, message = "Unsupported weapon finish record." }
        end
        if not originalKnown then
            return { ok = false, message = "Unrecognized original weapon record." }
        end
        local option = catalogue_option(weapon.baseId, target, weapon.itemID)
        if not option then
            return {
                ok = false,
                message = "Weapon finish is not in this original weapon's catalogue.",
            }
        end
        local record
        if isNative then
            record = option.record
            if native_key(record) ~= target then
                return { ok = false, message = "Invalid native appearance donor." }
            end
            -- Native records may have no explicit appearanceName. The resolver
            -- takes the raw donor ID; the saved CName is only a preference marker.
            look = type(option.label) == "string" and option.label ~= "" and option.label
                or "Native appearance"
            resolver.bind_id(target, record)
        else
            record = option.record or TweakDBID.new(target)
            if not same_record(record, TweakDBID.new(target)) then
                return { ok = false, message = "Invalid pack appearance donor." }
            end
            look = type(option.tag) == "string" and option.tag ~= "" and option.tag
                or option.label
                or "Pack appearance"
            resolver.bind_id(target, record)
        end
        if not TweakDB:GetRecord(isNative and record or target) then
            return { ok = false, message = "Weapon finish record unavailable." }
        end
        local player = Game.GetPlayer()
        local ts = player and Game.GetTransactionSystem()
        local data = ts and ts:GetItemData(player, weapon.itemID)
        if not data then
            return { ok = false, message = "The original inventory item was not found." }
        end
        local assembly = selected_assembly(player, ts, weapon.itemID)
        local deferred = not assembly or not resolver.get(target)
        if
            assembly
            and not deferred
            and not (Runtime.geometry and Runtime.geometry.isEnabled())
        then
            local compatible, pending = inspect_assembly(assembly, data, target, false)
            if compatible == 0 and not pending then
                return {
                    ok = false,
                    message = "No assembled weapon mesh supports " .. look .. " yet.",
                }
            end
            deferred = compatible == 0
        end
        local system = state()
        if
            not system
            or not system:Remember(weapon.itemID, CName.new(isNative and "native" or look), record)
        then
            return { ok = false, message = "Could not store weapon finish." }
        end
        local key = Runtime.current(weapon.itemID)
        -- A native donor may complete synchronously. Establish the recipient
        -- decal plan before the callback can refresh the selected assembly.
        if Runtime.decals then
            Runtime.decals.queue(weapon.itemID, key)
        end
        resolver.request(key, true)
        Runtime.invalidate()
        local message = deferred
                and ("Weapon finish saved; applies to compatible meshes when available: " .. look)
            or ("Runtime weapon finish: " .. look)
        return { ok = true, message = message }
    end

    function Runtime.forget(weaponID)
        local system = state()
        if not system then
            return false
        end
        system:Forget(weaponID)
        Runtime.invalidate()
        if Runtime.decals and Runtime.decals.invalidate then
            Runtime.decals.invalidate()
        end
        return true
    end

    function Runtime.debug_drawn()
        local function out(message)
            if logger then
                logger.manual("diagnostic", message)
            else
                print(message)
            end
        end
        local player = Game.GetPlayer()
        local weapon = player and player:GetWeaponRight()
        if not weapon or not weapon:IsAttached() then
            out("[SkinShaker] Draw the weapon first.")
            return false
        end
        local id = weapon:GetItemID()
        local variant = Runtime.current(id)
        out(
            "[SkinShaker] Drawn record: "
                .. utils.base_id_from_item_id(id)
                .. " | key: "
                .. utils.item_instance_key(id)
                .. " | selected: "
                .. tostring(variant)
        )
        local map = resolver.get(variant)
        if not map then
            out("[SkinShaker] No resolved map for drawn instance.")
            return false
        end
        local matched, visited = {}, {}
        local exact, different, missing = 0, 0, 0
        for _, component in ipairs(weapon:GetComponents()) do
            local key = resolver.mesh_key(component)
            if key and not visited[key] then
                visited[key] = true
                local desired = map[key]
                local actual = name_string(component.meshAppearance)
                if desired then
                    matched[key] = true
                    exact = exact + 1
                    if desired ~= actual then
                        different = different + 1
                    end
                    local names = appearances(component.mesh.hash)
                    out(
                        "[SS] "
                            .. key
                            .. " | current="
                            .. actual
                            .. " target="
                            .. desired
                            .. " supported="
                            .. tostring(names and names[desired])
                    )
                else
                    out("[SS] source-only " .. key .. " | current=" .. actual)
                end
            end
        end
        for key, desired in pairs(map) do
            if not matched[key] then
                missing = missing + 1
                out("[SS] target-only " .. key .. " | target=" .. desired)
            end
        end
        out(
            "[SkinShaker] Exact: "
                .. exact
                .. " | wrong material: "
                .. different
                .. " | target-only: "
                .. missing
        )
        return true
    end

    return Runtime
end
