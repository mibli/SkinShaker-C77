-- One-shot SkinShaker catalogue construction. Factory aliases are the only
-- discovery link; IronFixer receives ordinary preview ItemIDs as before.
local Catalogue = {}
local FACTORY = "base\\gameplay\\factories\\items\\weapons\\weapons_appearances.csv"
local MANIFEST = "SkinShaker.weaponLookNames"
local FAMILIES = "SkinShaker.weaponFamilies"

local function sorted(t)
    local out = {}
    for k in pairs(t) do
        out[#out + 1] = k
    end
    table.sort(out)
    return out
end
local function encode(s)
    return (s:gsub("[^%w_]", function(c)
        return string.format("%%%02X", c:byte())
    end))
end
local function idkey(id)
    if not id then
        return ""
    end
    return tostring(id.hash) .. ":" .. tostring(id.length)
end

function Catalogue.new(core, log, ports)
    ports = ports or {}
    local db = ports.db or TweakDB
    local nativeKeys
    local known = ports.known
        or function(id)
            if not nativeKeys then
                nativeKeys = {}
                for _, k in ipairs(SSNativeWeapons.Keys()) do
                    nativeKeys[tonumber(k)] = true
                end
            end
            return nativeKeys[tonumber(id.hash) + tonumber(id.length) * 4294967296] == true
        end
    local tid = ports.id or function(s)
        return TweakDBID.new(s)
    end
    local cname = ports.cname
        or function(s)
            CName.add(s)
            return CName.new(s)
        end
    local load = ports.load
        or function(path)
            return Game.GetResourceDepot():LoadResource(ResRef.FromString(path))
        end
    local out, groups, tasks, active, rows, declarations = {}, {}, {}, {}, {}, {}
    local owned = {}
    local state, elapsed, factory, nextTask = "idle", 0, nil, 1
    local pendingRecords, nextRecord = {}, 1
    local summary = { nativeFamilies = 0, declaredFamilies = 0, generated = 0, unavailable = 0 }
    local function warn(s)
        if log then
            log.warn("catalogue", s)
        end
    end
    local function flat(id, field)
        return db:GetFlat(id .. "." .. field)
    end
    local function name(value)
        local s = core.name(value)
        return s == "None" and "" or s
    end
    local function tags(values)
        local result = {}
        for _, v in ipairs(values or {}) do
            local s = name(v)
            if s ~= "" then
                result[s] = true
            end
        end
        return result
    end
    local function preferred(a, b)
        if a.ordinary ~= b.ordinary then
            return a.ordinary
        end
        return a.key < b.key
    end
    local function source(id)
        local provider = name(flat(id, "appearanceResourceName"))
        local entity = name(flat(id, "entityName"))
        local kind = flat(id, "itemType")
        if provider == "" or not kind then
            return nil
        end
        local f = provider .. "|" .. entity .. "|" .. idkey(kind)
        local gameplay = tags(flat(id, "tags"))
        local ordinary = not (
            gameplay.HideInUI
            or gameplay.IgnoreInventory
            or gameplay.HideInBackpackUI
            or gameplay.Quest
            or gameplay.Left_Hand
            or gameplay.CPO
            or gameplay.IconicWeapon
        )
        return {
            id = id,
            key = idkey(id),
            family = f,
            provider = provider,
            entity = entity,
            kind = kind,
            ordinary = ordinary,
            tags = tags(flat(id, "visualTags")),
            appearance = name(flat(id, "appearanceName")),
        }
    end
    local function nativeSources()
        for _, r in ipairs(db:GetRecords("gamedataWeaponItem_Record") or {}) do
            local id = r:GetID()
            if known(id) then
                local s = source(id)
                if s then
                    local g = groups[s.family]
                    if not g then
                        g = { members = {}, source = s, provider = s.provider, scope = "native" }
                        groups[s.family] = g
                    end
                    g.members[#g.members + 1] = s
                    if preferred(s, g.source) then
                        g.source = s
                    end
                end
            end
        end
        for _, g in pairs(groups) do
            table.sort(g.members, function(a, b)
                return a.key < b.key
            end)
        end
    end
    local function declaredFamilies()
        local keys = {}
        for _, key in ipairs(db:GetFlat(FAMILIES) or {}) do
            if type(key) == "string" then
                keys[#keys + 1] = key
            end
        end
        table.sort(keys)
        for _, key in ipairs(keys) do
            if type(key) == "string" and key ~= "" and not declarations[key] then
                declarations[key] = true
                local base = flat(key, "source")
                local id = type(base) == "string" and base ~= "" and tid(base)
                local s = id and db:GetRecord(id) and source(id)
                if s then
                    local provider = name(flat(key, "provider"))
                    if provider == "" then
                        provider = s.provider
                    end
                    local native = known(id) and groups[s.family]
                    local scope = flat(key, "family") or (native and "native" or "exact")
                    if scope == "native" and not native then
                        warn("Unknown native family for " .. key)
                    elseif scope ~= "native" and scope ~= "exact" then
                        warn("Unknown family policy for " .. key)
                    else
                        local selected = tags(flat(key, "appearances"))
                        local g = {
                            source = s,
                            provider = provider,
                            scope = scope,
                            members = native and native.members or { s },
                            declaration = key,
                            selected = selected,
                        }
                        tasks[#tasks + 1] = g
                        summary.declaredFamilies = summary.declaredFamilies + 1
                    end
                else
                    warn("Unavailable source for " .. key)
                end
            end
        end
    end
    -- Score an association using actual application tags, not name suffixes.
    -- When a native exact definition is absent, its tag-group donor supplies
    -- the source record and standard icon. Prefer the most specific match.
    local function matching(g, look, visual)
        local best, score
        for _, s in ipairs(g.members) do
            local count, all = 0, true
            for t in pairs(s.tags) do
                if visual[t] then
                    count = count + 1
                else
                    all = false
                end
            end
            local n = (s.appearance == look and 10000 or 0)
                + (all and count > 0 and 100 + count or 0)
            if n > 0 and (not score or n > score or (n == score and preferred(s, best))) then
                best, score = s, n
            end
        end
        return best or g.source, best ~= nil
    end
    local function recordName(g, look)
        local family = g.scope == "native" and g.source.family or g.source.key
        local provider = g.provider == g.source.provider and "" or "." .. encode(g.provider)
        return "Items.SS_Look."
            .. g.scope
            .. "."
            .. encode(family)
            .. provider
            .. "."
            .. encode(look)
    end
    local function collect(g, resource)
        local seen = {}
        for _, a in ipairs(resource.appearances or {}) do
            local look = name(a.name)
            if
                look ~= ""
                and not seen[look]
                and (not g.selected or not next(g.selected) or g.selected[look])
            then
                seen[look] = true
                local visual = tags(a.visualTags and a.visualTags.tags)
                local donor, matched = matching(g, look, visual)
                local record = recordName(g, look)
                if #record <= 255 then
                    local previous = rows[record]
                    -- A declaration for a native look can provide its label
                    -- without creating a second finish or changing saved identity.
                    if
                        not previous
                        or (
                            g.declaration
                            and (not previous.declaration or g.declaration < previous.declaration)
                        )
                    then
                        local label = g.declaration and flat(g.declaration, "label." .. look)
                        local pack = g.declaration and flat(g.declaration, "skinShakerPack")
                        local icon = g.declaration and flat(g.declaration, "iconPath." .. look)
                        if type(pack) ~= "string" or pack == "" then
                            pack = g.declaration and "PACK" or "native"
                        end
                        if type(icon) ~= "string" then
                            icon = ""
                        end
                        -- For a shared family the actual clone source also expresses
                        -- eligibility and the ordinary native fallback. Exact families
                        -- retain the explicitly declared source.
                        rows[record] = {
                            record = record,
                            source = g.scope == "native" and donor or g.source,
                            donor = donor,
                            look = look,
                            provider = g.provider,
                            visual = matched and donor.tags or visual,
                            scope = g.scope,
                            label = label,
                            declaration = g.declaration,
                            pack = pack,
                            icon = icon,
                        }
                    elseif
                        g.declaration
                        and previous.declaration
                        and g.declaration ~= previous.declaration
                    then
                        warn("Duplicate authored declaration for " .. record)
                    end
                else
                    warn("Generated record name too long for " .. look)
                end
            end
        end
        if g.selected then
            for look in pairs(g.selected) do
                if not seen[look] then
                    warn("Appearance not found: " .. g.provider .. "/" .. look)
                end
            end
        end
    end
    local function materialize(row)
        local record = row.record
        if db:GetRecord(record) and not owned[record] then
            warn("Generated record already exists: " .. record)
            return false
        end
        if not owned[record] then
            if not db:CloneRecord(record, row.donor.id) then
                return false
            end
            owned[record] = true
        end
        local visual = {}
        for _, tag in ipairs(sorted(row.visual)) do
            visual[#visual + 1] = cname(tag)
        end
        local fields = {
            { "appearanceName", cname(row.look) },
            { "appearanceResourceName", cname(row.provider) },
            { "visualTags", visual },
            { "skinShakerSourceID", row.source.id },
            { "skinShakerFamily", row.scope },
            -- Only an authored path overrides the native exact appearance.
            -- Never inherit a clone source path into a generated donor.
            { "iconPath", row.icon },
            { "skinShakerLabel", row.label or row.look:gsub("_", " ") },
            { "skinShakerPack", row.pack },
        }
        -- Use explicit tags only on the private donor; never mutate stock
        -- records, RNG providers or the original inventory ItemID.
        for _, v in ipairs(fields) do
            if db:SetFlat(record .. "." .. v[1], v[2]) == false then
                warn("Cannot set " .. v[1] .. " on " .. record)
                db:DeleteRecord(record)
                owned[record] = nil
                return false
            end
        end
        out[#out + 1] = record
        return true
    end
    local function publish()
        if #out == 0 then
            out[1] = ""
        end -- preserve String array type
        if db:SetFlat(MANIFEST, out) == false then
            warn("Could not publish generated catalogue")
        end
        state = "done"
        factory = nil
        tasks = {}
        active = {}
        rows = {}
        groups = {}
        declarations = {}
        pendingRecords = {}
        if log then
            log.trace(
                "catalogue",
                "generated "
                    .. summary.generated
                    .. " weapon looks / "
                    .. summary.nativeFamilies
                    .. " native families / "
                    .. summary.declaredFamilies
                    .. " declarations"
            )
        end
    end
    local function prepareRecords()
        pendingRecords = sorted(rows)
        nextRecord = 1
        state = "records"
        factory = nil
        tasks = {}
        active = {}
    end
    local function resource(token)
        if not token or token:IsFailed() then
            return "failed"
        end
        if not token:IsLoaded() then
            return "pending"
        end
        local r = token:GetResource()
        return r and "available" or "failed", r
    end
    local self = {}
    function self.start()
        if state ~= "idle" then
            return
        end
        nativeSources()
        for _, key in ipairs(sorted(groups)) do
            tasks[#tasks + 1] = groups[key]
            summary.nativeFamilies = summary.nativeFamilies + 1
        end
        declaredFamilies()
        factory = load(FACTORY)
        state = "factory"
    end
    function self.tick(dt)
        if state == "done" then
            return true
        end
        if state == "idle" then
            self.start()
        end
        elapsed = elapsed + (dt or 0)
        if state == "records" then
            for _ = 1, 16 do
                local record = pendingRecords[nextRecord]
                if not record then
                    publish()
                    return true
                end
                nextRecord = nextRecord + 1
                local ok, created = pcall(materialize, rows[record])
                if ok and created then
                    summary.generated = summary.generated + 1
                else
                    summary.unavailable = summary.unavailable + 1
                    if not ok then
                        warn("Donor creation failed: " .. tostring(created))
                    end
                end
            end
            return false
        end
        if elapsed >= 30 then
            warn("Weapon catalogue startup timed out")
            prepareRecords()
            return false
        end
        if state == "factory" then
            local status, r = resource(factory)
            if status == "pending" then
                return false
            end
            if status ~= "available" then
                warn("Weapon appearance factory unavailable")
                prepareRecords()
                return false
            end
            local cols, paths = {}, {}
            for i, h in ipairs(r.headers or {}) do
                cols[h] = i
            end
            if cols.name and cols.path then
                for _, line in ipairs(r.data or {}) do
                    local alias, path = line[cols.name], line[cols.path]
                    if type(alias) == "string" and type(path) == "string" and path ~= "" then
                        paths[alias] = paths[alias] == nil and path
                            or paths[alias] == path and path
                            or false
                    end
                end
            end
            -- Only request explicitly known family/provider aliases. Share a
            -- single token for groups that refer to the same actual app resource.
            local byPath = {}
            for _, g in ipairs(tasks) do
                local path = paths[g.provider]
                if path then
                    local entry = byPath[path]
                    if not entry then
                        entry = { path = path, groups = {} }
                        byPath[path] = entry
                    end
                    entry.groups[#entry.groups + 1] = g
                else
                    summary.unavailable = summary.unavailable + 1
                    warn("Provider not found in weapon factory: " .. g.provider)
                end
            end
            tasks = {}
            for _, p in ipairs(sorted(byPath)) do
                tasks[#tasks + 1] = byPath[p]
            end
            state = "apps"
            factory = nil
        end
        -- Bounded startup work, no resource tokens or polling after completion.
        for i = #active, 1, -1 do
            local t = active[i]
            local status, r = resource(t.token)
            if status ~= "pending" then
                if status == "available" then
                    for _, g in ipairs(t.groups) do
                        collect(g, r)
                    end
                else
                    summary.unavailable = summary.unavailable + #t.groups
                    warn("Appearance resource unavailable: " .. t.path)
                end
                table.remove(active, i)
            end
        end
        while #active < 8 and nextTask <= #tasks do
            local t = tasks[nextTask]
            nextTask = nextTask + 1
            t.token = load(t.path)
            active[#active + 1] = t
        end
        if #active == 0 and nextTask > #tasks then
            prepareRecords()
        end
        return false
    end
    function self.abort()
        state = "done"
        factory = nil
        tasks = {}
        active = {}
        rows = {}
        groups = {}
        pendingRecords = {}
        pcall(db.SetFlat, db, MANIFEST, #out > 0 and out or { "" })
    end
    function self.status()
        return {
            status = state,
            nativeFamilies = summary.nativeFamilies,
            declaredFamilies = summary.declaredFamilies,
            generated = summary.generated,
            unavailable = summary.unavailable,
            pending = state == "records" and math.max(0, #pendingRecords - nextRecord + 1)
                or #active + math.max(0, #tasks - nextTask + 1),
        }
    end
    function self.done()
        return state == "done"
    end
    return self
end
return Catalogue
