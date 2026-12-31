-- [Temporary] W3b. Install the registration override only after the save loads.
local probe = {}
local counts = {}
local failure

local function record(method, receiver, ...)
    local generation = Game.SkinShakerWardrobeWatch()
    if generation == 0 then
        return
    end

    local owner, first, second = ...
    local slot, item, donor, garment
    local detail = "stage=W3Native method=" .. method
    if method == "SetItemID" then
        item = owner
        detail = detail .. " eventToken=" .. tostring(Game.SkinShakerObjectToken(receiver))
    elseif method == "CreatePreviewItemID" then
        item = owner
    else
        detail = detail .. " ownerToken=" .. tostring(Game.SkinShakerObjectToken(owner))
        if method == "AddItemToSlot" then
            slot, item = first, second
            garment, donor = select(9, ...)
            detail = detail .. " plane=" .. tostring((select(6, ...)))
        elseif method == "OnItemRemovedFromEquipmentSlot" then
            item = first
        else
            slot, item = first, second
        end
    end

    if
        Game.SkinShakerTransactionObservation(
            generation,
            slot or TweakDBID.new("None"),
            item or ItemID.new(),
            donor or ItemID.new(),
            garment or CName.new("None"),
            detail
        )
    then
        counts[method] = counts[method] + 1
    end
end

local function observe(class, method)
    counts[method] = 0
    local failed = false
    local ok, err = pcall(ObserveBefore, class, method, function(...)
        if failed then
            return
        end
        local accepted, reason = pcall(record, method, ...)
        if not accepted then
            failed = true
            failure = failure or (method .. " " .. tostring(reason))
        end
    end)
    if not ok then
        failure = failure or (method .. " " .. tostring(err))
    end
end

local enabled = false
local registrations, lastResult = 0, "none"

local function evidence(generation, token, item, garment, appearance, phase)
    Game.SkinShakerTransactionObservation(
        generation,
        TweakDBID.new("None"),
        item,
        appearance,
        garment,
        "stage=W3bRegistration ownerToken=" .. tostring(token) .. " " .. phase
    )
end

local function choose(owner, item, garment, appearance)
    local generation = Game.SkinShakerWardrobeWatch()
    if generation == 0 then
        return nil
    end

    local token = Game.SkinShakerObjectToken(owner)
    evidence(generation, token, item, garment, appearance, "input")
    local selected =
        Game.SkinShakerRegistrationAppearance(generation, token, item, garment, appearance)
    if selected == nil then
        error("missing registration result")
    end
    return selected, generation, token
end

local function registration(_, owner, item, garment, appearance, wrapped)
    if failure then
        return wrapped(owner, item, garment, appearance)
    end

    local ok, selected, generation, token = pcall(choose, owner, item, garment, appearance)
    if not ok then
        failure = "selection " .. tostring(selected)
        return wrapped(owner, item, garment, appearance)
    end
    if selected == nil then
        return wrapped(owner, item, garment, appearance)
    end

    -- Never retry a transaction, including when result logging fails.
    local result = wrapped(owner, item, garment, selected)
    registrations = registrations + 1
    lastResult = tostring(result)
    local logged, reason =
        pcall(evidence, generation, token, item, garment, selected, "returned=" .. lastResult)
    if not logged then
        failure = "result " .. tostring(reason)
    end
    return result
end

-- [CET console] Request one override for the running game. Confirm delivery with the control.
function probe.enable()
    if not enabled and not failure then
        Override("gameTransactionSystem", "OnItemAddedToEquipmentSlot", registration)
        enabled = true
    end
    return probe.status()
end

registerForEvent("onInit", function()
    observe("gameAttachmentSlotEventsEquipStart", "SetItemID")
    for _, method in ipairs({
        "CreatePreviewItemID",
        "AddItemToSlot",
        "OnItemRemovedFromEquipmentSlot",
        "SetActiveItemInSlot",
    }) do
        observe("gameTransactionSystem", method)
    end
end)

-- [CET console] Return process-wide counts of forwarded inputs and the first observer error.
function probe.status()
    local lines = {}
    for method, count in pairs(counts) do
        table.insert(lines, method .. "=" .. tostring(count))
    end
    table.sort(lines)
    return string.format(
        "[W3b] enabled=%s registrations=%d last=%s error=%s %s",
        tostring(enabled),
        registrations,
        lastResult,
        failure or "none",
        table.concat(lines, " ")
    )
end

return probe
