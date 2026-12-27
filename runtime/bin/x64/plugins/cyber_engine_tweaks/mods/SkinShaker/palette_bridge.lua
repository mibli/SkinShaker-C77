-- Defer inventory widget work until the native input event has returned.
return function()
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
    function bridge.tick(dt)
        if cachedService and cachedService:NeedsUpdate() then
            cachedService:Tick(dt or 0)
        end
    end
    return bridge
end
