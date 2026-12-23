-- IronFixer refresh primitives. Caller authorizes the exact item, supplies
-- the live context and owns all queue/transition data. No saved preferences.
local Refresh = {}
function Refresh.missing(w, expected)
    if not w or not w:IsAttached() then
        return true
    end
    local found = {}
    for _, c in ipairs(w:GetComponents()) do
        local n = tostring(c:GetName())
        for name, v in pairs(expected) do
            if n == name or n:find("[[ " .. name .. " --]]", 1, true) then
                local ok, h = pcall(function()
                    return c.mesh.hash
                end)
                if ok and h and tostring(h):gsub("[Uu][Ll][Ll]$", "") == v.hashKey then
                    local identityOK = true
                    if v.componentHash then
                        local hasID, actual = pcall(function()
                            return Game.CRUIDToHash(c.id)
                        end)
                        identityOK = hasID
                            and tostring(actual):gsub("[Uu][Ll][Ll]$", "")
                                == tostring(v.componentHash):gsub("[Uu][Ll][Ll]$", "")
                    end
                    if identityOK and v.appearanceHash then
                        local hasPath, actual = pcall(function()
                            return ResRef.GetHash(c.appearancePath)
                        end)
                        identityOK = hasPath
                            and tostring(actual):gsub("[Uu][Ll][Ll]$", "")
                                == tostring(v.appearanceHash):gsub("[Uu][Ll][Ll]$", "")
                    end
                    if identityOK then
                        found[name] = true
                    end
                end
            end
        end
    end
    for name in pairs(expected) do
        if not found[name] then
            return true
        end
    end
    return false
end

local function invoke(action)
    local ok, result = pcall(action)
    if not ok then
        return { ok = false, status = "exception", error = tostring(result) }
    end
    if result == false then
        return { ok = false, status = "refused" }
    end
    return { ok = true, status = "accepted" }
end

-- Transaction operations are limited to the caller's validated preview
-- puppet. Never use these helpers on the live player.
local function separatePreview(puppet, player)
    if not puppet or not player or puppet == player then
        return false
    end
    local ok, previewHash, playerHash = pcall(function()
        return tostring(puppet:GetEntityID().hash):gsub("[Uu][Ll][Ll]$", ""),
            tostring(player:GetEntityID().hash):gsub("[Uu][Ll][Ll]$", "")
    end)
    return ok
        and previewHash ~= ""
        and previewHash ~= "0"
        and previewHash ~= "nil"
        and playerHash ~= ""
        and playerHash ~= "0"
        and playerHash ~= "nil"
        and previewHash ~= playerHash
end
function Refresh.detachPreview(ts, puppet, player)
    if not ts or not separatePreview(puppet, player) then
        return { ok = false, status = "invalid-preview" }
    end
    return invoke(function()
        return ts:RemoveItemFromSlot(
            puppet,
            TweakDBID.new("AttachmentSlots.WeaponRight"),
            true,
            false,
            true
        ) == true
    end)
end
function Refresh.attachPreview(ts, puppet, player, id)
    if not ts or not separatePreview(puppet, player) or not id then
        return { ok = false, status = "invalid-preview" }
    end
    return invoke(function()
        return ts:AddItemToSlot(puppet, TweakDBID.new("AttachmentSlots.WeaponRight"), id) == true
    end)
end

-- Split the stale-copy fallback across native retirement. Tokens retain
-- identity values only; every stage re-resolves the current puppet/owned data.
local function result(status, ok, token)
    return { status = status, ok = ok == true, token = token }
end
local function entityKey(entity)
    return entity and tostring(entity:GetEntityID().hash)
end
local function weaponSlot()
    return TweakDBID.new("AttachmentSlots.WeaponRight")
end

function Refresh.beginPreviewCopy(
    ts,
    puppet,
    player,
    preview,
    original,
    match,
    ownedMatches,
    previewMatches,
    watch,
    resetCosmetic
)
    if
        not ts
        or not separatePreview(puppet, player)
        or not preview
        or not preview:IsAttached()
        or not original
    then
        return result("invalid-preview")
    end
    local slot = weaponSlot()
    local current = ts:GetItemInSlot(puppet, slot)
    if not current or entityKey(current) ~= entityKey(preview) then
        return result("preview-changed")
    end
    if ts:IsSlotSpawningAnyItem(puppet, slot) then
        return result("slot-spawning")
    end
    local old = preview:GetItemID()
    local expected = ts:CreatePreviewItemID(original)
    if not match(expected, old) or not ts:HasItem(player, original) then
        return result("identity-mismatch")
    end
    local owned = ts:GetItemData(player, original)
    if not owned or not ownedMatches(owned) then
        return result("owned-data-changed")
    end
    local stale = ts:GetItemData(puppet, old)
    if not stale then
        return result("copy-data-unavailable")
    end
    local same, reason = previewMatches(stale)
    local entitySame, entityReason = previewMatches(preview:GetItemData())
    if reason == "unknown" or entityReason == "unknown" then
        return result("copy-data-unavailable")
    end
    if same and entitySame and not resetCosmetic then
        return result("already-current", true)
    end
    if reason ~= "stale" and entityReason ~= "stale" and not resetCosmetic then
        return result("copy-data-unavailable")
    end
    if not ts:HasItem(puppet, old) or ts:GetItemQuantity(puppet, old) ~= 1 then
        return result("unexpected-preview-quantity")
    end
    local token = {
        puppet = entityKey(puppet),
        old = old,
        entity = preview:GetEntityID(),
        expected = expected,
    }
    -- Arm before detaching, even if Uninitialize is emitted synchronously.
    watch(token)
    local detached = Refresh.detachPreview(ts, puppet, player)
    if not detached.ok then
        return result("detach-" .. detached.status)
    end
    return result("awaiting-retirement", true, token)
