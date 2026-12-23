-- Typed, one-shot REDscript -> CET message; no slot-index or same-model fallback.
return function(reader, parts, weapon, scope, utils, log, muzzle)
    local bridge = {}
    local cachedService
    local function service()
        if cachedService then
            return cachedService
        end
        local c = Game.GetScriptableServiceContainer()
        cachedService = c and c:GetService(CName.new("SSPaletteService"))
        return cachedService
    end
    function bridge.ready(value)
        local s = service()
        if s then
            s:SetReady(value == true)
        end
    end
    local function same(a, b)
        if not utils.is_valid_item_id(a) or not utils.is_valid_item_id(b) then
            return false
        end
        return utils.item_instance_key(a) == utils.item_instance_key(b)
            and utils.base_id_from_item_id(a) == utils.base_id_from_item_id(b)
    end
    function bridge.apply(cmd)
        if not cmd or type(cmd.target) ~= "string" or cmd.target == "" then
            return { ok = false, message = "Invalid palette command." }
        end
        local entry = nil
        for i = 0, 5 do
            local candidate = reader.slot(i)
            if candidate and same(candidate.itemID, cmd.weapon) then
                entry = candidate
                break
            end
        end
        if not entry then
            return { ok = false, message = "Selected weapon is no longer equipped." }
        end
        if cmd.isAttachment then
            local client = scope
            if cmd.isMuzzle then
                client = muzzle
            end
            local player = Game.GetPlayer()
            local ts = Game.GetTransactionSystem()
            local data = player and ts and ts:GetItemData(player, entry.itemID)
            local fitted = client and data and client.fitted(data)
            if not fitted or not same(fitted.itemID, cmd.attachment) then
                return {
                    ok = false,
                    message = "Selected attachment is no longer fitted to that weapon.",
                }
            end
            return client.select(entry, cmd.target)
        end
        if cmd.isMuzzle then
            return { ok = false, message = "Invalid attachment command." }
        end
        return weapon.select(entry, cmd.target)
    end
    function bridge.tick(dt)
        local s = cachedService
        if not s or not s:NeedsUpdate() then
            return
        end
        local cmd = s:Take(dt or 0)
        if not cmd then
            return
        end
        local result = bridge.apply(cmd)
        if result.ok then
            log.trace("inventory", result.message)
            s:Refresh(cmd)
        else
            log.warn("inventory", result.message)
        end
    end
    return bridge
end
