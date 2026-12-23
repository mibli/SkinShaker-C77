-- Stateless runtime material registration. The caller supplies and retains
-- the mesh and standalone material tokens; no entity or token is cached here.
return function(Iron)
    local Materials = {}

    local function cnameKey(value)
        local lo, hi = tostring(value):match("hash_lo%s*=%s*0x(%x+),%s*hash_hi%s*=%s*0x(%x+)")
        if not lo or (lo:match("^0+$") and hi:match("^0+$")) then
            return nil
        end
        return hi:lower() .. lo:lower()
    end

    local native = {
        name = function(s)
            return CName.new(s)
        end,
        key = cnameKey,
        pathHash = function(resource)
            return ResRef.GetHash(resource.path)
        end,
        isMaterial = function(resource)
            return resource:IsA(CName.new("IMaterial"))
        end,
        ensure = function(mesh, hash)
            return IronFixerMaterialRefs.Ensure(mesh, hash)
        end,
        hashAt = function(mesh, index)
            return IronFixerMaterialRefs.HashAt(mesh, index)
        end,
        entry = function()
            return NewObject("CMeshMaterialEntry")
        end,
        appearance = function()
            return NewObject("meshMeshAppearance")
        end,
        setMesh = function(app, mesh)
            meshMeshAppearance.SetMesh(app, mesh)
        end,
    }

    local function findNamed(list, key, ports)
        local found, index
        for i, object in ipairs(list) do
            if ports.key(object.name) == key then
                if found then
                    return nil, nil, true
                end
                found, index = object, i
            end
        end
        return found, index, false
    end

    local function report(status, fields)
        fields = fields or {}
        fields.status = status
        fields.ok = status == "registered" or status == "reused"
        return fields
    end

    -- Replacements: array of {chunk=1-based index, hash=native uint64,
    -- token=loaded standalone IMaterial ResourceToken}. No token is retained
    -- by the library; caller must keep resources alive while their entries
    -- can be used. No existing named appearance or material path is mutated.
    local function prepare(mesh, baseName, replacements, ports)
        local meshHash = mesh and Iron.hash(ports.pathHash(mesh))
        if
            not meshHash
            or type(replacements) ~= "table"
            or #replacements == 0
            or #replacements > 16
        then
            return report("invalid-recipe")
        end
        local baseKey = ports.key(type(baseName) == "string" and ports.name(baseName) or baseName)
        if not baseKey then
            return report("invalid-base")
        end
        local appearances = mesh.appearances
        local base, _, ambiguous = findNamed(appearances, baseKey, ports)
        if not base or ambiguous then
            return report("invalid-base")
        end
        local chunks, ordered, seen, byHash = {}, {}, {}, {}
        for i, value in ipairs(base.chunkMaterials) do
            chunks[i] = value
        end
        for _, binding in ipairs(replacements) do
            local index, hash = binding.chunk, Iron.hash(binding.hash)
            if
                not hash
                or type(index) ~= "number"
                or index % 1 ~= 0
                or index < 1
                or index > #chunks
                or seen[index]
                or not binding.token
            then
                return report("invalid-binding")
            end
            if binding.token:IsFailed() then
                return report("material-failed", { hash = hash })
            end
            if not binding.token:IsLoaded() then
                return report("material-pending", { hash = hash })
            end
            local resource = binding.token:GetResource()
            if
                not resource
                or not ports.isMaterial(resource)
                or Iron.hash(ports.pathHash(resource)) ~= hash
            then
                return report("invalid-material", { hash = hash })
            end
            if not byHash[hash] then
                local name = ports.name("ironfixer_material_v1_" .. hash)
                local key = ports.key(name)
                if not key then
                    return report("invalid-name")
                end
                byHash[hash] =
                    { raw = binding.hash, hash = hash, resource = resource, name = name, key = key }
            end
            seen[index] = true
            chunks[index] = byHash[hash].name
            ordered[#ordered + 1] = { chunk = index, hash = hash }
        end
        table.sort(ordered, function(a, b)
            return a.chunk < b.chunk
        end)
        local parts = { "ironfixer_appearance_v1", baseKey }
        for _, binding in ipairs(ordered) do
            parts[#parts + 1] = tostring(binding.chunk) .. "_" .. binding.hash
        end
        local name = ports.name(table.concat(parts, "_"))
        local key = ports.key(name)
        if not key then
            return report("invalid-name")
        end
        local existing, _, duplicate = findNamed(appearances, key, ports)
        if duplicate then
            return report("appearance-conflict")
        end
        if existing then
            local actual = existing.chunkMaterials
            if #actual ~= #chunks then
                return report("appearance-conflict")
            end
            for i, chunk in ipairs(chunks) do
                if ports.key(actual[i]) ~= ports.key(chunk) then
                    return report("appearance-conflict")
                end
            end
        end

        local entries, changed = mesh.materialEntries, false
        -- Preflight existing names. Only bind a missing weak reference to the
        -- exact same resource; never repurpose an occupied private name.
        for _, material in pairs(byHash) do
            local entry, index, conflict = findNamed(entries, material.key, ports)
            if conflict then
                return report("material-conflict")
            end
            if entry then
                if
                    entry.isLocalInstance
                    or Iron.hash(ports.hashAt(mesh, entry.index)) ~= material.hash
                then
                    return report("material-conflict")
                end
                material.entry, material.position = entry, index
            end
        end
        for _, material in pairs(byHash) do
            local entry = material.entry
            if not entry then
                local index = ports.ensure(mesh, material.raw)
                if
                    type(index) ~= "number"
                    or index < 0
                    or index > 65535
                    or Iron.hash(ports.hashAt(mesh, index)) ~= material.hash
                then
                    return report("external-reference-rejected", { hash = material.hash })
                end
                entry = ports.entry()
                entry.name, entry.index, entry.isLocalInstance = material.name, index, false
                entry.material = material.resource
                entries[#entries + 1], changed = entry, true
            elseif not entry.material then
                entry.material = material.resource
                entries[material.position], changed = entry, true
            end
        end
        if changed then
            mesh.materialEntries = entries
        end
        -- CET writes can silently fail. Verify names, indices and bound handles
        -- before publishing any appearance that might depend on them.
        local published = mesh.materialEntries
        for _, material in pairs(byHash) do
            local entry, _, conflict = findNamed(published, material.key, ports)
            if
                conflict
                or not entry
                or entry.isLocalInstance
                or not entry.material
                or Iron.hash(ports.hashAt(mesh, entry.index)) ~= material.hash
            then
                return report("material-publication-rejected", { hash = material.hash })
            end
        end
        if not existing then
            local app = ports.appearance()
            app.name, app.chunkMaterials = name, chunks
            if base.tags then
                app.tags = base.tags
            end
            ports.setMesh(app, mesh)
            appearances[#appearances + 1] = app
            mesh.appearances = appearances
            local actual, _, conflict = findNamed(mesh.appearances, key, ports)
            if conflict or not actual or #actual.chunkMaterials ~= #chunks then
                return report("appearance-publication-rejected")
            end
            for i, chunk in ipairs(chunks) do
                if ports.key(actual.chunkMaterials[i]) ~= ports.key(chunk) then
                    return report("appearance-publication-rejected")
                end
            end
        end
        return report(
            existing and "reused" or "registered",
            { meshHash = meshHash, appearance = name, appearanceKey = key }
        )
    end

    function Materials.prepare(mesh, baseName, replacements, ports)
        local ok, result = pcall(prepare, mesh, baseName, replacements, ports or native)
        if not ok then
            return report("exception", { error = tostring(result) })
        end
        return result
    end

    -- Explicit application only. Compare native CName keys (generated names
    -- may not resolve as text in CET), and reject a different target mesh.
    function Materials.apply(component, prepared, ports)
        ports = ports or native
        if not prepared or not prepared.ok then
            return "invalid-recipe"
        end
        local ok, result = pcall(function()
            if Iron.hash(component.mesh.hash) ~= prepared.meshHash then
                return "wrong-mesh"
            end
            if ports.key(component.meshAppearance) == prepared.appearanceKey then
                return "unchanged"
            end
            return component:ChangeAppearance(prepared.appearance, true) == true and "changed"
                or "change-rejected"
        end)
        return ok and result or "change-rejected"
    end
    return Materials
end
