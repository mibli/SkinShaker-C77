-- Passive adapter for the explicitly armed Redscript service.
return function(V)
    local P = {}
    local currentTicket
    local function service()
        local c = Game.GetScriptableServiceContainer()
        return c and c:GetService(CName.new("IFWeaponAdditionProbe"))
    end
    local function weapon(context)
        if context == "world" then
            local p = Game.GetPlayer()
            return p and p:GetWeaponRight()
        end
        if context == "inventory" then
            local p = Game.GetPlayerSystem():GetInventoryPuppet()
            return p
                and Game.GetTransactionSystem()
                    :GetItemInSlot(p, TweakDBID.new("AttachmentSlots.WeaponRight"))
        end
    end
    function P.prepare(name, context)
        currentTicket = nil
        local s, w = service(), weapon(context or "world")
        if not s or not w or not w:IsAttached() then
            return "source unavailable"
        end
        local found
        for _, c in ipairs(w:GetComponents()) do
            if tostring(c:GetName()) == name or V.name(c:GetName()).label == name then
                if found then
                    return "source occurrence ambiguous"
                end
                found = c
            end
        end
        if not found then
            return "source occurrence unavailable"
        end
        local mesh, app = found.mesh.hash, ResRef.GetHash(found.appearancePath)
        local status = s:Prepare(w, CName.new(name), mesh, app)
        if status ~= "prepared" then
            return status
        end
        local depot = Game.GetResourceDepot()
        currentTicket = { mesh = depot:LoadResource(mesh), appearance = depot:LoadResource(app) }
        return status, currentTicket
    end
    function P.arm(tokens, context)
        context = context or "world"
        if
            context ~= "world"
            and context ~= "inventory"
            and context ~= "observe"
            and context ~= "exact-nonpreview"
            and context ~= "exact-preview"
        then
            return "invalid target context"
        end
        local s, w = service(), weapon(context == "exact-preview" and "inventory" or "world")
        if not s or not w or not tokens or tokens ~= currentTicket then
            return "target or current tokens unavailable"
        end
        return s:ArmScoped(w, tokens.mesh, tokens.appearance, CName.new(context))
    end
    function P.disarm()
        local s = service()
        if s then
            s:Disarm()
            return true
        end
        return false
    end
    function P.clear()
        currentTicket = nil
        local s = service()
        if s then
            s:Clear()
            return true
        end
        return false
    end
    function P.inspect(context)
        local s, w = service(), weapon(context)
        if not s or not w then
            return false
        end
        return s:Inspect(w, CName.new(context))
    end
    function P.report()
        local s = service()
        if not s then
            return { status = "service unavailable", rows = {} }
        end
        local out = { status = s:Status(), added = s:Added(), rows = {} }
        for n = 0, s:Count() - 1 do
            local r = s:At(n)
            if r then
                local row = {}
                for _, k in ipairs({
                    "phase",
                    "context",
                    "componentName",
                    "appearanceName",
                    "meshAppearance",
                    "skinBinding",
                    "parentBinding",
                }) do
                    row[k] = V.field(r, k, V.name)
                end
                for _, k in ipairs({ "componentID", "appearanceHash" }) do
                    row[k] = V.field(r, k, V.uint)
                end
                for _, k in ipairs({
                    "count",
                    "nameMatches",
                    "idMatches",
                    "meshResourcePresent",
                    "enabled",
                    "ownerPresent",
                    "worldSlotPresent",
                    "inventorySlotPresent",
                    "previewFlag",
                    "exactItem",
                }) do
                    row[k] = V.field(r, k, V.scalar)
                end
                row.entityID = V.capture(function()
                    return r.entityID.hash
                end, V.uint)
                row.worldSlotEntity = V.capture(function()
                    if r.worldSlotPresent then
                        return r.worldSlotEntity.hash
                    end
                end, V.uint)
                row.inventorySlotEntity = V.capture(function()
                    if r.inventorySlotPresent then
                        return r.inventorySlotEntity.hash
                    end
                end, V.uint)
                row.ownerID = V.capture(function()
                    if r.ownerPresent then
                        return r.ownerID.hash
                    end
                end, V.uint)
                row.itemHash = V.capture(function()
                    return ItemID.GetCombinedHash(r.item)
                end, V.uint)
                row.record = V.capture(function()
                    return ItemID.GetTDBID(r.item)
                end, V.record)
                out.rows[#out.rows + 1] = row
            end
        end
        return out
    end
    function P.confirmed(tokens, entity, name, cruid, context)
        if tokens ~= currentTicket then
            return false
        end
        -- Inventory registration may become enabled without an AfterAttach row.
        -- Sample the actual selected puppet after the native hook has returned.
        context = context or "world"
        if context == "inventory" and not P.inspect("inventory") then
            return false
        end
        local report = P.report()
        if not report.added then
            return false
        end
        if
            context == "world"
            and report.status
                ~= "exact nonpreview candidate confirmed world after attach; no toggle issued"
        then
            return false
        end
        local registered = false
        for _, r in ipairs(report.rows) do
            local function n(f)
                local v = V.value(f)
                return v and v.label
            end
            local exact = V.value(r.entityID) == entity
                and n(r.context) == context
                and n(r.componentName) == name
                and V.value(r.componentID) == cruid
                and V.value(r.exactItem) == true
                and V.value(r.previewFlag) == (context == "inventory")
                and V.value(r.nameMatches) == 1
                and V.value(r.idMatches) == 1
            if exact and n(r.phase) == "ReassembleAfterRegistration" then
                registered = true
            end
            if
                exact
                and V.value(r.ownerID) == entity
                and V.value(r.meshResourcePresent) == true
            then
                if context == "world" and n(r.phase) == "AfterAttach" then
                    return true
                end
                if context == "inventory" and registered and n(r.phase) == "inventory" then
                    return true
                end
            end
        end
        return false
    end
    function P.summary()
        local report = P.report()
        local function value(field)
            if not field or field.status ~= "available" then
                return "-"
            end
            if type(field.value) == "table" then
                return field.value.label or field.value.key or "-"
            end
            return tostring(field.value)
        end
        local out = { "Addition probe: " .. report.status .. " | added=" .. tostring(report.added) }
        for _, r in ipairs(report.rows) do
            out[#out + 1] = value(r.phase)
                .. " | entity="
                .. value(r.entityID)
                .. " | context="
                .. value(r.context)
                .. " | world="
                .. value(r.worldSlotEntity)
                .. " | inventory="
                .. value(r.inventorySlotEntity)
                .. " | previewFlag="
                .. value(r.previewFlag)
                .. " | exactItem="
                .. value(r.exactItem)
                .. " | count="
                .. value(r.count)
                .. " | matches="
                .. value(r.nameMatches)
                .. "/"
                .. value(r.idMatches)
                .. " | owner="
                .. value(r.ownerID)
                .. " | enabled="
                .. value(r.enabled)
        end
        return table.concat(out, "\n")
    end
    return P
end
