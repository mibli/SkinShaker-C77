-- Common visual descriptor for authored and live components. Keep
-- reported origin, mesh look, bindings and visibility distinct.
return function(V)
    local C = {}
    local function binding(c, field, key, convert)
        return V.capture(function()
            local b = c[field]
            if b then
                return b[key]
            end
        end, convert)
    end

    local function describe(c)
        return {
            class = V.capture(function()
                return c:GetClassName()
            end, V.name),
            mesh = binding(c, "mesh", "hash", V.uint),
            meshAppearance = V.field(c, "meshAppearance", V.name),
            skinning = binding(c, "skinning", "bindName", V.name),
            parent = binding(c, "parentTransform", "bindName", V.name),
            chunkMask = V.field(c, "chunkMask", V.uint),
            alwaysVisible = V.field(c, "alwaysVisible"),
        }
    end

    function C.definition(c)
        local d = describe(c)
        d.name = V.field(c, "name", V.name)
        return d
    end

    local function occurrence(c)
        local d = describe(c)
        d.name = V.capture(function()
            return c:GetName()
        end, V.name)
        d.cruid = V.capture(function()
            return Game.CRUIDToHash(c.id)
        end, V.uint)
        d.enabled = V.capture(function()
            return c:IsEnabled()
        end)
        d.appearanceResource = V.capture(function()
            return ResRef.GetHash(c.appearancePath)
        end, V.uint)
        d.appearanceName = V.field(c, "appearanceName", V.name)
        return d
    end

    function C.live(c)
        local d = occurrence(c)
        d.owner = V.capture(function()
            local owner = c:GetEntity()
            return owner and owner:GetEntityID().hash
        end, V.uint)
        return d
    end

    -- Extra native reads are opt-in. The periodic legacy observer should not
    -- query animation/pose data on every component or change its comparisons.
    function C.recipe(c)
        local d = occurrence(c)
        d.skinEnabled = binding(c, "skinning", "enabled")
        d.parentSlot = binding(c, "parentTransform", "slotName", V.name)
        d.parentEnabled = binding(c, "parentTransform", "enabled")
        d.lodMode = V.field(c, "LODMode", V.enum)
        d.visualScale = V.field(c, "visualScale", V.vector3)
        d.visibilityAnimationParam = V.field(c, "visibilityAnimationParam", V.name)
        d.renderingPlaneAnimationParam = V.field(c, "renderingPlaneAnimationParam", V.name)
        d.renderingPlane = V.field(c, "renderingPlane", V.enum)
        d.position = V.capture(function()
            return c:GetLocalPosition()
        end, V.vector4)
        d.rotation = V.capture(function()
            return c:GetLocalOrientation()
        end, V.quaternion)
        return d
    end

    return C
end
