-- IronFixer native donor worker. All persistence, probe selection and optional
-- diagnostics are supplied by the caller; no SkinShaker state is referenced.
return function(iron, model, donorService)
    local Resolver = {}
    local MAX_QUEUE = 32
    local MAX_CACHE = 128

    local name_string = iron.name

    local function isAttachment(component)
        for _, field in ipairs({ "skinning", "parentTransform" }) do
            local ok, binding = pcall(function()
                return name_string(component[field] and component[field].bindName)
            end)
            if ok and (binding == "Scope" or binding == "PowerModule" or binding == "Muzzle") then
                return true
            end
        end
        return false
    end

    local function mesh_key(component)
        local name = name_string(component:GetName())
        if
            isAttachment(component)
            or name == ""
            or name == "None"
            or name:match("^w_att_")
            or name == "AppearanceProxyMesh"
            or name:find("[\t\r\n]")
        then
            return nil
        end
        local ok, hash = pcall(function()
            return component.mesh.hash
        end)
        if not ok or not hash then
            return nil
        end
        local key = iron.hash(hash)
        if not key then
            return nil
        end
        return name .. "\t" .. key
    end

    -- Exactly matching names and resource hashes only; no filename family guesses.
    -- Duplicates with contradictory appearances are deliberately excluded.
    local function snapshot(entity)
        if not entity or not entity:IsAttached() then
            return nil
        end
        local seen, conflicts = {}, {}
        for _, component in ipairs(entity:GetComponents()) do
            local key = mesh_key(component)
            if key then
                local look = name_string(component.meshAppearance)
                if look ~= "" and look ~= "None" and not look:find("[\t\r\n]") then
                    if seen[key] and seen[key] ~= look then
                        conflicts[key] = true
                    end
                    seen[key] = look
                end
            end
        end
        local lines = {}
        for key, look in pairs(seen) do
            if not conflicts[key] then
                lines[#lines + 1] = key .. "\t" .. look
            end
        end
        if #lines == 0 then
            return nil
        end
        table.sort(lines)
        return table.concat(lines, "\n")
    end

    -- Resource replacement must use the same eligibility as its source
    -- snapshot. Preview assemblies can contain non-skinned or attachment-bound
    -- components with the same name/hash; those are not replacement candidates.
    local function geometry_key(component)
        local key = mesh_key(component)
        if not key then
            return nil
        end
        local okBinding, binding = pcall(function()
            return name_string(component.skinning and component.skinning.bindName)
        end)
        local attachedSlot = okBinding
            and (binding == "Scope" or binding == "PowerModule" or binding == "Muzzle")
        local okClass, class = pcall(function()
            return name_string(component:GetClassName())
        end)
        if attachedSlot or not okClass or class ~= "entSkinnedMeshComponent" then
            return nil
        end
        return key, okBinding and binding or nil
    end

    -- CRUID is not a globally unique component instance ID. A preview may
    -- carry the same named, bound mesh under several owning appearance resources.
    -- Group by the shared descriptor; keep each owning resource as a separate
    -- member discriminator rather than requiring identical appearance paths.
    local function geometry_cohort(component)
        local key, binding = geometry_key(component)
        if not key or not binding or binding == "" or binding == "None" then
            return nil
        end
        local okID, id = pcall(function()
            return iron.hash(Game.CRUIDToHash(component.id))
        end)
        local okParent, parent = pcall(function()
            return name_string(component.parentTransform.bindName)
        end)
        local okApp, app = pcall(function()
            return ResRef.GetHash(component.appearancePath)
        end)
        if not okID or not id or not okParent or parent == "" or parent == "None" then
            return nil
        end
        local appKey = okApp and iron.hash(app) or nil
        if not appKey then
            return nil
        end
        return table.concat({ id, binding, parent }, "\t"),
            name_string(component.meshAppearance),
            appKey
    end

    -- Bounded, value-only evidence for skipped replacement candidates.
    local function geometry_candidates(entity, name)
        local result = {}
        for _, c in ipairs(entity:GetComponents()) do
            local ok, n = pcall(function()
                return name_string(c:GetName())
            end)
            if ok and n == name then
                local function read(fn)
                    local success, value = pcall(fn)
                    return success and tostring(value or "?") or "?"
                end
                result[#result + 1] = {
                    hash = read(function()
                        return c.mesh.hash
                    end),
                    class = read(function()
                        return name_string(c:GetClassName())
                    end),
                    binding = read(function()
                        return name_string(c.skinning.bindName)
                    end),
                    cruid = read(function()
                        return Game.CRUIDToHash(c.id)
                    end),
                    parent = read(function()
                        return name_string(c.parentTransform.bindName)
                    end),
                    app = read(function()
                        return ResRef.GetHash(c.appearancePath)
                    end),
                }
                if #result >= 6 then
                    break
                end
            end
        end
        return result
    end

    -- Session-only geometry descriptors, including native uint64 values. The
    -- numeric hash must not be round-tripped through a Lua double.
    local function geometry_snapshot(entity, components, representatives)
        local entries, conflicts, seen = {}, {}, {}
        for _, component in ipairs(components or entity:GetComponents()) do
            local key, binding = geometry_key(component)
            if key then
                local name, hashKey = key:match("^(.-)\t(.+)$")
                local look = name_string(component.meshAppearance)
                if look ~= "" and look ~= "None" then
                    local previous = entries[name]
                    if previous and (previous.hashKey ~= hashKey or previous.look ~= look) then
                        conflicts[name] = true
                    end
                    local list = seen[name] or {}
                    local duplicate = false
                    for _, known in ipairs(list) do
                        if known == component then
                            duplicate = true
                            break
                        end
                    end
                    if not duplicate then
                        list[#list + 1] = component
                    end
                    seen[name] = list
                    local okParent, parent = pcall(function()
                        return name_string(component.parentTransform.bindName)
                    end)
                    local okApp, app = pcall(function()
                        return ResRef.GetHash(component.appearancePath)
                    end)
                    local cohortKey, _, owner = geometry_cohort(component)
                    if previous and previous.cohortKey ~= cohortKey then
                        cohortKey = nil
                    end
                    local owners = previous and previous.cohortOwners or {}
                    if cohortKey and not duplicate then
                        owners[owner] = (owners[owner] or 0) + 1
                    end
                    -- A duplicate descriptor can originate from another appearance
                    -- provider. Keep one representative for both description and capture;
                    -- multiplicity and cohort ownership still account for every instance.
                    if not previous then
                        previous = {
                            name = name,
                            hashKey = hashKey,
                            hash = component.mesh.hash,
                            look = look,
                            skinBind = binding,
                            parentBind = okParent and parent or nil,
                            appearanceHashKey = okApp
                                    and app
                                    and tostring(app):gsub("[Uu][Ll][Ll]$", "")
                                or nil,
                        }
                        entries[name] = previous
                        if representatives then
                            representatives[name] = component
                        end
                    end
                    previous.cohortKey, previous.cohortOwners, previous.count =
                        cohortKey, cohortKey and owners or nil, #list
                end
            end
        end
        for name in pairs(conflicts) do
            entries[name] = nil
            if representatives then
                representatives[name] = nil
            end
        end
        return entries
    end

    local function decode(blob)
        local map = {}
        for line in (blob or ""):gmatch("[^\n]+") do
            local name, hash, look = line:match("^([^\t]+)\t([^\t]+)\t([^\t]+)$")
            if name then
                map[name .. "\t" .. hash] = look
            end
        end
        return map
    end

    -- Project the detached model onto the existing save/reconciliation map.
    -- Geometry retains native uint64 values; no entity or component references
    -- survive this callback (explicitly cloned decal prototypes are separate).
    local function bodyRepresentation(entity)
        local components = entity:GetComponents()
        local members = {}
        for i, component in ipairs(components) do
            if mesh_key(component) then
                members[#members + 1] = i
            end
        end
        local representation = model.represent(components, { { role = "body", members = members } })
        local seen, conflicts = {}, {}
        local function value(field)
            return field and field.status == "available" and field.value or nil
        end
        for _, part in ipairs(representation.parts or {}) do
            for _, member in ipairs(part.components) do
                local name, hash, look =
                    value(member.name), value(member.mesh), value(member.meshAppearance)
                name, look = name and name.label, look and look.label
                if
                    name
                    and hash
                    and look
                    and look ~= ""
                    and look ~= "None"
                    and not look:find("[\t\r\n]")
                then
                    local key = name .. "\t" .. hash
                    if seen[key] and seen[key] ~= look then
                        conflicts[key] = true
                    end
                    seen[key] = look
                end
            end
        end
        local lines = {}
        for key, look in pairs(seen) do
            if not conflicts[key] then
                lines[#lines + 1] = key .. "\t" .. look
            end
        end
        table.sort(lines)
        return #lines > 0 and table.concat(lines, "\n") or nil, components
    end

    function Resolver.new(ports)
        assert(ports and ports.readMap and ports.writeMap, "IronFixer resolver requires map ports")
        local donor = ports.donor or donorService
        local self = {
            queue = {},
            queued = {},
            cache = {},
            cacheCount = 0,
            sequence = 0,
            failed = {},
            installed = false,
            enabled = false,
            blocked = false,
            geometryCache = {},
            geometryOrder = {},
            decalCapture = false,
            decalCache = {},
            recipeCache = {},
            recipeRejections = {},
        }
        local recordIds, inspections = {}, {}
        local pumping, stopping = false, false
        function self.bind_id(key, id)
            if key and key ~= "" and id then
                recordIds[key] = id
            end
        end
        function self.record_id(key)
            return recordIds[key] or TweakDBID.new(key)
        end
        local function report(message, warning)
            if ports.diagnostic then
                pcall(ports.diagnostic, {
                    level = warning and "warn" or "debug",
                    message = message,
                    source = "appearance-resolver",
                })
            end
        end

        function self.get(variant)
            if not variant or variant == "" then
                return nil
            end
            local blob = ports.readMap(self.record_id(variant))
            if not blob or blob == "" then
                return nil
            end
            self.sequence = self.sequence + 1
            local entry = self.cache[variant]
            if not entry or entry.blob ~= blob then
                if not entry then
                    if self.cacheCount >= MAX_CACHE then
                        local oldest, age
                        for k, v in pairs(self.cache) do
                            if not age or v.used < age then
                                oldest, age = k, v.used
                            end
                        end
                        if oldest then
                            self.cache[oldest] = nil
                            self.cacheCount = self.cacheCount - 1
                        end
                    end
                    self.cacheCount = self.cacheCount + 1
                end
                entry = { blob = blob, map = decode(blob) }
                self.cache[variant] = entry
            end
            entry.used = self.sequence
            return entry.map
        end

        local function capture(job, entity)
            local inspect = inspections[job.variant]
            if inspect then
                inspect(entity, job.variant)
                return
            end
            if self.inspectNext then
                local ok, matched = pcall(self.inspectNext, entity, job.variant)
                if not ok then
                    report("component inspection failed: " .. tostring(matched), true)
                end
                if not ok or matched then
                    self.inspectNext = nil
                end
            end
            if not entity:IsAttached() then
                return false
            end
            local blob, components = bodyRepresentation(entity)
            if not blob then
                return false
            end
            local representatives = {}
            local descriptors = geometry_snapshot(entity, components, representatives)
            if not ports.writeMap(self.record_id(job.variant), blob) then
                return false
            end
            if not self.geometryCache[job.variant] then
                if #self.geometryOrder >= MAX_CACHE then
                    local old = table.remove(self.geometryOrder, 1)
                    self.geometryCache[old], self.decalCache[old], self.recipeCache[old], self.recipeRejections[old] =
                        nil, nil, nil, nil
                end
                self.geometryOrder[#self.geometryOrder + 1] = job.variant
            end
            self.geometryCache[job.variant] = descriptors
            if self.decalCapture and ports.captureDecals then
                local ok, captured, recipes, rejections =
                    pcall(ports.captureDecals, descriptors, representatives)
                if ok then
                    self.decalCache[job.variant], self.recipeCache[job.variant], self.recipeRejections[job.variant] =
                        captured, recipes, rejections
                else
                    report("decal capture failed: " .. tostring(captured), true)
                end
            end
            report("resolved " .. job.variant)
        end

        local pump
        local function complete(job, status, detail)
            if self.active ~= job then
                return
            end
            self.active = nil
            self.queued[job.variant] = nil
            local inspection = inspections[job.variant]
            if inspection then
                inspections[job.variant], recordIds[job.variant] = nil, nil
            elseif status ~= "completed" and not stopping then
                self.failed[job.variant] = true
                if status == "aborted" and tostring(detail):find("session-ended", 1, true) then
                    self.queue, self.queued = {}, {}
                    for key in pairs(inspections) do
                        recordIds[key] = nil
                    end
                    inspections = {}
                end
            end
            if status == "cleanup-failed" then
                self.blocked = true
            end
            if status ~= "completed" then
                report(
                    "donor " .. job.variant .. ": " .. status .. " " .. tostring(detail or ""),
                    true
                )
            end
            if status == "completed" and not inspection and self.onResolved and not stopping then
                pcall(self.onResolved, job.variant)
            end
        end

        pump = function()
            if
                pumping
                or stopping
                or not self.installed
                or not self.enabled
                or self.blocked
                or self.active
                or #self.queue == 0
            then
                return
            end
            local status = donor.status()
            if status.active or status.closing or not ports.inventoryHost() then
                return
            end
            pumping = true
            while #self.queue > 0 and not self.active and self.enabled and not self.blocked do
                local variant = self.queue[1]
                local job = { variant = variant, inspection = inspections[variant] ~= nil }
                self.active = job
                table.remove(self.queue, 1)
                local ok, accepted, reason = pcall(function()
                    local id = self.record_id(variant)
                    if not TweakDB:GetRecord(id) then
                        return false, "variant-record-missing"
                    end
                    return donor.request(ItemID.FromTDBID(id), function(entity)
                        return capture(job, entity)
                    end, function(status, detail)
                        complete(job, status, detail)
                    end)
                end)
                if not ok or not accepted then
                    if self.active == job then
                        self.active = nil
                        if
                            ok
                            and (
                                reason == "donor-busy"
                                or reason == "donor-host-or-identity-unavailable"
                            )
                        then
                            table.insert(self.queue, 1, variant)
                            break
                        end
                        self.queued[variant] = nil
                        self.failed[variant] = true
                        if inspections[variant] then
                            inspections[variant], recordIds[variant] = nil, nil
                        end
                        report(
                            "donor request failed: " .. tostring(ok and reason or accepted),
                            true
                        )
                    end
                end
                local state = donor.status()
                if state.active or state.closing or not ports.inventoryHost() then
                    break
                end
            end
            pumping = false
        end

        function self.install_hooks()
            if self.installed then
                return true
            end
            if not donor or not model then
                return false
            end
            if not donor.install() then
                return false
            end
            donor.onIdle(pump)
            ports.observeHost(function(host)
                if host then
                    pump()
                elseif self.active then
                    stopping = true
                    local job = self.active
                    donor.cancel()
                    stopping = false
                    if not self.queued[job.variant] and not job.inspection then
                        self.queue[#self.queue + 1] = job.variant
                        self.queued[job.variant] = true
                    end
                end
            end)
            self.installed = true
            return true
        end

        function self.enable(value)
            self.enabled = value == true
            if not self.enabled then
                self.shutdown()
            else
                pump()
            end
            return self.enabled and self.installed and not self.blocked
        end

        function self.request(variant, retry)
            if not variant or variant == "" or self.queued[variant] then
                return
            end
            if self.get(variant) and (not self.decalCapture or self.decalCache[variant]) then
                return
            end
            if retry then
                self.failed[variant] = nil
            end
            if self.failed[variant] or #self.queue >= MAX_QUEUE then
                return
            end
            self.queue[#self.queue + 1] = variant
            self.queued[variant] = true
            pump()
        end

        function self.requestInspection(key, id, callback)
            if
                not self.installed
                or not self.enabled
                or self.blocked
                or self.active
                or #self.queue > 0
                or self.queued[key]
                or not ports.inventoryHost()
                or donor.status().active
                or donor.status().closing
            then
                return false
            end
            recordIds[key], inspections[key] = id, callback
            self.queue[#self.queue + 1], self.queued[key] = key, true
            pump()
            return true
        end

        function self.shutdown()
            stopping = true
            if self.active then
                donor.cancel()
            end
            self.active = nil
            self.queue, self.queued, self.failed = {}, {}, {}
            for key in pairs(inspections) do
                recordIds[key] = nil
            end
            inspections = {}
            stopping = false
        end

        function self.enable_decal_capture(value)
            self.decalCapture = value == true and ports.captureDecals ~= nil
            if not self.decalCapture then
                self.decalCache, self.recipeCache, self.recipeRejections = {}, {}, {}
            end
            return self.decalCapture
        end
        self.decal_prototypes = function(variant)
            return self.decalCache[variant]
        end
        function self.geometry(variant)
            if not self.get(variant) then
                return nil
            end
            local saved = ports.readGeometry and ports.readGeometry(self.record_id(variant))
            if saved then
                return saved
            end
            return self.geometryCache[variant]
        end
        self.saved_recipes = function(variant)
            return self.recipeCache[variant]
        end
        self.recipe_rejection = function(variant, name)
            local rejected = self.recipeRejections[variant]
            return rejected and rejected[name]
        end
        function self.reset_session()
            self.shutdown()
            self.cache, self.cacheCount, self.geometryCache, self.geometryOrder = {}, 0, {}, {}
            self.decalCache, self.recipeCache, self.recipeRejections = {}, {}, {}
            recordIds = {}
        end
        self.geometry_snapshot = geometry_snapshot
        self.mesh_key = mesh_key
        self.geometry_key = geometry_key
        self.geometry_cohort = geometry_cohort
        self.geometry_candidates = geometry_candidates
        return self
    end

    Resolver.snapshot = snapshot
    Resolver.mesh_key = mesh_key
    Resolver.geometry_key = geometry_key
    Resolver.decode = decode
    return Resolver
end
