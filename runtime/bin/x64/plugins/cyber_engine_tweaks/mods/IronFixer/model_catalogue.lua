-- Explicit, caller-owned resource requests. No global cache or polling hook.
return function(V)
    local C = {}
    local factories = {
        { "entities", "weapons.csv" },
        { "weaponAppearances", "weapons_appearances.csv" },
        { "partAppearances", "parts_appearances.csv" },
        { "partEntities", "weapon_parts.csv" },
    }
    local base = "base\\gameplay\\factories\\items\\weapons\\"

    local function load(path)
        return Game.GetResourceDepot():LoadResource(ResRef.FromString(path))
    end

    -- Native tokens are deliberately confined to these explicit request
    -- objects. Only poll results are value snapshots; discard requests when
    -- finished or on session change.
    function C.request(path, loader)
        local ok, token = pcall(loader or load, path)
        if not ok then
            return { path = path, status = "error", detail = tostring(token) }
        end
        if not token then
            return { path = path, status = "unavailable" }
        end
        return { path = path, status = "requested", token = token }
    end

    function C.poll(request, describe)
        if request.status ~= "requested" then
            return { path = request.path, status = request.status, detail = request.detail }
        end
        local ok, status, value = pcall(function()
            local t = request.token
            if t:IsFailed() then
                return "failed"
            end
            if not t:IsLoaded() then
                return "pending"
            end
            local resource = t:GetResource()
            if not resource then
                return "unavailable"
            end
            return "available", describe(resource, request.path)
        end)
        if not ok then
            return { path = request.path, status = "error", detail = tostring(status) }
        end
        return { path = request.path, status = status, value = value }
    end

    function C.requestFactory(kind, loader)
        for _, f in ipairs(factories) do
            if f[1] == kind then
                return C.request(base .. f[2], loader)
            end
        end
        return { status = "unavailable", detail = "unknown-factory" }
    end

    function C.requestFactories(loader)
        local requests = {}
        for _, f in ipairs(factories) do
            requests[f[1]] = C.requestFactory(f[1], loader)
        end
        return requests
    end

    local function factoryColumns(resource)
        local headers = V.field(resource, "headers", V.list(V.scalar))
        local columns = {}
        for i, field in ipairs(headers.value or {}) do
            local header = field.value
            if type(header) == "string" then
                if columns[header] ~= nil then
                    columns[header] = false
                else
                    columns[header] = i
                end
            end
        end
        return headers, columns
    end

    local function hashResourcePath(path)
        return ResRef.GetHash(ResRef.FromString(path))
    end

    local function factoryRow(row, columns, hashPath)
        local values = V.array(row, V.scalar)
        if not values then
            return nil
        end
        local alias = columns.name and values[columns.name] or { status = "unavailable" }
        local depotPath = columns.path and values[columns.path] or { status = "unavailable" }
        local resourceHash = { status = "unavailable" }
        if type(depotPath.value) == "string" and depotPath.value ~= "" then
            resourceHash = V.capture(function()
                return hashPath(depotPath.value)
            end, V.uint)
        end
        return { cells = values, alias = alias, depotPath = depotPath, resourceHash = resourceHash }
    end

    -- Full index retained for diagnostics; normal lookups can read one
    -- factory and hash only the matching resource rows below.
    function C.describeFactory(resource, path, hashPath)
        local headers, columns = factoryColumns(resource)
        return {
            path = path,
            headers = headers,
            columns = columns,
            rows = V.field(
                resource,
                "data",
                V.list(function(row)
                    return factoryRow(row, columns, hashPath or hashResourcePath)
                end)
            ),
        }
    end

    function C.pollFactoryAlias(request, alias, hashPath)
        return C.poll(request, function(resource)
            local _, columns = factoryColumns(resource)
            local result = { matches = {}, incomplete = false }
            if
                type(alias) ~= "string"
                or not columns.name
                or not columns.path
                or type(resource.data) ~= "table"
            then
                result.status = "unavailable"
                return result
            end
            for index, row in pairs(resource.data) do
                if type(index) ~= "number" or index < 1 or index % 1 ~= 0 then
                    result.incomplete = true
                else
                    local name = V.field(row, columns.name, V.scalar)
                    if name.status ~= "available" or type(name.value) ~= "string" then
                        result.incomplete = true
                    elseif name.value == alias then
                        local projected = factoryRow(row, columns, hashPath or hashResourcePath)
                        if projected then
                            result.matches[#result.matches + 1] = { index = index, row = projected }
                        else
                            result.incomplete = true
                        end
                    end
                end
            end
            table.sort(result.matches, function(a, b)
                return a.index < b.index
            end)
            result.status = #result.matches == 0
                    and (result.incomplete and "incomplete" or "not-observed")
                or (#result.matches == 1 and "candidate" or "ambiguous")
            return result
        end)
    end

    function C.pollFactories(requests, hashPath)
        local result = { coverage = "enumerated-factories-only", factories = {} }
        for _, f in ipairs(factories) do
            local request = requests[f[1]]
            result.factories[f[1]] = request
                    and C.poll(request, function(r, p)
                        return C.describeFactory(r, p, hashPath)
                    end)
                or { status = "unavailable", path = base .. f[2] }
        end
        return result
    end

    -- Alias lookup is scoped to the requested factory. No guessing between
    -- weapon/part aliases or equating a missing row with a missing resource.
    function C.find(catalogue, kind, alias)
        local factory = catalogue.factories[kind]
        local matches = {}
        if not factory or factory.status ~= "available" or not factory.value.rows.value then
            return { status = "unavailable", matches = matches }
        end
        local incomplete = not factory.value.columns or type(factory.value.columns.name) ~= "number"
        for i, field in ipairs(factory.value.rows.value) do
            local row = field.value
            if not row or type(row.alias.value) ~= "string" then
                incomplete = true
            elseif row.alias.value == alias then
                matches[#matches + 1] = { index = i, row = row }
            end
        end
        local status = #matches == 0 and (incomplete and "incomplete" or "not-observed")
            or (#matches == 1 and "candidate" or "ambiguous")
        return { status = status, matches = matches, incomplete = incomplete }
    end

    -- Target one authored appearance by its exact exposed name. The cooked
    -- dependency list is a set of asset references, not a component recipe.
    -- Repeated definitions remain separate occurrences.
    function C.pollDefinition(request, name)
        return C.poll(request, function(resource)
            local result = { matches = {}, incomplete = false }
            if type(name) ~= "string" or type(resource.appearances) ~= "table" then
                result.status = "unavailable"
                return result
            end
            local function dependency(raw)
                return V.uint(ResRef.GetHash(raw))
            end
            for index, a in pairs(resource.appearances) do
                if type(index) ~= "number" or index < 1 or index % 1 ~= 0 then
                    result.incomplete = true
                else
                    local label = V.field(a, "name", V.name)
                    local observed = V.value(label)
                    if not observed or not observed.label then
                        result.incomplete = true
                    elseif observed.label == name then
                        result.matches[#result.matches + 1] = {
                            index = index,
                            name = label,
                            resolvedDependencies = V.field(
                                a,
                                "resolvedDependencies",
                                V.list(dependency)
                            ),
                            looseDependencies = V.field(a, "looseDependencies", V.list(dependency)),
                        }
                    end
                end
            end
            table.sort(result.matches, function(a, b)
                return a.index < b.index
            end)
            result.status = #result.matches == 0
                    and (result.incomplete and "incomplete" or "not-observed")
                or (#result.matches == 1 and "candidate" or "ambiguous")
            return result
        end)
    end

    -- The runtime referencePoseMS is populated in the tested Liberty rig,
    -- even where offline serialized pose data is empty. No path inference,
    -- parent hierarchy decoding or live animation/bone sampling.
    function C.pollRigPose(request, bone)
        return C.poll(request, function(resource)
            local result = { matches = {}, incomplete = false }
            local names, poses = resource.boneNames, resource.referencePoseMS
            if type(bone) ~= "string" or type(names) ~= "table" or type(poses) ~= "table" then
                result.status = "unavailable"
                return result
            end
            for index, name in pairs(names) do
                if type(index) ~= "number" or index < 1 or index % 1 ~= 0 then
                    result.incomplete = true
                else
                    local observed = V.capture(function()
                        return name
                    end, V.name)
                    local value = V.value(observed)
                    if not value or not value.label then
                        result.incomplete = true
                    elseif value.label == bone then
                        result.matches[#result.matches + 1] = {
                            index = index,
                            bone = observed,
                            pose = V.field(poses, index, V.pose),
                        }
                    end
                end
            end
            table.sort(result.matches, function(a, b)
                return a.index < b.index
            end)
            if #result.matches == 1 then
                local pose = V.value(result.matches[1].pose)
                result.status = pose
                        and V.value(pose.position)
                        and V.value(pose.rotation)
                        and V.value(pose.scale)
                        and "candidate"
                    or "incomplete"
            elseif #result.matches > 1 then
                result.status = "ambiguous"
            else
                result.status = result.incomplete and "incomplete" or "not-observed"
            end
            return result
        end)
    end

    local function count(raw)
        if type(raw) == "table" then
            return #raw
        end
    end

    -- These are the fields visible in this resource view, not a decoded
    -- complete definition. Optional authoring fields may be absent/renamed.
    function C.describeAppearance(resource, path, describeComponent)
        local result = {
            path = path,
            coverage = "public-resource-view",
            requestedResourceHash = V.capture(function()
                return ResRef.GetHash(ResRef.FromString(path))
            end, V.uint),
        }
        for _, field in ipairs({ "baseEntityType", "partType" }) do
            result[field] = V.field(resource, field, V.name)
        end
        local function metadata(raw)
            local scalar = V.scalar(raw)
            if scalar ~= nil then
                return { scalar = scalar, exposedType = type(raw) }
            end
            -- Merely report recognizable field shapes. In particular do not
            -- infer that an authoring preset is a runtime TweakDB reference.
            return {
                exposedType = type(raw),
                hash = V.field(raw, "hash", V.uint),
                length = V.field(raw, "length", V.uint),
            }
        end
        result.preset = V.field(resource, "preset", metadata)
        result.baseEntity = V.field(resource, "baseEntity", function(r)
            return V.uint(ResRef.GetHash(r))
        end)
        result.definitions = V.field(
            resource,
            "appearances",
            V.list(function(a)
                local def = {
                    name = V.field(a, "name", V.name),
                    parentAppearance = V.field(a, "parentAppearance", V.name),
                    preset = V.field(a, "preset", metadata),
                    tags = V.capture(function()
                        return a.visualTags.tags
                    end, V.list(V.name)),
                    components = V.field(a, "components", V.list(describeComponent)),
                }
                for _, field in ipairs({
                    "partsValues",
                    "partsOverrides",
                    "resolvedDependencies",
                    "looseDependencies",
                }) do
                    def[field .. "Count"] = V.field(a, field, count)
                end
                def.compiledData = V.field(a, "compiledData", function(raw)
                    return { exposedType = type(raw) }
                end)
                return def
            end)
        )
        return result
    end

    return C
end
