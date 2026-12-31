-- [Temporary] W2l and W2m. Capture native inputs through the current lifecycle watch.
-- Never query equipment, retain objects or modify arguments from an observer.
local probe = {}
local failure
local conversions, adds = 0, 0

local function record(
    method,
    owner,
    slot,
    item,
    priority,
    _,
    plane,
    keep,
    ignore,
    garment,
    donor,
    cache
)
    local generation = Game.SkinShakerWardrobeWatch()
    if generation == 0 then
        return
    end

    local conversion = method == "CreatePreviewItemID"
    local detail = "stage=W2lNative method=" .. method
    if conversion then
        item = owner
    else
        detail = detail
            .. " ownerToken="
            .. tostring(Game.SkinShakerObjectToken(owner))
            .. " priority="
            .. tostring(priority)
            .. " plane="
            .. tostring(plane)
            .. " keep="
            .. tostring(keep)
            .. " ignore="
            .. tostring(ignore)
            .. " cacheDisabled="
            .. tostring(cache)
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
        if conversion then
            conversions = conversions + 1
        else
            adds = adds + 1
        end
    end
end

local function observe(method)
    ObserveBefore("gameTransactionSystem", method, function(_, ...)
        if failure then
            return
        end
        local ok, err = pcall(record, method, ...)
        if not ok then
            failure = method .. " " .. tostring(err)
        end
    end)
end

registerForEvent("onInit", function()
    observe("CreatePreviewItemID")
    observe("AddItemToSlot")
end)

-- [CET console] Return process-wide counts of forwarded inputs and the first observer error.
function probe.status()
    return string.format(
        "[W2l] conversions=%d adds=%d error=%s",
        conversions,
        adds,
        failure or "none"
    )
end

return probe
