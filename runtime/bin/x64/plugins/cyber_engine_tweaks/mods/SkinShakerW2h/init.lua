-- [Temporary] W2h. CET observers last until restart. Only arm() enables forwarding.
-- Never retain owners, query transactions or log to disk from an observer.
local probe = {}
local watch
local message = "idle"
local seen, captured, controls = 0, 0, 0

local function context(current, owner)
    if owner then
        local token = Game.SkinShakerObjectToken(owner)
        if token == current.world then
            return "world"
        elseif token == current.preview then
            return "preview"
        end
    end
end

-- CET exposes converted arguments. Empty optionals cannot prove omission.
local function record(current, method, phase, owner, ...)
    local label, slot, item, donor, garment
    local first, second = ...
    local detail = ""
    if method == "CreatePreviewItemID" then
        label = "ownerless"
        item = owner
    else
        label = context(current, owner)
        if not label then
            return
        end
        if method == "AddItemToSlot" then
            slot, item = first, second
            garment, donor = select(8, ...)
            detail = " priority="
                .. tostring((select(3, ...)))
                .. " cacheDisabled="
                .. tostring((select(10, ...)))
        elseif method == "OnItemAddedToEquipmentSlot" then
            item, garment, donor = ...
        elseif method == "ChangeItemToSlot" then
            slot, item = first, second
        elseif method == "RemoveItemFromSlot" then
            slot = first
            detail = " destroy=" .. tostring(second)
        elseif method == "ClearAttachmentAppearance" then
            slot = first
        else
            -- ResetItemAppearance and the scripted equipment control.
            item = first
        end
    end

    local accepted = Game.SkinShakerTransactionObservation(
        current.generation,
        slot or current.noSlot,
        item or current.noItem,
        donor or current.noItem,
        garment or current.noName,
        string.format(
            "context=%s method=%s phase=%s argc=%d%s",
            label,
            method,
            phase,
            1 + select("#", ...),
            detail
        )
    )
    if not accepted then
        watch = nil
        message = "native watch expired or limit reached"
    elseif method == "ScriptSlot" then
        controls = controls + 1
    else
        captured = captured + 1
    end
end

local function observer(method, phase)
    return function(_, owner, ...)
        local current = watch
        if not current then
            return
        end
        seen = seen + 1
        local ok, err = pcall(record, current, method, phase, owner, ...)
        if not ok then
            watch = nil
            message = method .. " failed " .. tostring(err)
        elseif watch and seen >= 1024 then
            watch = nil
            message = "callback limit reached"
        end
    end
end

registerForEvent("onInit", function()
    local control = observer("ScriptSlot", "before")
    ObserveBefore(
        "EquipmentSystem",
        "Debug_FillESSlotData;Int32gamedataEquipmentAreaItemIDGameObject",
        function(system, _, _, item, owner)
            control(system, owner, item)
        end
    )
    for _, method in ipairs({
        "AddItemToSlot",
        "OnItemAddedToEquipmentSlot",
        "ClearAttachmentAppearance",
        "ResetItemAppearance",
        "ChangeItemToSlot",
        "RemoveItemFromSlot",
        "CreatePreviewItemID",
    }) do
        ObserveBefore("gameTransactionSystem", method, observer(method, "before"))
        ObserveAfter("gameTransactionSystem", method, observer(method, "after"))
    end
end)

-- [CET console] Arm only for the current watch and owners. Return the transport check result.
function probe.arm()
    watch = nil
    seen, captured, controls = 0, 0, 0
    message = "disarmed"
    local player = Game.GetPlayer()
    local puppet = Game.GetPlayerSystem():GetInventoryPuppet()
    if not player or not puppet then
        return "Open and close inventory once, then retry arm()."
    end
    local current = {
        generation = Game.SkinShakerWardrobeWatch(),
        world = Game.SkinShakerObjectToken(player),
        preview = Game.SkinShakerObjectToken(puppet),
        noItem = ItemID.new(),
        noName = CName.new("None"),
        noSlot = TweakDBID.new("None"),
    }
    if context(current, player) ~= "world" or context(current, puppet) ~= "preview" then
        return "Owner check failed. Leave disarmed."
    end
    if
        not Game.SkinShakerTransactionObservation(
            current.generation,
            current.noSlot,
            current.noItem,
            current.noItem,
            current.noName,
            "stage=BridgeCheck"
        )
    then
        return "Bridge check failed. Verify W2h control armed and matching DLL/scripts."
    end
    watch = current
    message = "armed"
    return "[W2h] Armed. Owner and bridge checks passed."
end

-- [CET console] Return local callback counts and any capture error.
function probe.status()
    return string.format(
        "[W2h] %s callbacks=%d captured=%d controls=%d",
        message,
        seen,
        captured,
        controls
    )
end

-- [CET console] Stop forwarding and return final counts before stopping native tracing.
function probe.stop()
    if watch then
        message = "stopped"
    end
    watch = nil
    return probe.status()
end

registerForEvent("onShutdown", function()
    watch = nil
end)

return probe
