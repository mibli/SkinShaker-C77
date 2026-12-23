-- Read-only TweakDB recipe, not an assembled weapon or a visual switch plan.
-- Preserve record references and candidate order; inline record labels are
-- diagnostic only. No player, resource load, cache, or inventory access.
local Recipe = {}

local function key(id)
    if type(id) == "string" then
        return id ~= "" and id or nil
    end
    if not id then
        return nil
    end
    if id.length == 0 then
        return nil
    end
    return tostring(id.hash) .. ":" .. tostring(id.length)
end

local function getFlat(id, field)
    local flat = type(id) == "string" and id .. "." .. field or TweakDBID.new(id, "." .. field)
    return TweakDB:GetFlat(flat)
end

local function map(values, fn)
    if values == nil then
        return nil
    end
    local result = {}
    for _, value in ipairs(values) do
        result[#result + 1] = fn(value)
    end
    return result
end

-- Shared authored appearance fields. A targeted lookup does not traverse
-- candidates, presets or the blueprint.
local appearanceFields =
    { "entityName", "appearanceResourceName", "appearanceName", "visualTags", "itemType" }
function Recipe.readAppearance(id, read)
    if not key(id) then
        return nil
    end
    read = read or getFlat
    local result = { id = id }
    for _, field in ipairs(appearanceFields) do
        result[field] = read(id, field)
    end
    return result
end

function Recipe.read(id, read)
    read = read or getFlat
    if not key(id) then
        return nil, "invalid-record"
    end
    local function appearance(record)
        return Recipe.readAppearance(record, read)
    end

    local function candidates(record)
        return map(read(record, "itemPartList"), function(entry)
            return {
                id = entry,
                part = appearance(read(entry, "item")),
                weight = read(entry, "weight"),
                statModifierWeight = read(entry, "statModifierWeight"),
            }
        end)
    end

    local function listEntry(record, preset)
        return {
            id = record,
            slot = read(record, "slot"),
            candidates = candidates(record),
            optionalProbabilityCurveName = not preset
                    and read(record, "optionalProbabilityCurveName")
                or nil,
            part = preset and appearance(read(record, "itemPartPreset")) or nil,
        }
    end

    local result = appearance(id)
    if result.entityName == nil and result.itemType == nil then
        return nil, "record-not-found"
    end
    result.evolution = read(id, "evolution")
    result.available = map(read(id, "slotPartList"), function(entry)
        return listEntry(entry, false)
    end)
    result.presets = map(read(id, "slotPartListPreset"), function(entry)
        return listEntry(entry, true)
    end)

    -- The blueprint is its own tree. Do not equate slot availability with
    -- installed parts or component parentTransform / skinning bindings.
    local active = {}
    local function node(record, depth)
        local k = key(record)
        if not k then
            return nil
        end
        if active[k] then
            return { id = record, issue = "cycle" }
        end
        if depth > 32 then
            return { id = record, issue = "depth-limit" }
        end
        active[k] = true
        local entry =
            { id = record, slot = read(record, "slot"), prereqID = read(record, "prereqID") }
        entry.children = map(read(record, "childElements"), function(child)
            return node(child, depth + 1)
        end)
        active[k] = nil
        return entry
    end
    local blueprint = read(id, "blueprint")
    if key(blueprint) then
        result.blueprint = { id = blueprint, root = node(read(blueprint, "rootElement"), 0) }
    end
    return result
end

-- Compact, clipboard-friendly diagnostic; names are labels, not identity.
local function label(value)
    if value == nil then
        return "nil"
    end
    local ok, name = pcall(function()
        return value.value
    end)
    if ok and type(name) == "string" and name ~= "" then
        return name
    end
    return tostring(value)
end

function Recipe.format(recipe)
    if not recipe then
        return "no recipe"
    end
    local lines = {}
    local function add(line)
        lines[#lines + 1] = line
    end
    local function tags(values)
        if values == nil then
            return "nil"
        end
        local names = {}
        for _, v in ipairs(values) do
            names[#names + 1] = label(v)
        end
        return "[" .. table.concat(names, ", ") .. "]"
    end
    local function describe(part)
        if not part then
            return "(none)"
        end
        return label(part.id)
            .. " entity="
            .. label(part.entityName)
            .. " resource="
            .. label(part.appearanceResourceName)
            .. " appearance="
            .. label(part.appearanceName)
            .. " tags="
            .. tags(part.visualTags)
    end
    add(describe(recipe))
    add("itemType=" .. label(recipe.itemType) .. " evolution=" .. label(recipe.evolution))
    local function list(title, entries)
        add(title .. " (" .. (entries and tostring(#entries) or "missing") .. ")")
        for _, entry in ipairs(entries or {}) do
            add("  " .. label(entry.slot) .. " [" .. label(entry.id) .. "]")
            if entry.part then
                add("    preset: " .. describe(entry.part))
            end
            if entry.optionalProbabilityCurveName then
                add("    probability: " .. label(entry.optionalProbabilityCurveName))
            end
            if entry.candidates == nil then
                add("    candidates: missing")
            end
            for _, candidate in ipairs(entry.candidates or {}) do
                add(
                    "    candidate: "
                        .. describe(candidate.part)
                        .. " weight="
                        .. label(candidate.weight)
                )
            end
        end
    end
    list("Available parts", recipe.available)
    list("Preset parts", recipe.presets)
    local function tree(n, indent)
        if not n then
            add(indent .. "(missing node)")
            return
        end
        add(
            indent
                .. label(n.slot)
                .. " ["
                .. label(n.id)
                .. "] prereq="
                .. label(n.prereqID)
                .. (n.issue and " !" .. n.issue or "")
        )
        for _, child in ipairs(n.children or {}) do
            tree(child, indent .. "  ")
        end
    end
    if recipe.blueprint then
        add("Blueprint: " .. label(recipe.blueprint.id))
        tree(recipe.blueprint.root, "  ")
    else
        add("Blueprint: missing")
    end
    return table.concat(lines, "\n")
end

function Recipe.inspect(id)
    local ok, result, err = pcall(Recipe.read, id)
    if not ok then
        return "recipe-read-failed: " .. tostring(result)
    end
    if not result then
        return err
    end
    return Recipe.format(result)
end

return Recipe
