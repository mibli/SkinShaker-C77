-- SkinShaker's exact-item ownership, persistence, refresh and fallback policy.
return function(Library)
    local Decals = {}
    local name_of, hash_of = Library.nameOf, Library.hashOf

    function Decals.new(resolver, runtime, utils, geometry, logger)
        local function log(s, warning)
            if logger then
                if warning then
                    logger.warn("assembly", s)
                else
                    logger.trace("assembly", s)
                end
            else
                print("[SkinShaker] Decals: " .. s)
            end
        end
        local active, pending, enabled, elapsed = nil, nil, false, 0
        local resume, prewarmDone = false, false
        local probeKey -- explicit opt-in isolation from the normal visibility worker
        local equipSignature, equipSeen, equipStable, equipPolls, equipPruned
        local pendingJobs, pendingSequence = {}, 0
        local remaining = 0
        local savedRefresh = {} -- one cache-only retry per item, then menu fallback
        -- Remember injected resources by exact inventory instance, not transient
        -- entity ID. The engine can move/re-enable cached components on redraw.
        local owned, ownedCount = {}, 0
        local compositionHidden = {}
        local function entity_key(w)
            return tostring(w:GetEntityID().hash) .. ":" .. utils.item_instance_key(w:GetItemID())
        end
        local function decal_key(name, hash)
            return name .. "\t" .. hash
        end
        local function ownership(key, create)
            if not owned[key] and create and ownedCount < 128 then
                owned[key] = {}
                ownedCount = ownedCount + 1
            end
            return owned[key]
        end
        local saved_state -- defined below
        local function byte_array(str)
            local result = {}
            for i = 1, #str do
                result[i] = string.byte(str, i)
            end
            return result
        end
        local function recipe_name(r)
            if r.nameBytes and #r.nameBytes > 0 and #r.nameBytes <= 512 then
                local chars = {}
                for _, b in ipairs(r.nameBytes) do
                    chars[#chars + 1] = string.char(b)
                end
                return table.concat(chars)
            end
            if type(r.componentName) == "string" then
                return r.componentName
            end
            return tostring(r.componentName):match("%[%[%s*(.-)%s*%-%-%]%]")
                or r.componentName.value
        end
        local function original_id(w)
            return runtime.previewOriginalID and runtime.previewOriginalID(w) or w:GetItemID()
        end
        local function want(w, name, hash, compositionReady)
            local id = original_id(w)
            local entry = active
                and active.key == utils.item_instance_key(id)
                and active.expected[name]
            if entry and entry.hashKey == hash then
                return true
            end
            local sys = enabled and saved_state and saved_state()
            local finish = sys
                and sys.IsSavedAssembly
                and sys:IsSavedAssembly(id)
                and sys:SavedFinish(id)
            if finish then
                for _, r in ipairs(finish.decals) do
                    if
                        recipe_name(r) == name
                        and tostring(r.meshHash):gsub("[Uu][Ll][Ll]$", "") == hash
                    then
                        return not finish.composition or compositionReady == true
                    end
                end
            end
            return false
        end
        local visibility = Library.visibility
        local function compositionToggle(c, desired)
            if not visibility(c, desired) then
                return false
            end
            local ok, actual = pcall(function()
                return c:IsEnabled()
            end)
            return ok and actual == desired
        end
        local function index_components(w)
            local indexed = {}
            for _, c in ipairs(w:GetComponents()) do
                local key = decal_key(name_of(c), hash_of(c))
                local list = indexed[key] or {}
                local duplicate = false
                for _, other in ipairs(list) do
                    if other == c then
                        duplicate = true
                        break
                    end
                end
                if not duplicate then
                    list[#list + 1] = c
                end
                indexed[key] = list
            end
            return indexed
        end
        local function composition_components(finish, indexed)
            local desired, targets, observed = {}, {}, 0
            if finish then
                for _, r in ipairs(finish.decals) do
                    local k =
                        decal_key(recipe_name(r), tostring(r.meshHash):gsub("[Uu][Ll][Ll]$", ""))
                    local matched = false
                    for _, c in ipairs(indexed[k] or {}) do
                        if
                            Library.componentIdentity(c).id
                            == tostring(r.componentHash):gsub("[Uu][Ll][Ll]$", "")
                        then
                            matched = true
                            targets[#targets + 1] = c
                        end
                    end
                    if matched then
                        observed = observed + 1
                    end
                end
                for _, r in ipairs(finish.hidden or {}) do
                    desired[decal_key(
                        recipe_name(r),
                        tostring(r.meshHash):gsub("[Uu][Ll][Ll]$", "")
                    )] =
                        true
                end
            end
            return desired, targets, observed
        end
        -- Only the actual selected inventory instance may activate the full set.
        -- Keep original visibility values by transient entity identity for reset;
        -- no component handles survive a call. A partial set never hides the body.
        local function reconcile_composition(w, finish)
            local entity = entity_key(w)
            local previous = compositionHidden[entity]
            local indexed = index_components(w)
            local desired, targets, observed = composition_components(finish, indexed)
            local ready = finish
                and finish.composition == true
                and #finish.decals > 0
                and observed == #finish.decals
            if not ready then
                desired = {}
            end
            if previous then
                for key, states in pairs(previous) do
                    if not desired[key] then
                        for i, c in ipairs(indexed[key] or {}) do
                            if states[i] ~= nil then
                                compositionToggle(c, states[i])
                            end
                        end
                        previous[key] = nil
                    end
                end
                if not next(previous) then
                    compositionHidden[entity] = nil
                    previous = nil
                end
            end
            if not ready then
                return false
            end
            if not previous and next(desired) then
                local n = 0
                for _ in pairs(compositionHidden) do
                    n = n + 1
                end
                if n >= 128 then
                    return false
                end
            end
            -- All target components are attached before suppressing original geometry.
            -- If a toggle refuses, the original stays (or is restored) visible.
            local enabled = {}
            for _, c in ipairs(targets) do
                if not compositionToggle(c, true) then
                    for _, other in ipairs(enabled) do
                        compositionToggle(other, false)
                    end
                    for key, states in pairs(previous or {}) do
                        for i, other in ipairs(indexed[key] or {}) do
                            if states[i] ~= nil then
                                compositionToggle(other, states[i])
                            end
                        end
                    end
                    compositionHidden[entity] = nil
                    return false
                end
                enabled[#enabled + 1] = c
            end
            if not previous then
                previous = {}
                if next(desired) then
                    compositionHidden[entity] = previous
                end
            end
            for key in pairs(desired) do
                local states = previous[key] or {}
                previous[key] = states
                for i, c in ipairs(indexed[key] or {}) do
                    if states[i] == nil then
                        local ok, value = pcall(function()
                            return c:IsEnabled()
                        end)
                        states[i] = not ok or value ~= false
                    end
                    if not compositionToggle(c, false) then
                        for original, originalStates in pairs(previous) do
                            for j, other in ipairs(indexed[original] or {}) do
                                if originalStates[j] ~= nil then
                                    compositionToggle(other, originalStates[j])
                                end
                            end
                        end
                        for _, other in ipairs(enabled) do
                            compositionToggle(other, false)
                        end
                        compositionHidden[entity] = nil
                        return false
                    end
                end
            end
            return true
        end
        local function reconcile_visibility(w)
            if not w or not w:IsAttached() then
                return
            end
            local key = utils.item_instance_key(w:GetItemID())
            if probeKey and probeKey == key then
                return
            end
            local id = original_id(w)
            local sys = enabled and saved_state and saved_state()
            local finish = sys
                and sys.IsSavedAssembly
                and sys:IsSavedAssembly(id)
                and sys:SavedFinish(id)
            local ready = false
            if (finish and finish.composition) or compositionHidden[entity_key(w)] then
                ready = reconcile_composition(w, finish)
            end
            local entries = ownership(key, false) or ownership(utils.item_instance_key(id), false)
            if not entries then
                return
            end
            for _, c in ipairs(w:GetComponents()) do
                local name, hash = name_of(c), hash_of(c)
                local entry = entries[decal_key(name, hash)]
                if entry then
                    local desired = want(w, name, hash, ready)
                    local changed = entry.lastWanted ~= desired
                    if visibility(c, desired) then
                        entry.lastWanted = desired
                        if changed and desired then
                            log(
                                "re-enabled cached "
                                    .. name
                                    .. " | entity "
                                    .. tostring(w:GetEntityID().hash)
                            )
                        end
                    end
                end
            end
        end
        local function service()
            local container = Game.GetScriptableServiceContainer()
            return container and container:GetService(CName.new("SSWeaponDecalAssembler"))
        end
        local function drawn()
            local player = Game.GetPlayer()
            return player and player:GetWeaponRight()
        end
        local function discard_pending(job)
            if job and pendingJobs[job.key] == job then
                pendingJobs[job.key] = nil
            end
            if pending == job then
                pending = nil
            end
        end
        local function clear(all)
            probeKey = nil
            if all then
                pending = nil
                pendingJobs = {}
            end
            resume = false
            local sys = service()
            if sys then
                sys:Clear()
            end
            if active then
                active = nil
                reconcile_visibility(drawn())
                if runtime.preview then
                    reconcile_visibility(runtime.preview())
                end
                log("disarmed; owned decals remain hidden on subsequent draws")
            end
        end
        local self = {}
        -- Read the held item and its selected finish on demand. No last-event
        -- cache: an offhand donor or preview must never report on this weapon.
        function self.composition_status()
            local w = drawn()
            if not w or not w:IsAttached() then
                return { status = "no-held-weapon" }
            end
            local id = original_id(w)
            local key = utils.item_instance_key(id)
            local variant = runtime.current(id)
            local result = { entity = entity_key(w), item = key, variant = variant }
            if not variant or variant == "" then
                result.status = compositionHidden[result.entity] and "restoring" or "original"
                return result
            end
            if active and active.key == key and active.variant == variant then
                result.status = "clone-fallback"
                return result
            end
            local sys = saved_state()
            local finish = sys and sys.SavedFinish and sys:SavedFinish(id)
            if finish and #finish.decals > 0 then
                local indexed = index_components(w)
                local desired, targets, observed = composition_components(finish, indexed)
                result.expected, result.observed, result.hidden = #finish.decals, observed, 0
                local visible, sourceVisible = 0, 0
                for _, c in ipairs(targets) do
                    if c:IsEnabled() then
                        visible = visible + 1
                    end
                end
                for k in pairs(desired) do
                    for _, c in ipairs(indexed[k] or {}) do
                        if c:IsEnabled() then
                            sourceVisible = sourceVisible + 1
                        else
                            result.hidden = result.hidden + 1
                        end
                    end
                end
                result.sourceExpected, result.sourceVisible, result.targetVisible =
                    #(finish.hidden or {}), sourceVisible, visible
                result.status = observed < result.expected and "awaiting-components"
                    or (
                        (visible < #targets or sourceVisible > 0) and "awaiting-visibility"
                        or "applied"
                    )
                return result
            end
            local job = pendingJobs[key]
            if job and job.variant == variant then
                result.status = "pending"
                return result
            end
            local target = resolver.geometry(variant)
            if not target then
                result.status = "unresolved"
                return result
            end
            local source = {}
            for n, e in pairs(resolver.geometry_snapshot(w)) do
                source[n] = e
            end
            source = self.filterSource(w, source)
            local recipes = resolver.saved_recipes and resolver.saved_recipes(variant)
            local prototypes = resolver.decal_prototypes and resolver.decal_prototypes(variant)
            local plan, hidden, reason = Library.plan(source, target, recipes, geometry, prototypes)
            result.status = not plan and "plan-not-applicable"
                or (#plan == 0 and "no-additions" or "planned")
            result.reason = reason
            if plan then
                result.expected, result.sourceExpected = #plan, #(hidden or {})
            end
            return result
        end
        function self.invalidate()
            remaining = 4
            if pending then
                pending.outsideWait = 0
            end
        end
        function self.cancelDispatch()
            remaining = 0
            pending = nil
        end
        function self.enable(value)
            probeKey = nil
            enabled = value == true
            resolver.enable_decal_capture(enabled)
            if not enabled then
                clear(true)
                local sys = saved_state and saved_state()
                if sys and sys.StopSavedAssembly then
                    sys:StopSavedAssembly()
                end
                reconcile_visibility(drawn())
                if runtime.preview then
                    reconcile_visibility(runtime.preview())
                end
            else
                resume = true
                prewarmDone = false
                self.invalidate()
            end
            return enabled
        end
        function self.isolateProbe(id)
            if enabled then
                return false
            end
            local key = utils.item_instance_key(id)
            if not key or key == "" then
                return false
            end
            probeKey = key
            return true
        end
        saved_state = function()
            local container = Game.GetScriptableSystemsContainer
                and Game.GetScriptableSystemsContainer()
            return container and container:Get("SSRuntimeWeaponSystem")
        end
        local function save_recipe(id, variant, source, target, plan, nativeOnly, hidden)
            if not runtime.equippedIDs or not resolver.saved_recipes then
                return false
            end
            local ids, sys = runtime.equippedIDs(), saved_state()
            if not ids or not sys or not sys.StoreEquippedFinish then
                return false
            end
            local equipped = false
            for _, equippedID in ipairs(ids) do
                if utils.item_instance_key(equippedID) == utils.item_instance_key(id) then
                    equipped = true
                end
            end
            if not equipped then
                return false
            end
            local recipes = resolver.saved_recipes(variant)
            if not recipes then
                return false
            end
            local variantID = resolver.record_id(variant)
            local map = sys:ResolvedMap(variantID)
            if not map or map == "" then
                return false
            end
            local unsupported = false
            for _, e in ipairs(plan) do
                if not recipes[e.name] then
                    local reason = resolver.recipe_rejection
                            and resolver.recipe_rejection(variant, e.name)
                        or "no captured recipe"
                    log(
                        "reconstruction recipe unsupported for "
                            .. e.name
                            .. " ("
                            .. reason
                            .. "); using preview fallback"
                    )
                    unsupported = true
                end
            end
            if unsupported then
                return false
            end
            local rows, additions = {}, {}
            for name, e in pairs(target) do
                local row = NewObject("SSStoredWeaponMesh")
                row.componentName, row.meshHash, row.meshLook =
                    CName.new(name), e.hash, CName.new(e.look)
                row.nameBytes, row.lookBytes = byte_array(name), byte_array(e.look)
                rows[#rows + 1] = row
            end
            for _, e in ipairs(plan) do
                local r = recipes[e.name]
                local marker = e.nativeMarker
                if not marker then
                    log("no safe extraction marker for " .. e.name .. "; using preview fallback")
                    return false
                end
                -- Independent descriptor per exact item; don't mutate the cached recipe.
                local copy = NewObject("SSStoredWeaponDecal")
                for _, field in ipairs({
                    "componentName",
                    "meshHash",
                    "meshLook",
                    "componentHash",
                    "appearanceHash",
                    "appearanceName",
                    "chunkMask",
                    "skinBind",
                    "parentBind",
                }) do
                    copy[field] = r[field]
                end
                copy.alwaysVisible = r.alwaysVisible == true
                copy.marker = CName.new(marker)
                copy.nameBytes = byte_array(e.name)
                additions[#additions + 1] = copy
            end
            local finish = NewObject("SSStoredWeaponFinish")
            finish.version, finish.item, finish.variant, finish.mapBytes =
                1, id, variantID, byte_array(map)
            finish.geometry, finish.decals = rows, additions
            if hidden then
                local originals = {}
                for _, e in ipairs(hidden) do
                    local row = NewObject("SSStoredWeaponMesh")
                    row.componentName, row.meshHash, row.meshLook =
                        CName.new(e.name), e.hash, CName.new(e.look)
                    row.nameBytes, row.lookBytes = byte_array(e.name), byte_array(e.look)
                    originals[#originals + 1] = row
                end
                finish.composition, finish.hidden = true, originals
            end
            -- A gameplay preparation must not prune a loadout that is still
            -- settling. The stable inventory lifecycle will clear stale snapshots.
            if not nativeOnly then
                sys:PruneEquippedFinishes(ids)
            end
            if sys:StoreEquippedFinish(finish) then
                log(
                    "saved equipped reconstruction | "
                        .. #rows
                        .. " meshes | "
                        .. #additions
                        .. " decals"
                )
                return true
            end
            return false
        end
        local function adopt_saved(w)
            if not w or not w:IsAttached() then
                return
            end
            local id = original_id(w)
            local sys = saved_state()
            local finish = sys
                and sys.IsSavedAssembly
                and sys:IsSavedAssembly(id)
                and sys:SavedFinish(id)
            if not finish then
                return
            end
            for _, r in ipairs(finish.decals) do
                local name, hash = recipe_name(r), tostring(r.meshHash):gsub("[Uu][Ll][Ll]$", "")
                for _, c in ipairs(w:GetComponents()) do
                    if name_of(c) == name and hash_of(c) == hash then
                        local identity = Library.componentIdentity(c)
                        if
                            identity.id
                            and identity.id
                                == tostring(r.componentHash):gsub("[Uu][Ll][Ll]$", "")
                        then
                            local entries = ownership(utils.item_instance_key(w:GetItemID()), true)
                            if entries then
                                entries[decal_key(name, hash)] = entries[decal_key(name, hash)]
                                    or {}
                            end
                        end
                    end
                end
            end
        end
        local function saved_complete(w, id)
            local sys = saved_state()
            if not sys or not sys.IsSavedAssembly or not sys:IsSavedAssembly(id) then
                return false
            end
            local finish = sys:SavedFinish(id)
            if not finish then
                return false
            end
            local found = {}
            for _, c in ipairs(w:GetComponents()) do
                local identity = Library.componentIdentity(c)
                if found[identity.name] ~= nil then
                    found[identity.name] = false
                else
                    found[identity.name] = identity
                end
            end
            for _, r in ipairs(finish.decals) do
                local n = recipe_name(r)
                if
                    not found[n]
                    or found[n].hash ~= tostring(r.meshHash):gsub("[Uu][Ll][Ll]$", "")
                    or found[n].id ~= tostring(r.componentHash):gsub("[Uu][Ll][Ll]$", "")
                then
                    return false
                end
            end
            return true
        end
        local function arm_clone(id, variant, plan, prototypes)
            local key = utils.item_instance_key(id)
            -- Ordinary additive meshes are native-only, never sent through clone
            -- fallback (including a native token timeout).
            local eligibility = Library.cloneEligibility(plan, prototypes)
            if not eligibility.ok then
                if eligibility.status == "native-only" then
                    log("native-only addition cannot use legacy clone: " .. eligibility.name)
                else
                    log("too many additions; refusing experimental assembly")
                end
                return false
            end
            if not ownership(key, true) then
                log("session decal ownership limit reached")
                return false
            end
            if active then
                if active.key == key and active.variant == variant then
                    log("already armed for this item")
                    return active.count, active.expected
                end
                clear()
            end
            local sys = service()
            local armed = Library.armClone(
                sys,
                id,
                resolver.record_id and resolver.record_id(variant) or TweakDBID.new(variant),
                plan,
                prototypes
            )
            if not armed.ok then
                if armed.cleanupFailed then
                    log("assembly bridge cleanup failed", true)
                end
                if armed.status == "prototype-refused" then
                    log("prototype refused: " .. tostring(armed.name))
                else
                    log("assembly bridge refused item")
                end
                return false
            end
            local expected = {}
            for _, entry in ipairs(plan) do
                expected[entry.name] = entry
            end
            active = {
                id = id,
                key = key,
                variant = variant,
                expected = expected,
                count = #plan,
                polls = {},
                pollClock = 0,
            }
            log("armed " .. #plan .. " decal(s); cached components can be re-enabled immediately")
            return #plan, expected
        end
        local function prepare(w, id, variant, apply, quiet, forceClone, nativeOnly)
            if not w or not w:IsAttached() then
                return false
            end
            local key = utils.item_instance_key(id)
            if key == "" or runtime.current(id) ~= variant or variant == "" then
                return false
            end
            local target = resolver.geometry(variant)
            local prototypes = resolver.decal_prototypes(variant)
            if not target or not prototypes then
                if not quiet then
                    resolver.request(variant, true)
                    log("resolve the selected finish in the weapon modification screen first")
                end
                return false
            end
            local source = {}
            for name, entry in pairs(resolver.geometry_snapshot(w)) do
                source[name] = entry
            end
            local known = {}
            for k, v in pairs(ownership(key, false) or {}) do
                known[k] = v
            end
            for k, v in pairs(ownership(utils.item_instance_key(w:GetItemID()), false) or {}) do
                known[k] = v
            end
            local cached = {}
            for name, entry in pairs(source) do
                if known[decal_key(name, entry.hashKey)] then
                    source[name] = nil
                    if
                        target[name]
                        and target[name].hashKey == entry.hashKey
                        and prototypes[name]
                    then
                        cached[name] = target[name]
                    end
                end
            end
            local recipes = resolver.saved_recipes and resolver.saved_recipes(variant)
            local plan, hidden, reason = Library.plan(source, target, recipes, geometry, prototypes)
            if not plan then
                log("native reconstruction unavailable: " .. tostring(reason))
                plan = Library.clonePlan(source, target, prototypes, geometry)
                if #plan == 0 then
                    if nativeOnly then
                        return false, nil, "defer"
                    end
                    return false
                end
            else
                log(
                    "visual composition: "
                        .. #plan
                        .. " additions, "
                        .. #(hidden or {})
                        .. " source meshes"
                )
            end
            for _, entry in ipairs(plan) do
                log(
                    (cached[entry.name] and "cached " or "missing ")
                        .. entry.name
                        .. " | "
                        .. entry.hashKey
                        .. " | "
                        .. entry.look
                        .. (
                            entry.nativeMarker
                                and (" | native additive marker=" .. entry.nativeMarker)
                            or ""
                        )
                )
            end
            if not apply then
                return #plan
            end
            local saved = false
            local ok, result =
                pcall(save_recipe, id, variant, source, target, plan, nativeOnly, hidden)
            if ok then
                saved = result == true
            else
                log("save reconstruction unavailable: " .. tostring(result), true)
            end
            if #plan == 0 then
                return 0, {}
            end
            if #plan > (hidden and 32 or 8) then
                log("too many additions; refusing assembly")
                return false
            end
            -- A new additive native plan must not be forced back into the old clone
            -- system solely because a previous saved assembly was incomplete.
            if not Library.cloneEligibility(plan, prototypes).ok then
                forceClone = false
            end

            local sys = saved_state()
            if saved and not forceClone and sys and sys.ArmSavedAssembly then
                if active then
                    clear()
                end
                if sys:ArmSavedAssembly(id) then
                    local expected = {}
                    for _, entry in ipairs(plan) do
                        expected[entry.name] = {
                            name = entry.name,
                            hash = entry.hash,
                            hashKey = entry.hashKey,
                            look = entry.look,
                        }
                    end
                    local finish = sys.SavedFinish and sys:SavedFinish(id)
                    if finish then
                        for _, recipe in ipairs(finish.decals) do
                            local e = expected[recipe_name(recipe)]
                            if e then
                                e.componentHash = recipe.componentHash
                                e.appearanceHash = recipe.appearanceHash
                            end
                        end
                    end
                    log(
                        "armed fresh extraction | "
                            .. #plan
                            .. " component(s); waiting for resource tokens"
                    )
                    return #plan, expected, "native", plan
                end
                if not nativeOnly then
                    log("fresh extraction refused; using legacy clone")
                end
            end
            -- A cache-only natural draw may arm the proven native builder, but must
            -- not enter the clone/preview fallback behind the player's inventory.
            if nativeOnly or (hidden and #hidden > 0) then
                return false, nil, "defer"
            end
            return arm_clone(id, variant, plan, prototypes)
        end
        function self.queue(id, variant, origin, forceClone)
            if not enabled or not variant or variant == "" then
                return
            end
            local key = utils.item_instance_key(id)
            if key == "" then
                return
            end
            if active and active.key == key and active.variant == variant then
                return
            end
            local existing = pendingJobs[key]
            if origin == "restore" and existing and existing.variant == variant then
                return
            end
            if active then
                clear()
            end
            if origin ~= "restore" then
                if runtime.refreshBridge and runtime.refreshBridge.noteSelection then
                    runtime.refreshBridge.noteSelection(id)
                end
                for k, v in pairs(pendingJobs) do
                    if k ~= key then
                        v.origin = "restore"
                    end
                end
            end
            -- Exact equipped weapon IDs can be prepared independently. A matching
            -- newer selection replaces only its own old preparation request.
            local wasEquipped = false
            if runtime.equippedIDs then
                for _, v in ipairs(runtime.equippedIDs(true) or {}) do
                    if utils.item_instance_key(v) == key then
                        wasEquipped = true
                        break
                    end
                end
            end
            if not existing then
                local count, oldest = 0, nil
                for _, v in pairs(pendingJobs) do
                    count = count + 1
                    if not oldest or v.sequence < oldest.sequence then
                        oldest = v
                    end
                end
                if count >= 8 then
                    discard_pending(oldest)
                end
            end
            savedRefresh[key] = nil
            resume = false
            pendingSequence = pendingSequence + 1
            pending = {
                id = id,
                key = key,
                variant = variant,
                origin = origin,
                forceClone = forceClone,
                wasEquipped = wasEquipped,
                sequence = pendingSequence,
            }
            pendingJobs[key] = pending
            self.invalidate()
            log("queued selected item for automatic decal preparation")
        end
        function self.test(apply)
            if apply then
                self.invalidate()
            end
            if not enabled then
                log("enable decal capture before selecting the finish")
                return false
            end
            local w = drawn()
            if not w or not w:IsAttached() then
                log("draw the intended weapon")
                return false
            end
            local id = w:GetItemID()
            local variant = runtime.current(id)
            if apply then
                resume = false
            end
            local result, _, path = prepare(w, id, variant, apply, false)
            if path == "native" then
                resume = true
            end
            return result
        end
        local function dispatch_refresh(job, result, expected, path)
            if result == 0 then
                log("selected finish needs no additional decals")
            elseif result == false then
                log("automatic decal plan refused")
            end
            if
                runtime.refreshBridge
                and type(result) == "number"
                and (result > 0 or next(ownership(job.key, false) or {}))
            then
                if runtime.refreshBridge.queue(job.id, job.variant, expected or {}, job.origin) then
                    if path == "native" then
                        savedRefresh[job.key] = "queued"
                        resume = true
                    end
                elseif path == "native" then
                    -- A previous refresh may still be completing. Retain the ready job
                    -- without detaching the preview or arming a second bridge.
                    return false
                end
            end
            if path == "native" then
                resume = true
            end
            return true
        end
        local function prepare_pending(dt)
            local job = pending
            if not job then
                return
            end
            if runtime.current(job.id) ~= job.variant then
                discard_pending(job)
                return
            end
            local menu = not runtime.menuOpen or runtime.menuOpen()
            if not menu then
                -- A menu exit while tokens are pending must not produce a delayed,
                -- unexpected weapon swap. A ready native plan may still schedule a
                -- passive rebuild. A resolved recipe can be prepared from the exact
                -- newly drawn item; uncached or unsupported data still waits for menu.
                job.origin = "restore"
                if
                    not job.native
                    and (
                        job.menuOnly
                        or job.forceClone
                        or not resolver.saved_recipes
                        or not resolver.saved_recipes(job.variant)
                    )
                then
                    return
                end
            end

            if job.native then
                local sys = saved_state()
                if sys and sys.SavedAssemblyReady and sys:SavedAssemblyReady(job.id) then
                    if not job.readyLogged then
                        log("fresh extraction resources ready")
                        job.readyLogged = true
                    end
                    if dispatch_refresh(job, job.count, job.expected, "native") then
                        discard_pending(job)
                    else
                        job.dispatchWait = (job.dispatchWait or 0) + (dt or 0)
                        if job.dispatchWait >= 4 then
                            log("refresh unavailable; keep native plan for next assembly")
                            discard_pending(job)
                            resume = true
                        end
                    end
                    return
                end
                if not menu then
                    return
                end
                job.wait = (job.wait or 0) + (dt or 0)
                if job.wait < 4 then
                    return
                end
                if sys and sys.ReleaseSavedAssembly then
                    sys:ReleaseSavedAssembly(job.id)
                end
                log("fresh extraction timed out; using legacy clone")
                local result, expected = arm_clone(
                    job.id,
                    job.variant,
                    job.plan,
                    resolver.decal_prototypes(job.variant) or {}
                )
                discard_pending(job)
                dispatch_refresh(job, result, expected)
                return
            end

            if not resolver.geometry(job.variant) or not resolver.decal_prototypes(job.variant) then
                return
            end
            local w
            if not menu then
                w = drawn()
                if
                    not w
                    or not w:IsAttached()
                    or utils.item_instance_key(w:GetItemID()) ~= job.key
                then
                    return
                end
                -- An exact currently equipped inventory item is required; the source
                -- must never be an unrelated held weapon or a temporary preview.
                local equipped = false
                for _, id in ipairs(runtime.equippedIDs and runtime.equippedIDs(true) or {}) do
                    if utils.item_instance_key(id) == job.key then
                        equipped = true
                        break
                    end
                end
                if not equipped then
                    return
                end
            elseif runtime.assemblyFor then
                w = runtime.assemblyFor(job.id)
            else
                w = drawn()
            end
            if not w or not w:IsAttached() then
                return
            end
            if not runtime.assemblyFor and utils.item_instance_key(w:GetItemID()) ~= job.key then
                return
            end
            local parts = {}
            for name, e in pairs(resolver.geometry_snapshot(w)) do
                parts[#parts + 1] = name .. "	" .. e.hashKey
            end
            table.sort(parts)
            local sig = entity_key(w) .. ":" .. table.concat(parts, "\n")
            if #parts == 0 or job.sig ~= sig then
                job.sig = sig
                return
            end
            local result, expected, path, plan =
                prepare(w, job.id, job.variant, true, true, job.forceClone, not menu)
            if path == "defer" then
                job.menuOnly = true
                log("cached recipe not safe for natural draw; waiting for inventory")
                return
            end
            if path == "native" then
                if not menu then
                    log("prepared cached finish on exact natural draw")
                end
                job.native, job.count, job.expected, job.plan, job.wait =
                    true, result, expected, plan, 0
                pending = job
                -- Resources may already be loaded because the target preview resolved
                -- them. Check now, but never detach while either token is pending.
                prepare_pending(0)
                return
            end
            discard_pending(job)
            dispatch_refresh(job, result, expected)
        end
        local function reconcile(w)
            if not w or not w:IsAttached() then
                return
            end
            local previewID = runtime.previewOriginalID and runtime.previewOriginalID(w)
            if previewID and pendingJobs[utils.item_instance_key(previewID)] then
                return
            end
            reconcile_visibility(w)
            if not active or utils.item_instance_key(original_id(w)) ~= active.key then
                return
            end
            local entity = entity_key(w)
            local components = w:GetComponents()
            local sig = tostring(#components)
            active.pollClock = active.pollClock + 1
            local poll = active.polls[entity]
            if not poll then
                local count, oldest, age = 0, nil, nil
                for k, v in pairs(active.polls) do
                    count = count + 1
                    if not age or v.used < age then
                        oldest, age = k, v.used
                    end
                end
                if count >= 16 and oldest then
                    active.polls[oldest] = nil
                end
                poll = {}
                active.polls[entity] = poll
            end
            poll.used = active.pollClock
            if poll.sig ~= sig then
                poll.sig = sig
                return
            end
            local byName = {}
            for _, c in ipairs(components) do
                local name = name_of(c)
                if active.expected[name] then
                    byName[name] = byName[name] or {}
                    table.insert(byName[name], c)
                end
            end
            for name, list in pairs(byName) do
                local entry = active.expected[name]
                -- A native clone in the proven path starts with an empty resource.
                -- Never overwrite a non-empty, different resource, or ambiguous duplicate.
                if #list == 1 and hash_of(list[1]) == "0" then
                    local c = list[1]
                    -- Reserve caller-owned bookkeeping before modifying a clone.
                    local entries = ownership(utils.item_instance_key(w:GetItemID()), true)
                    if not entries then
                        log("session decal ownership limit reached", true)
                        clear()
                        return
                    end
                    local result = Library.loadClone(c, entry)
                    if result.resourceChanged then
                        entries[decal_key(name, entry.hashKey)] = { lastWanted = true }
                    end
                    if result.ok then
                        log("loaded " .. name .. " | entity " .. tostring(w:GetEntityID().hash))
                    else
                        log("resource load failed: " .. name, true)
                        clear()
                        return
                    end
                elseif #list == 1 and hash_of(list[1]) == entry.hashKey then
                    local known = ownership(utils.item_instance_key(w:GetItemID()), false) or {}
                    if known[decal_key(name, entry.hashKey)] then
                        local result = Library.reconcileCached(list[1], entry)
                        if result ~= "changed" and result ~= "unchanged" then
                            log("could not restore cached " .. name, true)
                            clear()
                            return
                        end
                    end
                end
            end
        end
        function self.prewarm()
            if not enabled or not resume or prewarmDone or not runtime.equippedFinishes then
                return
            end
            if runtime.menuOpen and not runtime.menuOpen() then
                return
            end
            local variants, attached = runtime.equippedFinishes()
            if not variants then
                return
            end
            prewarmDone = true
            for _, variant in ipairs(variants) do
                local sys = saved_state()
                local saved = sys
                    and sys.SavedVariant
                    and resolver.record_id
                    and sys:SavedVariant(resolver.record_id(variant))
                if
                    not saved
                    and (not resolver.geometry(variant) or not resolver.decal_prototypes(variant))
                then
                    resolver.request(variant, true, true)
                    log(
                        "prewarming equipped finish (weapon attached: "
                            .. tostring(attached)
                            .. "): "
                            .. variant
                    )
                end
            end
        end
        local function recover_saved(live, preview)
            if not enabled or not resume then
                return
            end
            if runtime.menuOpen and not runtime.menuOpen() then
                return
            end
            if active then
                local sys = service()
                if not sys then
                    return
                end
                if
                    runtime.current(active.id) == active.variant
                    and sys.IsArmed
                    and sys:IsArmed()
                then
                    -- A secondary equipped weapon may have been attached after loading.
                    -- Do not switch to it; only recover when the player opens its menu.
                    local other = live
                        and live:IsAttached()
                        and utils.item_instance_key(live:GetItemID()) ~= active.key
                        and runtime.equippedIDs
                        and runtime.current(live:GetItemID()) ~= ""
                    if not other then
                        resume = false
                        return
                    end
                end
                -- A native session can lose its callback while Lua survives a reload.
                clear()
                resume = true
            end
            local candidates = { live or false, preview or false }
            for _, w in ipairs(candidates) do
                if w and w:IsAttached() then
                    local id = original_id(w)
                    local variant = runtime.current(id)
                    -- A preview copy alone is not sufficient proof of inventory ownership.
                    if variant ~= "" and (not runtime.owns or runtime.owns(id)) then
                        if saved_complete(w, id) then
                            return
                        end
                        local sys = saved_state()
                        local key = utils.item_instance_key(id)
                        if
                            pendingJobs[key]
                            or (
                                runtime.refreshBridge
                                and runtime.refreshBridge.isPending
                                and runtime.refreshBridge.isPending(id, variant)
                            )
                        then
                            return
                        end
                        -- If the exact item was already assembled before the saved tokens
                        -- loaded, retry from the cache without opening a preview. Never
                        -- force a different weapon into the player's hands.
                        if
                            w == live
                            and sys
                            and sys.SavedAssemblyReady
                            and sys:SavedAssemblyReady(id)
                            and runtime.refreshBridge
                        then
                            if savedRefresh[key] == "queued" then
                                return
                            end
                            if not savedRefresh[key] then
                                local finish = sys:SavedFinish(id)
                                local expected = {}
                                for _, r in ipairs(finish.decals) do
                                    local n = recipe_name(r)
                                    expected[n] = {
                                        name = n,
                                        hash = r.meshHash,
                                        hashKey = tostring(r.meshHash):gsub("[Uu][Ll][Ll]$", ""),
                                        componentHash = r.componentHash,
                                        appearanceHash = r.appearanceHash,
                                    }
                                end
                                if
                                    runtime.refreshBridge.queue(id, variant, expected, "restore")
                                then
                                    savedRefresh[key] = "queued"
                                    log("queued one cache-only recovery for the attached item")
                                    return
                                end
                            end
                        end
                        local forceClone = sys and sys.IsSavedAssembly and sys:IsSavedAssembly(id)
                        if sys and sys.ReleaseSavedAssembly then
                            sys:ReleaseSavedAssembly(id)
                        end
                        self.queue(id, variant, "restore", forceClone)
                        if pending then
                            if
                                (
                                    not resolver.geometry(variant)
                                    or not resolver.decal_prototypes(variant)
                                ) and resolver.request
                            then
                                resolver.request(variant, true, true)
                            end
                            log("recovering saved finish " .. variant)
                            return
                        end
                    end
                end
            end
        end
        function self.deferPreview(id, variant)
            local job = pendingJobs[utils.item_instance_key(id)]
            return job ~= nil and job.variant == variant
        end
        local function track_equipment(menu)
            if not enabled or not runtime.equippedIDs then
                return
            end
            local ids = runtime.equippedIDs(true)
            if not ids then
                equipSignature, equipPolls = nil, nil
                return
            end
            local keys, byKey = {}, {}
            for _, id in ipairs(ids) do
                local k = utils.item_instance_key(id)
                if k ~= "" then
                    keys[#keys + 1] = k
                    byKey[k] = id
                end
            end
            local sig = table.concat(keys, "|")
            if equipSignature ~= sig then
                equipSignature, equipPolls = sig, 1
                return
            end
            equipPolls = (equipPolls or 0) + 1
            if equipPolls < 3 then
                return
            end
            -- Never treat an initial empty loadout during load as a real unequip.
            if #keys == 0 and not menu then
                return
            end
            local sys = saved_state()
            -- Persisted recipes are pruned only in a stable menu context. Equipment
            -- slots can still be populating in the first gameplay frames of a load.
            if menu and equipPruned ~= sig and sys and sys.PruneEquippedFinishes then
                sys:PruneEquippedFinishes(ids)
                equipPruned = sig
            end
            if equipStable == sig then
                return
            end
            local previous = equipSeen
            equipStable, equipSeen = sig, byKey
            if not menu then
                equipPruned = nil
            end
            for k, j in pairs(pendingJobs) do
                if
                    (j.wasEquipped and not byKey[k]) or (runtime.owns and not runtime.owns(j.id))
                then
                    discard_pending(j)
                    log("equipment changed; cancelled decal preparation for " .. k)
                elseif byKey[k] then
                    j.wasEquipped = true
                end
            end
            for k in pairs(savedRefresh) do
                if not byKey[k] then
                    savedRefresh[k] = nil
                end
            end
            if active and previous and previous[active.key] and not byKey[active.key] then
                clear()
            end
            -- First stable sample is the baseline; native save restore owns it.
            if not previous then
                return
            end
            for k, id in pairs(byKey) do
                if not previous[k] and not pendingJobs[k] then
                    local variant = runtime.current(id)
                    if
                        variant ~= ""
                        and (not sys or not sys.IsSavedAssembly or not sys:IsSavedAssembly(id))
                    then
                        self.queue(id, variant, "restore")
                        if
                            resolver.request
                            and (
                                not resolver.geometry(variant)
                                or not resolver.decal_prototypes(variant)
                            )
                        then
                            resolver.request(variant, true, true)
                        end
                        log("equipped remembered finish; queued recovery " .. variant)
                    end
                end
            end
        end
        local function choose_pending(live, preview, menu)
            local best, priority = nil, -1
            local currentSlots = runtime.equippedIDs and runtime.equippedIDs(true)
            local equippedNow
            if currentSlots then
                equippedNow = {}
                for _, id in ipairs(currentSlots) do
                    equippedNow[utils.item_instance_key(id)] = true
                end
            end
            local liveKey = live and utils.item_instance_key(live:GetItemID()) or ""
            local previewKey = preview and utils.item_instance_key(original_id(preview)) or ""
            for k, j in pairs(pendingJobs) do
                if
                    runtime.current(j.id) ~= j.variant or (runtime.owns and not runtime.owns(j.id))
                then
                    discard_pending(j)
                elseif not (j.wasEquipped and equippedNow and not equippedNow[k]) then
                    local score
                    local sys = j.native and saved_state()
                    if
                        j.native
                        and sys
                        and sys.SavedAssemblyReady
                        and sys:SavedAssemblyReady(j.id)
                    then
                        score = 4
                    elseif
                        not menu
                        and not j.native
                        and k == liveKey
                        and equippedNow
                        and equippedNow[k]
                        and not j.menuOnly
                        and not j.forceClone
                        and resolver.saved_recipes
                        and resolver.saved_recipes(j.variant)
                        and resolver.geometry(j.variant)
                        and resolver.decal_prototypes(j.variant)
                    then
                        score = 3
                    elseif
                        (j.origin ~= "restore" or menu) and (k == previewKey or k == liveKey)
                    then
                        score = 3
                    elseif j.native and menu then
                        score = 1
                    elseif
                        (j.origin ~= "restore" or menu)
                        and runtime.assemblyFor
                        and runtime.assemblyFor(j.id)
                    then
                        score = 2
                    elseif not runtime.assemblyFor and (j.origin ~= "restore" or menu) then
                        score = 1
                    end
                    if
                        score
                        and (score > priority or (score == priority and j.sequence > best.sequence))
                    then
                        best, priority = j, score
                    end
                end
            end
            pending = best
        end
        function self.tick(dt)
            if
                not enabled
                and not resume
                and next(pendingJobs) == nil
                and not active
                and next(owned) == nil
            then
                return
            end
            -- Only an authorized event settling window or in-flight native
            -- preparation may sample. Stored ownership/resume/waiting jobs are
            -- not reasons to keep reading stable equipment and component lists.
            local nativePending = pending and pending.native
            if remaining <= 0 and not nativePending then
                return
            end
            elapsed = elapsed + (dt or 0)
            local fast = (
                runtime.refreshBridge
                and runtime.refreshBridge.isFast
                and runtime.refreshBridge.isFast()
            )
                or (
                    pending
                    and pending.origin == "restore"
                    and resolver.geometry(pending.variant) ~= nil
                )
            if elapsed < (fast and 0.05 or 0.25) then
                return
            end
            local step = elapsed
            elapsed = 0
            if remaining > 0 then
                remaining = remaining - 1
            end
            self.workCount = (self.workCount or 0) + 1
            if runtime.ready and not runtime.ready() then
                if enabled then
                    resume = true
                end
                if not Game.GetPlayer() then
                    prewarmDone = false
                end
                return
            end
            if active and runtime.current(active.id) ~= active.variant then
                local recover = resume
                clear()
                resume = recover
            end
            if active and enabled then
                local sys = service()
                if sys and not sys:IsArmed() then
                    resume = true
                end
            end
            local menu = not runtime.menuOpen or runtime.menuOpen()
            track_equipment(menu)
            local live = drawn()
            local preview = runtime.preview and runtime.preview() or nil
            if runtime.menuOpen and not runtime.menuOpen() then
                for key, status in pairs(savedRefresh) do
                    if status == "queued" then
                        local sys = saved_state()
                        local id = equipSeen and equipSeen[key]
                        local stillPending = id
                            and runtime.refreshBridge
                            and runtime.refreshBridge.isPending
                            and runtime.refreshBridge.isPending(id, runtime.current(id))
                        if not stillPending then
                            savedRefresh[key] = "attempted"
                        end
                    end
                end
            elseif
                enabled
                and active
                and not pending
                and live
                and live:IsAttached()
                and runtime.equippedIDs
                and utils.item_instance_key(live:GetItemID()) ~= active.key
                and runtime.current(live:GetItemID()) ~= ""
            then
                resume = true
            end
            adopt_saved(live)
            adopt_saved(preview)
            recover_saved(live, preview)
            choose_pending(live, preview, menu)
            local preparing = pending
            if pending then
                prepare_pending(step)
            end
            if preparing and not pendingJobs[preparing.key] and runtime.invalidate then
                runtime.invalidate()
            end
            if pending and pending.native and not menu then
                pending.outsideWait = (pending.outsideWait or 0) + step
                if pending.outsideWait >= 4 then
                    -- Keep the exact queued job but await a real menu/equipment event.
                    -- Do not fall back to clone or force a draw in gameplay.
                    remaining = 0
                    pending = nil
                end
            end
            reconcile(live)
            -- Only exact instance keyed native clones are loaded; preview identity
            -- authorization follows the same combined hash as the armed bridge.
            if preview and (not live or entity_key(preview) ~= entity_key(live)) then
                reconcile(preview)
            end
        end
        function self.filterSource(w, source)
            local id = original_id(w)
            local known = ownership(utils.item_instance_key(w:GetItemID()), false)
            local sys = saved_state()
            local finish = sys
                and sys.IsSavedAssembly
                and sys:IsSavedAssembly(id)
                and sys:SavedFinish(id)
            if finish then
                for _, r in ipairs(finish.decals) do
                    local name = recipe_name(r)
                    local hash = tostring(r.meshHash):gsub("[Uu][Ll][Ll]$", "")
                    if source[name] and source[name].hashKey == hash then
                        source[name] = nil
                    end
                end
            end
            if known then
                for name, entry in pairs(source) do
                    if known[decal_key(name, entry.hashKey)] then
                        source[name] = nil
                    end
                end
            end
            return source
        end
        function self.reset_session()
            local sys = service()
            if sys then
                sys:Clear()
            end
            active, pending, probeKey, owned, ownedCount, elapsed = nil, nil, nil, {}, 0, 0
            compositionHidden = {}
            resume, prewarmDone, equipSignature, savedRefresh = enabled, false, nil, {}
            equipSeen, equipStable, equipPolls, equipPruned, pendingJobs, pendingSequence =
                nil, nil, nil, nil, {}, 0
            self.invalidate()
        end
        self.clear = function()
            clear(true)
            local sys = saved_state()
            if sys and sys.StopSavedAssembly then
                sys:StopSavedAssembly()
            end
            reconcile_visibility(drawn())
            if runtime.preview then
                reconcile_visibility(runtime.preview())
            end
        end
        return self
    end
    return Decals
end
