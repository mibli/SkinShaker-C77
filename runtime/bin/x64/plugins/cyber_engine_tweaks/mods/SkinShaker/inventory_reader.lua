-- Read-only identity resolution. The only equipment mutation lives in weapon_refresh.
return function(utils)
    local R = {}
    function R.find_scope_part(parts)
        local scope = nil
        for _, p in ipairs(parts.attachments or {}) do
            if scope then
                return nil
            end -- ambiguous, never choose an arbitrary part
            scope = p
        end
        return scope
    end
    function R.slot(index)
        if type(index) ~= "number" or index % 1 ~= 0 or index < 0 or index > 5 then
            return nil, "Slot must be 0..5."
        end
        local player = Game.GetPlayer()
        local c = Game.GetScriptableSystemsContainer()
        local es = c and c:Get("EquipmentSystem")
        local e = player and es and es:GetPlayerData(player)
        local ts = Game.GetTransactionSystem()
        local id = e and e:GetItemInEquipSlot(gamedataEquipmentArea.Weapon, index)
        if not ts or not utils.is_valid_item_id(id) or not ts:HasItem(player, id) then
            return nil, "No original weapon in that slot."
        end
        local base = utils.base_id_from_item_id(id)
        if not base:match("^Items%.Preset_") then
            local ok, native = pcall(function()
                return SSNativeWeapons.IsKnown(id.id or id.tdbid)
            end)
            if not ok or not native then
                return nil, "Only original vanilla weapon records are supported."
            end
        end
        return { itemID = id, baseId = base }
    end
    return R
end
