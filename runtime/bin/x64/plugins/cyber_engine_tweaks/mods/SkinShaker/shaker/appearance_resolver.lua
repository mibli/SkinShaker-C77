-- SkinShaker's native resolver ports: saved variant storage, selection host,
-- capture service and diagnostic policy. The worker itself is in IronFixer.
return function(Resolver, iron)
    local Adapter = {
        snapshot = Resolver.snapshot,
        mesh_key = Resolver.mesh_key,
        geometry_key = Resolver.geometry_key,
        decode = Resolver.decode,
    }
    local function state()
        local container = Game.GetScriptableSystemsContainer()
        return container and container:Get("SSRuntimeWeaponSystem")
    end

    local function bytes_string(bytes)
        if not bytes or #bytes == 0 or #bytes > 65536 then
            return ""
        end
        local chunks = {}
        for i = 1, #bytes, 128 do
            local part = {}
            for j = i, math.min(i + 127, #bytes) do
                local byte = bytes[j]
                if type(byte) ~= "number" or byte < 0 or byte > 255 or byte % 1 ~= 0 then
                    return ""
                end
                part[#part + 1] = string.char(byte)
            end
            chunks[#chunks + 1] = table.concat(part)
        end
        return table.concat(chunks)
    end

    local function readMap(id)
        local system = state()
        local blob = system and system:ResolvedMap(id) or ""
        if blob == "" and system and system.SavedVariant then
            local saved = system:SavedVariant(id)
            if saved then
                blob = bytes_string(saved.mapBytes)
                if blob ~= "" and not system:StoreResolvedMap(id, blob) then
                    return nil
                end
            end
        end
        return blob
    end

    local function readGeometry(id)
        local system = state()
        local saved = system and system.SavedVariant and system:SavedVariant(id)
        if saved then
            local result = {}
            for _, row in ipairs(saved.geometry) do
                local name, look = bytes_string(row.nameBytes), bytes_string(row.lookBytes)
                local hash = row.meshHash
                if name ~= "" and look ~= "" and hash then
                    result[name] = {
                        name = name,
                        hash = hash,
                        hashKey = tostring(hash):gsub("[Uu][Ll][Ll]$", ""),
                        look = look,
                    }
                end
            end
            -- The geometry map is variant-wide, not receiver-specific. Recover
            -- donor binding metadata from saved additions without caching the
            -- source suppression plan or changing the variant's eligibility.
            for _, recipe in ipairs(saved.decals or {}) do
                local name = bytes_string(recipe.nameBytes)
                local entry = result[name]
                if entry then
                    entry.skinBind = iron.name(recipe.skinBind)
                    entry.parentBind = iron.name(recipe.parentBind)
                    entry.appearanceHashKey = iron.hash(recipe.appearanceHash)
                end
            end
            if next(result) then
                return result
            end
        end
    end

    local function captureDecals(descriptors, representatives)
        local sys = state()
        if not sys then
            error("decal storage unavailable")
        end
        local captured, recipes, rejections = {}, {}, {}
        local service = Game.GetScriptableServiceContainer()
            :GetService(CName.new("SSWeaponDecalAssembler"))
        if not service then
            error("decal service unavailable")
        end
        local names = {}
        for name in pairs(descriptors) do
            names[#names + 1] = name
        end
        table.sort(names)
        local decalCount = 0
        for i = 1, math.min(#names, 128) do
            local name = names[i]
            local component = representatives[name]
            if component then
                if name:lower():find("decal", 1, true) and decalCount < 32 then
                    decalCount = decalCount + 1
                    local prototype = service:CapturePrototype(component)
                    if prototype then
                        captured[name] = prototype
                    end
                end
                -- The exact same instance supplied the descriptor and prototype.
                if sys.CaptureSavedDecal then
                    local appHash
                    local success, recipe = pcall(function()
                        appHash = ResRef.GetHash(component.appearancePath)
                        return sys:CaptureSavedDecal(component, descriptors[name].hash, appHash)
                    end)
                    if success and recipe then
                        recipes[name] = recipe
                    else
                        local reason = success and "native capture returned no recipe"
                            or ("capture error: " .. tostring(recipe))
                        if success and sys.SavedDecalRejection then
                            local ok, detail = pcall(function()
                                return sys:SavedDecalRejection(
                                    component,
                                    descriptors[name].hash,
                                    appHash
                                )
                            end)
                            if ok and type(detail) == "string" and detail ~= "" then
                                reason = detail
                            end
                        end
                        rejections[name] = reason
                    end
                end
            end
        end
        return captured, recipes, rejections
    end

    function Adapter.new(logger)
        return Resolver.new({
            readMap = readMap,
            writeMap = function(id, blob)
                local system = state()
                return system and system:StoreResolvedMap(id, blob) or false
            end,
            readGeometry = readGeometry,
            observeHost = function(callback)
                ObserveAfter("SSSelectionService", "SetItemModeController", function(service)
                    callback(service:GetItemModeController())
                end)
            end,
            inventoryHost = function()
                local sel = SSSelectionService.Get()
                return sel and sel:GetItemModeController()
            end,
            captureDecals = captureDecals,
            diagnostic = logger and function(event)
                if event.level == "warn" then
                    logger.warn("ironfixer", event.message)
                else
                    logger.trace("ironfixer", event.message)
                end
            end or nil,
        })
    end
    return Adapter
end