end

function Refresh.finishPreviewCopy(
    ts,
    puppet,
    player,
    original,
    token,
    match,
    ownedMatches,
    previewMatches
)
    if
        not ts
        or not separatePreview(puppet, player)
        or not token
        or token.puppet ~= entityKey(puppet)
    then
        return result("invalid-preview")
    end
    local slot = weaponSlot()
    local function slotFree()
        return not ts:GetItemInSlot(puppet, slot) and not ts:IsSlotSpawningAnyItem(puppet, slot)
    end
    local expected = ts:CreatePreviewItemID(original)
    if
        not match(expected, token.expected)
        or not match(expected, token.old)
        or not ts:HasItem(player, original)
    then
        return result("identity-mismatch")
    end
    if not slotFree() then
        return result("slot-busy")
    end
    local owned = ts:GetItemData(player, original)
    if not owned or not ownedMatches(owned) then
        return result("owned-data-changed")
    end
    local copy = ts:GetItemData(puppet, token.old) or ts:GetItemData(puppet, expected)
    local reused = false
    if copy then
        local id = copy:GetID()
        if
            not match(expected, id)
            or not ts:HasItem(puppet, id)
            or ts:GetItemQuantity(puppet, id) ~= 1
        then
            return result("unexpected-preview-quantity")
        end
        local same, reason = previewMatches(copy)
        if same then
            reused = true
        else
            if reason ~= "stale" then
                return result("copy-data-unavailable")
            end
            if not slotFree() or not ts:RemoveItem(puppet, id, 1) then
                return result("remove-refused")
            end
            if not slotFree() or ts:HasItem(puppet, id) or ts:HasItem(puppet, expected) then
                return result("old-copy-still-present-or-slot-busy")
            end
            copy = nil
        end
    elseif ts:HasItem(puppet, token.old) or ts:HasItem(puppet, expected) then
        return result("copy-data-unavailable")
    end
    if not copy then
        owned = ts:GetItemData(player, original)
        if not owned or not ownedMatches(owned) then
            return result("owned-data-changed")
        end
        if not slotFree() or not ts:GivePreviewItemByItemData(puppet, owned) then
            return result("copy-refused")
        end
        copy = ts:GetItemData(puppet, expected)
    end
    if not copy or not match(expected, copy:GetID()) or not previewMatches(copy) then
        return result("fresh-copy-unverified")
    end
    if not slotFree() then
        return result("slot-busy")
    end
    owned = ts:GetItemData(player, original)
    if not owned or not ownedMatches(owned) then
        return result("owned-data-changed")
    end
    local attached = Refresh.attachPreview(ts, puppet, player, copy:GetID())
    return result(
        attached.ok and (reused and "copy-reused" or "copy-replaced")
            or "attach-" .. attached.status,
        attached.ok
    )
end

function Refresh.holster(service)
    if not service then
        return { ok = false, status = "unavailable" }
    end
    return invoke(function()
        return service:HolsterWeapon() == true
    end)
end

-- EquipItem may return void. Only an explicit false or exception is a
-- refusal; an accepted call is not a guarantee of visual reconstruction.
function Refresh.rebuild(equipment, id, slot)
    if
        not equipment
        or not id
        or type(slot) ~= "number"
        or slot < 0
        or slot > 2
        or slot % 1 ~= 0
    then
        return { ok = false, status = "invalid-slot" }
    end
    return invoke(function()
        return equipment:EquipItem(id, slot, true, false)
    end)
end

function Refresh.draw(player, equipmentSystem, id, mode)
    local modes = {
        instant = gameEquipAnimationType.Instant,
        normal = gameEquipAnimationType.Default,
        first_equip = gameEquipAnimationType.FirstEquip,
    }
    if not player or not equipmentSystem or not id or not modes[mode] then
        return { ok = false, status = "invalid-draw" }
    end
    return invoke(function()
        local request = NewObject("gameDrawItemRequest")
        if not request then
            return false
        end
        request.owner = player
        request.itemID = id
        request.assignOnly = false
        request.equipAnimationType = modes[mode]
        return equipmentSystem:QueueRequest(request)
    end)
end

-- Transition timing only. Read and update caller-owned fields and return
-- an action; the caller checks menu, item identity and preference before
-- executing the action. Never perform equipment operations here.
--
-- XXX: THIS IS HILLARIOUS, I told ChatGPT that I didn't want to waste resources
--      on timers... so it invented it's own frame-based timer on callbacks 
--      XDDDDDDDDDDDD
function Refresh.advance(job, step, current, left)
    job.age = job.age + step
    if job.stage == "holstering" then
        if current ~= "" or left ~= "" then
            job.emptyAge, job.emptyFrames = 0, 0
            local repeatHolster = job.repeatHolster == true
            job.repeatHolster = false
            return job.age >= 3 and "holster-timeout" or "wait", repeatHolster
        end
        job.emptyAge = job.emptyAge + step
        job.emptyFrames = job.emptyFrames + 1
        if job.emptyAge >= 0.1 and job.emptyFrames >= 2 then
            return "holstered"
        end
    elseif job.stage == "rebuilding" then
        job.settleFrames = job.settleFrames + 1
        if job.age >= 0.1 and job.settleFrames >= 2 then
            return "rebuilt"
        end
    elseif job.stage == "drawing" then
        if current == job.key then
            return "drawn"
        end
        if job.age >= 3 then
            return "draw-timeout"
        end
    end
    return "wait"
end

return Refresh
