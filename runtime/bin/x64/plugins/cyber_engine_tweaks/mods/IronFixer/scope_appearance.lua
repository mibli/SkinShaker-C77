-- Shared mounted attachment material resolver: scope and interchangeable muzzle.
-- No resource loads, component injection or polling.
local ALIASES = {
    short_02 = {
        military1 = "military_1",
        military2 = "military_2",
        neon1 = "neon_1",
        neon2 = "neon_2",
        pimp1 = "pimp_1",
        pimp2 = "pimp_2",
    },
    short_03 = { frank = "Frank_Kenshin" },
}

-- Eligibility and native choices are owned by the client's catalogue.
-- IronFixer only needs the structural role and native mesh alias mapping.
local Scope = {}
local function read(fn)
    local ok, value = pcall(fn)
    if ok then
        return value
    end
end

local function meshName(model, tag, names)
    -- Selection validity is checked by the caller. Restoration also accepts
    -- a native source tag that is not offered by the picker.
    local alias = ALIASES[model] and ALIASES[model][tag]
    if alias and names[alias] then
        return alias
    end
    if names[tag] then
        return tag
    end
end

local function catalogue(c, iron)
    local entries = read(function()
        return c.meshResource.appearances
    end)
    if type(entries) ~= "table" or #entries == 0 then
        return nil
    end
    local names = {}
    for _, entry in ipairs(entries) do
        local name = iron.name(entry.name)
        if name ~= "" and name ~= "None" then
            names[name] = true
        end
    end
    return names
end

local function origin(c, iron)
    local path = read(function()
        return ResRef.GetHash(c.appearancePath)
    end)
    local tag = read(function()
        return iron.name(c.appearanceName)
    end)
    return iron.hash(path), tag
end

-- The animated Scope anchor identifies the actual assembled provider.
-- All candidates must also be bound to Scope and report that same origin.
-- Multiple conflicting anchors mean no safe provider.
local function provider(components, iron, role)
    local path, tag
    for _, c in ipairs(components) do
        if read(function()
            return iron.name(c:GetName())
        end) == role then
            local p, t = origin(c, iron)
            if not p or not t or t == "" or t == "None" then
                return nil
            end
            if path and (path ~= p or tag ~= t) then
                return nil
            end
            path, tag = p, t
        end
    end
    return path, tag
end

-- Scope is a structural role, not a list of mesh paths or component names.
-- The live mesh catalogue supplies capabilities; the pack owns which looks
-- it exposes. Restore the provider's corresponding native look or default.
-- Neither inference guarantees the exact authored component-level look;
-- a fresh native assembly is authoritative for that level of restoration.
local function apply(entity, model, tag, iron, role)
    local report =
        { status = "unavailable", changed = 0, unchanged = 0, failed = 0, unsupported = 0 }
    if not entity or not entity:IsAttached() then
        return report
    end
    if tag ~= nil and (type(tag) ~= "string" or tag == "" or tag == "None") then
        return report
    end
    local components = entity:GetComponents()
    local path, original = provider(components, iron, role)
    if not path then
        return report
    end
    report.status = "observed"
    for _, c in ipairs(components) do
        local binding = read(function()
            return iron.name(c.skinning.bindName)
        end)
        local parent = read(function()
            return iron.name(c.parentTransform.bindName)
        end)
        -- A mesh appearance property and its live catalogue are sufficient;
        -- no mesh resource hash or component name is needed for application.
        local current = (binding == role or parent == role)
            and read(function()
                return c.meshAppearance
            end)
        if current and iron.name(current) ~= "None" then
            local p, t = origin(c, iron)
            if p == path and t == original then
                local names = catalogue(c, iron)
                if not names then
                    report.unsupported = report.unsupported + 1
                else
                    local base = meshName(model, original, names) or (names.default and "default")
                    local desired = tag and meshName(model, tag, names)
                    local target = desired or base
                    if target then
                        local result = iron.applyComponent(c, target)
                        if result == "changed" then
                            report.changed = report.changed + 1
                        elseif result == "unchanged" then
                            report.unchanged = report.unchanged + 1
                        else
                            report.failed = report.failed + 1
                        end
                    else
                        report.unsupported = report.unsupported + 1
                    end
                end
            end
        end
    end
    return report
end
function Scope.apply(entity, model, tag, iron)
    return apply(entity, model, tag, iron, "Scope")
end

-- Only audited ordinary silencers have a pack at present. The mounted
-- native provider remains the sole source of visual origin.
local Muzzle = {}
function Muzzle.apply(entity, model, tag, iron)
    return apply(entity, model, tag, iron, "Muzzle")
end
Scope.muzzle = Muzzle
return Scope
