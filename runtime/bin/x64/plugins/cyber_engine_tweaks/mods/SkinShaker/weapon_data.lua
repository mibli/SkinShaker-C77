-- Only reads fitted scopes; no item modification or gameplay classification.
return function(utils)
    local WeaponData = {}
    local function part_get_item_id(part)
        local ok, result = pcall(function()
            return part:GetItemID(part)
        end)

        if ok and result then
            return result
        end

        ok, result = pcall(function()
            return part:GetItemID()
        end)

        if ok and result then
            return result
        end

        return nil
    end

    local function part_get_slot_id(part)
        local ok, result = pcall(function()
            return part:GetSlotID(part)
        end)

        if ok and result then
            return result
        end

        ok, result = pcall(function()
            return part:GetSlotID()
        end)

        if ok and result then
            return result
        end

        return nil
    end

    local function get_item_parts(itemData)
        local ok, parts = pcall(function()
            return itemData:GetItemParts()
        end)

        if ok and type(parts) == "table" then
            return parts
        end

        return {}
    end

    function WeaponData.inspect_weapon_parts(data)
        local result = { attachments = {} }
        if not data then
            return result
        end
        for _, part in ipairs(get_item_parts(data)) do
            local id = part_get_item_id(part)
            local base = utils.base_id_from_item_id(id)
            local slot = part_get_slot_id(part)
            local label = utils.slot_id_to_string(slot)
            if
                base
                and base:match("^Items%.w_att_scope_[a-z]+_%d%d")
                and label
                and label:lower():find("scope", 1, true)
            then
                result.attachments[#result.attachments + 1] =
                    { itemID = id, baseId = base, slotID = slot, slotLabel = label }
            end
        end
        return result
    end
    return WeaponData
end
