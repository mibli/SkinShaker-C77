-- Read-only representation of record, resource, logical-item and runtime
-- observations. It is not a finish recipe, a cache or an operation planner.
return function(core, recipe, values)
    local V = values or dofile("model_values.lua")(core)
    local catalogue = dofile("model_catalogue.lua")(V)
    local M = { catalogue = catalogue, format = V.format }

    local function flat(id, field)
        local key = type(id) == "string" and id .. "." .. field or TweakDBID.new(id, "." .. field)
        return TweakDB:GetFlat(key)
    end

    -- Reuse the existing recipe traversal; the ledger captures each field
    -- observation, including nil/error, with exact record references. Native
    -- refs and the intermediate recipe never leave this function.
    local fieldTypes = {
        entityName = V.name,
        appearanceResourceName = V.name,
        appearanceName = V.name,
        visualTags = V.list(V.name),
        tags = V.list(V.name),
        placementSlots = V.list(V.record),
        itemType = V.record,
        evolution = V.record,
        blueprint = V.record,
        slotPartList = V.list(V.record),
        slotPartListPreset = V.list(V.record),
        slot = V.record,
        itemPartList = V.list(V.record),
        item = V.record,
        itemPartPreset = V.record,
        statModifierWeight = V.list(V.record),
        optionalProbabilityCurveName = V.name,
        rootElement = V.record,
        childElements = V.list(V.record),
        prereqID = V.record,
    }

    -- Lightweight authored item lookup; the full record graph remains an
    -- explicit diagnostic operation. No candidate or blueprint traversal.
    function M.itemDefinition(id, read)
        if not read and type(id) == "string" then
            local ok, native = pcall(function()
                return TweakDBID.new(id)
            end)
            if not ok or not native then
                return { status = "invalid-record" }
            end
            id = native
        end
        read = read or flat
        local result = {
            id = V.capture(function()
                return id
            end, V.record),
            fields = {},
        }
        local function observe(record, field)
            local captured = V.capture(function()
                return read(record, field)
            end, fieldTypes[field] or V.scalar)
            result.fields[field] = captured
            return V.value(captured)
        end
        local ok, definition = pcall(recipe.readAppearance, id, observe)
        if not ok or not definition then
            result.status = "invalid-record"
            return result
        end
        for _, field in ipairs({ "tags", "placementSlots", "evolution" }) do
            observe(id, field)
        end
        result.status = (V.value(result.fields.entityName) or V.value(result.fields.itemType))
                and "observed"
            or "unavailable"
        return result
    end

    function M.record(id, read)
        -- Caller-supplied flat reader supports fixture records or an alternate
        -- public data source. In the actual CET adapter normalize the input ID.
        if not read and type(id) == "string" then
            local ok, native = pcall(function()
                return TweakDBID.new(id)
            end)
            if not ok or not native then
                return { status = "invalid-record", records = {} }
            end
            id = native
        end
        read = read or flat
        local result = {
            source = "effective-record-flats",
            coverage = "recipe-traversal-only",
            root = V.capture(function()
                return id
            end, V.record),
            records = {},
        }
        local entries, raw, nativeIDs = {}, {}, {}
        local function observe(record, field)
            local ref = V.record(record)
            local k = ref.key
            if not k then
                return nil
            end
            if not entries[k] then
                entries[k] = { id = ref, fields = {} }
                result.records[#result.records + 1] = entries[k]
                raw[k] = {}
                nativeIDs[k] = record
            end
            if entries[k].fields[field] then
                return raw[k][field]
            end
            local ok, value = pcall(read, record, field)
            entries[k].fields[field] = V.capture(function()
                if not ok then
                    error(value, 0)
                end
                return value
            end, fieldTypes[field] or V.scalar)
            if ok then
                raw[k][field] = value
                return value
            end
        end
        local ok, value, reason = pcall(recipe.read, id, observe)
        -- Only add optional item-oriented fields to records already identified
        -- as an item by the recipe traversal; never change the legacy reader.
        for _, node in ipairs(result.records) do
            if node.fields.itemType or node.fields.entityName then
                local native = nativeIDs[node.id.key]
                observe(native, "tags")
                observe(native, "placementSlots")
            end
        end
        if not ok then
            result.status = "incomplete"
            result.detail = tostring(value)
        elseif not value then
            result.status = "incomplete"
            result.detail = reason
        else
            result.status = "observed"
            result.traversalIssues = {}
            local function visit(node)
                if not node then
                    return
                end
                if node.issue then
                    result.traversalIssues[#result.traversalIssues + 1] =
                        { record = V.record(node.id), issue = node.issue }
                end
                for _, child in ipairs(node.children or {}) do
                    visit(child)
                end
            end
            if value.blueprint then
                visit(value.blueprint.root)
            end
        end
        return result
    end

    local function itemIdentity(id)
        return {
            record = V.capture(function()
                return ItemID.GetTDBID(id)
            end, V.record),
            combinedHash = V.capture(function()
                return ItemID.GetCombinedHash(id)
            end, V.uint),
            rngSeed = V.capture(function()
                return ItemID.GetRngSeed(id)
            end, V.uint),
            uniqueCounter = V.field(id, "uniqueCounter", V.uint),
            flags = V.field(id, "flags", V.uint),
        }
    end

    local function partIdentity(part, onPart, index)
        local slot = V.capture(function()
            return InnerItemData.GetSlotID(part)
        end, V.record)
        local item = V.capture(function()
            return InnerItemData.GetItemID(part)
        end, function(id)
            if onPart then
                onPart(id, index, slot)
            end
            return itemIdentity(id)
        end)
        return { slot = slot, item = item }
    end

    -- Equipment slots identify owned item instances, not the currently
    -- drawn world weapon or the inventory puppet's rendered entity.
    function M.equippedItem(slot)
        local out = { status = "unavailable" }
        if type(slot) ~= "number" or slot < 0 or slot % 1 ~= 0 then
            out.status = "invalid-slot"
            return out
        end
        out.slot = slot
        local ok, id = pcall(function()
            local player = Game.GetPlayer()
            local equipment = player
                and Game.GetScriptableSystemsContainer()
                    :Get("EquipmentSystem")
                    :GetPlayerData(player)
            if equipment then
                return equipment:GetItemInEquipSlot(gamedataEquipmentArea.Weapon, slot)
            end
        end)
        if not ok or not id then
            return out
        end
        local valid, isValid = pcall(ItemID.IsValid, id)
        if not valid then
            return out
        end
        if not isValid then
            out.status = "not-observed"
            return out
        end
        out.item = V.capture(function()
            return id
        end, itemIdentity)
        out.status = "observed"
        return out, id
    end

    -- Explicit owner and native item identity. No entity lookup, inventory
    -- enumeration, retry loop, cache or mutation.
    function M.itemData(owner, id)
        if not owner or not id then
            return nil
        end
        local ok, data = pcall(function()
            return Game.GetTransactionSystem():GetItemData(owner, id)
        end)
        if ok then
            return data
        end
    end

    -- Resolve exactly one logical slot through the engine's direct accessor.
    -- Membership and retrieval are separate; an empty slot is not a failed
    -- read. The original native ItemID is returned only for immediate use.
    function M.installedPart(data, slot)
        local out = { status = "unavailable", matches = {}, incomplete = false }
        if not data or not slot then
            return out
        end
        if type(slot) == "string" then
            local ok, native = pcall(function()
                return TweakDBID.new(slot)
            end)
            if not ok or not native then
                return out
            end
            slot = native
        end
        local wanted = V.record(slot)
        if not wanted.key then
            return out
        end
        local ok, present = pcall(function()
            return data:HasPartInSlot(slot)
        end)
        if not ok or type(present) ~= "boolean" then
            return out
        end
        if not present then
            out.status = "not-observed"
            return out
        end
        local function incomplete()
            out.status = "incomplete"
            out.incomplete = true
            return out
        end
        local found, part = pcall(function()
            return data:GetItemPart(slot)
        end)
        if not found or not part then
            return incomplete()
        end
        local observed = V.capture(function()
            return InnerItemData.GetSlotID(part)
        end, V.record)
        local identity = V.value(observed)
        if not identity or identity.key ~= wanted.key then
            return incomplete()
        end
        local got, native = pcall(function()
            return InnerItemData.GetItemID(part)
        end)
        if not got or not native then
            return incomplete()
        end
        local item = V.capture(function()
            return native
        end, itemIdentity)
        out.matches[1] = { slot = observed, item = item }
        local value = V.value(item)
        if
            not value
            or not V.value(value.record)
            or not V.value(value.combinedHash)
            or V.value(value.combinedHash) == "0"
        then
            return incomplete()
        end
        out.status = "observed"
        return out, native
    end

    function M.item(data, onPart)
        if not data then
            return { status = "unavailable" }
        end
        return {
            status = "observed",
            parts = V.capture(
                function()
                    return data:GetItemParts()
                end,
                V.list(function(part, index)
                    return partIdentity(part, onPart, index)
                end)
            ),
            usedSlots = V.capture(function()
                return data:GetUsedSlotsOnItem()
            end, V.list(V.record)),
            emptySlots = V.capture(function()
                return data:GetEmptySlotsOnItem()
            end, V.list(V.record)),
            usesVariants = V.capture(function()
                return data:UsesVariants()
            end),
            variant = V.capture(function()
                return data:GetVariant()
            end),
            dynamicTags = V.capture(function()
                return data:GetDynamicTags()
            end, V.list(V.name)),
        }
    end

    local components = dofile("model_components.lua")(V)
    M.definitionComponent = components.definition
    M.component = components.live
    M.represent = dofile("model_representation.lua")(V, components.recipe).fromAssembly

    -- Read already-assigned resources for an exact live entity and explicitly
    -- selected mesh hashes. No requests, material mutation, slot/role guessing
    -- or collapsing repeated occurrences. Missing references are unavailable.
    function M.meshCatalogue(entity, expectedEntity, expectedItem, hashes)
        local out = {
            schema = "ironfixer-live-mesh-catalogue-v1",
            status = "unavailable",
            consistency = "non-atomic",
            occurrences = {},
        }
        local function fail(reason)
            out.reason = reason
            return out
        end
        expectedEntity, expectedItem = V.uint(expectedEntity), V.uint(expectedItem)
        if
            not expectedEntity
            or expectedEntity == "0"
            or not expectedItem
            or expectedItem == "0"
            or type(hashes) ~= "table"
        then
            return fail("invalid-target")
        end
        local wanted, requested, n = {}, {}, 0
        for k, h in pairs(hashes) do
            local digits = V.uint(h)
            if
                type(k) ~= "number"
                or k % 1 ~= 0
                or k < 1
                or k > 16
                or not digits
                or digits == "0"
                or wanted[digits]
            then
                return fail("invalid-hashes")
            end
            wanted[digits] = true
            requested[k] = digits
            n = n + 1
        end
        if n == 0 then
            return fail("no-target-hashes")
        end
        for i = 1, n do
            if not requested[i] then
                return fail("invalid-hashes")
            end
        end
        out.requestedHashes = requested
        out.entityID = V.capture(function()
            return entity:GetEntityID().hash
        end, V.uint)
        out.item = V.capture(function()
            return entity:GetItemID()
        end, itemIdentity)
        local identity = V.value(out.item)
        if
            V.value(out.entityID) ~= expectedEntity
            or not identity
            or V.value(identity.combinedHash) ~= expectedItem
        then
            return fail("identity-mismatch")
        end
        out.attached = V.capture(function()
            return entity:IsAttached()
        end)
        if V.value(out.attached) ~= true then
            return fail("entity-not-attached")
        end
        local list = V.capture(
            function()
                return entity:GetComponents()
            end,
            V.list(function(c, i)
                local mesh = V.capture(function()
                    return c.mesh.hash
                end, V.uint)
                if not wanted[V.value(mesh)] then
                    return { matched = false, mesh = mesh }
                end
                local row = { matched = true, occurrence = i, component = M.component(c) }
                row.resource = V.capture(function()
                    return c.meshResource
                end, function(resource)
                    return {
                        appearances = V.field(
                            resource,
                            "appearances",
                            V.list(function(a)
                                return {
                                    name = V.field(a, "name", V.name),
                                    chunkMaterials = V.field(a, "chunkMaterials", V.list(V.name)),
                                }
                            end)
                        ),
                    }
                end)
                return row
            end)
        )
        if not V.value(list) then
            return fail("component-list-unavailable")
        end
        out.unreadableOccurrences = {}
        out.unresolvedMeshOccurrences = {}
        for i, f in ipairs(V.value(list)) do
            local row = V.value(f)
            if not row then
                out.unreadableOccurrences[#out.unreadableOccurrences + 1] = i
            elseif row.matched then
                out.occurrences[#out.occurrences + 1] = row
            elseif not V.value(row.mesh) then
                out.unresolvedMeshOccurrences[#out.unresolvedMeshOccurrences + 1] =
                    { occurrence = i, mesh = row.mesh }
            end
        end
        out.status = #out.occurrences > 0 and "observed" or "not-observed"
        return out
    end

    function M.requestAppearance(path, loader)
        return catalogue.request(path, loader)
    end
    function M.pollAppearance(request)
        return catalogue.poll(request, function(resource, path)
            return catalogue.describeAppearance(resource, path, M.definitionComponent)
        end)
    end

    local function nameKey(field)
        local n = V.value(field)
        -- The empty engine name is not a useful candidate.
        return n
            and n.label ~= "None"
            and n.label ~= ""
            and n.key ~= "hash:0"
            and n.key ~= "words:0:0"
            and n.key
    end

    -- Occurrences are addressed only within this snapshot by list position.
    -- Grouping uses reported provenance and structural labels, not semantic
    -- part roles, attachments, visibility or unique runtime identity.
    function M.group(components)
        local result = {
            origins = {},
            skinning = {},
            parents = {},
            parentCandidates = {},
            unresolvedOrigins = {},
        }
        local buckets = { origins = {}, skinning = {}, parents = {} }
        local names = {}
        local function add(kind, k, index, extra)
            local existing = buckets[kind][k]
            if not existing then
                existing = extra or {}
                existing.key = k
                existing.members = {}
                buckets[kind][k] = existing
                result[kind][#result[kind] + 1] = existing
            end
            existing.members[#existing.members + 1] = index
        end
        for i, field in ipairs(components) do
            local c = V.value(field)
            if c then
                local n = nameKey(c.name)
                if n then
                    names[n] = names[n] or {}
                    names[n][#names[n] + 1] = i
                end
                local resource = V.value(c.appearanceResource)
                local appearance = nameKey(c.appearanceName)
                if resource and resource ~= "0" and appearance then
                    add(
                        "origins",
                        resource .. "/" .. appearance,
                        i,
                        { resource = resource, appearance = c.appearanceName }
                    )
                else
                    result.unresolvedOrigins[#result.unresolvedOrigins + 1] = i
                end
                local skin = nameKey(c.skinning)
                local parent = nameKey(c.parent)
                if skin then
                    add("skinning", skin, i, { binding = c.skinning })
                end
                if parent then
                    add("parents", parent, i, { binding = c.parent })
                end
            else
                result.unresolvedOrigins[#result.unresolvedOrigins + 1] = i
            end
        end
        for i, field in ipairs(components) do
            local c = V.value(field)
            local parent = c and nameKey(c.parent)
            if parent then
                local candidates = {}
                for _, j in ipairs(names[parent] or {}) do
                    if i ~= j then
                        candidates[#candidates + 1] = j
                    end
                end
                result.parentCandidates[#result.parentCandidates + 1] = {
                    member = i,
                    binding = c.parent,
                    matches = candidates,
                    status = #candidates == 0 and "not-observed"
                        or (#candidates == 1 and "candidate" or "ambiguous"),
                }
            end
        end
        return result
    end

    function M.entity(entity, context, includeRecords, host)
        local result = { context = context or "caller-supplied", status = "unavailable" }
        result.hostEntityID = V.capture(function()
            return host and host:GetEntityID().hash
        end, V.uint)
        if not entity then
            return result
        end
        result.status = "observed"
        result.entityID = V.capture(function()
            return entity:GetEntityID().hash
        end, V.uint)
        result.attached = V.capture(function()
            return entity:IsAttached()
        end)
        result.template = V.capture(function()
            return ResRef.GetHash(entity:GetTemplatePath())
        end, V.uint)
        result.appearance = V.capture(function()
            return entity:GetCurrentAppearanceName()
        end, V.name)
        local function recordGraph(id)
            return V.capture(function()
                return ItemID.GetTDBID(id)
            end, function(record)
                return M.record(record)
            end)
        end
        if includeRecords then
            result.recordGraphs = { root = { status = "unavailable" }, installed = {} }
        end
        result.transactionAppearance = { status = "unavailable" }
        result.item = V.capture(function()
            return entity:GetItemID()
        end, function(id)
            if includeRecords then
                result.recordGraphs.root = recordGraph(id)
            end
            result.transactionAppearance = V.capture(function()
                if host then
                    return Game.GetTransactionSystem():GetItemAppearance(host, id)
                end
            end, V.name)
            return itemIdentity(id)
        end)
        result.logicalItem = V.capture(function()
            return entity:GetItemData()
        end, function(data)
            return M.item(data, includeRecords and function(id, index, slot)
                -- A failed/missing ID must not shift later occurrence indices.
                local installed = result.recordGraphs.installed
                installed[#installed + 1] = {
                    occurrence = index,
                    slot = slot,
                    item = { status = "available", value = itemIdentity(id) },
                    graph = recordGraph(id),
                }
            end or nil)
        end)
        result.components = V.capture(function()
            return entity:GetComponents()
        end, V.list(M.component))
        if result.components.value then
            result.groups = M.group(result.components.value)
        end
        return result
    end

    -- Never conflate the world hand with an inventory selection. The caller
    -- may also supply a specific entity with an explicit context to M.entity.
    function M.capture(context, includeRecords)
        if context ~= "world" and context ~= "inventory" then
            return { context = context, status = "unsupported-context" }
        end
        local ok, entity, host = pcall(function()
            if context == "world" then
                local p = Game.GetPlayer()
                return p and p:GetWeaponRight(), p
            end
            local p = Game.GetPlayerSystem():GetInventoryPuppet()
            return p and Game.GetTransactionSystem()
                :GetItemInSlot(p, TweakDBID.new("AttachmentSlots.WeaponRight")),
                p
        end)
        if not ok then
            return { context = context, status = "error", detail = tostring(entity) }
        end
        return M.entity(entity, context, includeRecords, host)
    end

    -- Compact console/clipboard view. M.format remains the lossless field
    -- observation view for inspecting errors and unknowns in detail.
    function M.summary(s)
        local function label(field)
            if not field then
                return "unavailable"
            end
            if field.status ~= "available" then
                return field.status
            end
            local v = field.value
            if type(v) == "table" then
                return v.label or v.key or "(no label)"
            end
            return tostring(v)
        end
        local item = V.value(s.item) or {}
        local data = V.value(s.logicalItem) or {}
        local lines = {
            "Context: "
                .. tostring(s.context)
                .. " | "
                .. tostring(s.status)
                .. " | host="
                .. label(s.hostEntityID),
            "Item: "
                .. label(item.record)
                .. " | hash="
                .. label(item.combinedHash)
                .. " | seed="
                .. label(item.rngSeed)
                .. " | counter="
                .. label(item.uniqueCounter)
                .. " | flags="
                .. label(item.flags),
            "Entity: "
                .. label(s.entityID)
                .. " | attached="
                .. label(s.attached)
                .. " | template="
                .. label(s.template)
                .. " | appearance="
                .. label(s.appearance)
                .. " | transactionAppearance="
                .. label(s.transactionAppearance),
            "Variant: " .. label(data.variant) .. " | usesVariants=" .. label(data.usesVariants),
            "Logical parts: "
                .. (
                    data.parts and data.parts.value and tostring(#data.parts.value)
                    or label(data.parts)
                ),
        }
        for i, part in ipairs(V.value(data.parts) or {}) do
            local p = V.value(part) or {}
            local id = V.value(p.item) or {}
            lines[#lines + 1] = i
                .. " | "
                .. label(p.slot)
                .. " | "
                .. label(id.record)
                .. " | hash="
                .. label(id.combinedHash)
                .. " | seed="
                .. label(id.rngSeed)
                .. " | counter="
                .. label(id.uniqueCounter)
                .. " | flags="
                .. label(id.flags)
        end
        local components = V.value(s.components)
        lines[#lines + 1] = "Components: "
            .. (components and tostring(#components) or label(s.components))
        for i, field in ipairs(components or {}) do
            local c = V.value(field)
            if c then
                lines[#lines + 1] = i
                    .. " | "
                    .. label(c.name)
                    .. " | "
                    .. label(c.class)
                    .. " | owner="
                    .. label(c.owner)
                    .. " | origin="
                    .. label(c.appearanceResource)
                    .. "/"
                    .. label(c.appearanceName)
                    .. " | mesh="
                    .. label(c.mesh)
                    .. "/"
                    .. label(c.meshAppearance)
                    .. " | cruid="
                    .. label(c.cruid)
                    .. " | skinning="
                    .. label(c.skinning)
                    .. " | parent="
                    .. label(c.parent)
                    .. " | mask="
                    .. label(c.chunkMask)
                    .. " | enabled="
                    .. label(c.enabled)
            else
                lines[#lines + 1] = i .. " | " .. label(field)
            end
        end
        return table.concat(lines, "\n")
    end

    -- Join only exact record alias -> factory row -> reported resource hash.
    -- No selection of a winning provider, no matching on component suffixes.
    function M.links(snapshot, index)
        local result = { coverage = "observed-factory-joins", providers = {} }
        if not snapshot.recordGraphs or not index then
            result.status = "unavailable"
            return result
        end
        local function provider(kind, identity, graph, occurrence, slot)
            local g = V.value(graph)
            local row = {
                kind = kind,
                item = identity,
                occurrence = occurrence,
                slot = slot,
                alias = { status = "unavailable" },
                origins = {},
            }
            result.providers[#result.providers + 1] = row
            local root = g and V.value(g.root)
            if root then
                for _, record in ipairs(g.records) do
                    if record.id.key and record.id.key == root.key then
                        row.alias = record.fields.appearanceResourceName or row.alias
                        row.entityAlias = record.fields.entityName
                        break
                    end
                end
            end
            local entityAlias = V.value(row.entityAlias)
            if
                entityAlias
                and entityAlias.label
                and entityAlias.label ~= "None"
                and entityAlias.label ~= ""
            then
                row.entityLookup = catalogue.find(
                    index,
                    kind == "root" and "entities" or "partEntities",
                    entityAlias.label
                )
                -- Only the root entity template was sampled. Don't compare it to
                -- part-entity aliases or infer a missing attachment from the result.
                if kind == "root" then
                    row.templateCandidates = {}
                    for _, match in ipairs(row.entityLookup.matches) do
                        local hash = V.value(match.row.resourceHash)
                        if hash and hash ~= "0" and hash == V.value(snapshot.template) then
                            row.templateCandidates[#row.templateCandidates + 1] = match.index
                        end
                    end
                end
            end
            local alias = V.value(row.alias)
            local factoryKind = kind == "root" and "weaponAppearances" or "partAppearances"
            if not alias or not alias.label or alias.label == "None" or alias.label == "" then
                row.lookup = { status = "unavailable", matches = {} }
                return
            end
            row.lookup = catalogue.find(index, factoryKind, alias.label)
            for _, match in ipairs(row.lookup.matches) do
                local hash = V.value(match.row.resourceHash)
                if hash and hash ~= "0" then
                    for i, origin in ipairs(snapshot.groups and snapshot.groups.origins or {}) do
                        if origin.resource == hash then
                            row.origins[#row.origins + 1] =
                                { factoryRow = match.index, originGroup = i }
                        end
                    end
                end
            end
        end
        provider("root", snapshot.item, snapshot.recordGraphs.root)
        for _, part in ipairs(snapshot.recordGraphs.installed) do
            provider("installed-part", part.item, part.graph, part.occurrence, part.slot)
        end
        result.status = "observed"
        return result
    end

    -- Compare multisets of observed component descriptors. Occurrence order
    -- and entity owner are not used to pair components across samples.
    -- A difference is just a difference in observed data, not a proof of
    -- reload, cache invalidation or a successful visual operation.
    function M.compare(before, after)
        local result = {
            before = {
                context = before.context,
                hostEntityID = before.hostEntityID,
                entityID = before.entityID,
                item = before.item,
            },
            after = {
                context = after.context,
                hostEntityID = after.hostEntityID,
                entityID = after.entityID,
                item = after.item,
            },
            status = "unavailable",
            added = {},
            removed = {},
        }
        local left = V.value(before.components)
        local right = V.value(after.components)
        if not left or not right then
            return result
        end
        result.status = "observed"
        local function tally(list)
            local map = {}
            for _, field in ipairs(list) do
                local v = V.value(field)
                local descriptor = {}
                if v then
                    for k, value in pairs(v) do
                        if k ~= "owner" then
                            descriptor[k] = value
                        end
                    end
                else
                    descriptor.observation = field
                end
                local key = V.format(descriptor)
                if not map[key] then
                    map[key] = { count = 0, descriptor = descriptor }
                end
                map[key].count = map[key].count + 1
            end
            return map
        end
        local a, b = tally(left), tally(right)
        local function difference(old, new, out)
            local keys = {}
            for k in pairs(new) do
                keys[#keys + 1] = k
            end
            table.sort(keys)
            for _, k in ipairs(keys) do
                local n = new[k].count - (old[k] and old[k].count or 0)
                if n > 0 then
                    out[#out + 1] = { count = n, descriptor = new[k].descriptor }
                end
            end
        end
        difference(a, b, result.added)
        difference(b, a, result.removed)
        result.beforeCount = #left
        result.afterCount = #right
        -- Compare identity and logical state separately from membership.
        if V.value(before.logicalItem) and V.value(after.logicalItem) then
            result.logicalItemComparison = V.format(before.logicalItem)
                        == V.format(after.logicalItem)
                    and "same-observation"
                or "different-observation"
        else
            result.logicalItemComparison = "unavailable"
        end
        return result
    end

    return M
end
