-- Selected, detached visual representation. No native handles, resource
-- requests, operations or inferred semantic roles. Parts own their decal
-- members just like their other meshes.
return function(V, describeComponent)
    local R = {}
    -- Each selection is a part with a caller-supplied role and explicitly
    -- resolved occurrence indices in the caller-owned native component list.
    -- Origin membership is useful evidence,
    -- not an automatic slot classifier (integrated iconic designs).
    function R.fromAssembly(components, selections)
        local out = {
            schema = "ironfixer-representation-v1",
            status = "unavailable",
            parts = {},
            issues = {},
        }
        if type(components) ~= "table" or type(selections) ~= "table" then
            return out
        end
        local claimed = {}
        local function issue(part, member, reason)
            out.issues[#out.issues + 1] = { part = part, occurrence = member, reason = reason }
        end
        for i, selection in ipairs(selections) do
            if
                type(selection) ~= "table"
                or type(selection.role) ~= "string"
                or type(selection.members) ~= "table"
            then
                issue(i, nil, "invalid-part-selection")
            else
                local part = { role = selection.role, components = {} }
                -- Slot is optional and provided by the caller, not derived from
                -- a parent or skinning name. Record labels/keys remain detached.
                if selection.slot ~= nil then
                    part.slot = V.capture(function()
                        return selection.slot
                    end, V.record)
                end
                out.parts[#out.parts + 1] = part
                for _, index in ipairs(selection.members) do
                    local c = type(index) == "number" and components[index] or nil
                    if not c then
                        issue(i, index, "mesh-unavailable")
                    elseif claimed[index] then
                        issue(i, index, "occurrence-already-selected")
                    else
                        local member = V.value(V.capture(function()
                            return describeComponent(c)
                        end, function(value)
                            return value
                        end))
                        if not member or not V.value(member.mesh) then
                            issue(i, index, "mesh-unavailable")
                        else
                            claimed[index] = true
                            member.occurrence = index
                            local role = type(selection.componentRoles) == "table"
                                and selection.componentRoles[index]
                            if type(role) == "string" then
                                member.role = role
                            end
                            part.components[#part.components + 1] = member
                        end
                    end
                end
            end
        end
        out.status = #out.issues > 0 and "partial" or "observed"
        return out
    end
    return R
end
