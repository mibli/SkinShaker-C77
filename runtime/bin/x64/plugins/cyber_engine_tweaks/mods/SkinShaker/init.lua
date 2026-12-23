local MOD_NAME = "Skin Shaker"
local mod = {
    name = MOD_NAME,
    ready = false,
    version = "0.1.0-dev",
}

local logging = dofile("debug_logging.lua").new(function(level, message)
    if not spdlog then
        return false
    end
    local writer = (level == "warn" or level == "error") and spdlog[level] or spdlog.info
    if not writer then
        return false
    end
    writer(message)
    return true
end, "debug-settings.txt")
mod.debug_mode = logging.configure
mod.debug_status = logging.status
logging.trace("lifecycle", "loading " .. MOD_NAME)

-- Bind the separate CET mod only during onInit, once all init.lua files
-- have been loaded. The library requires no initialization of its own.
local lifecycle = {}
local intervention = false
local function wire(library)
    local utils = dofile("utils.lua")
    local weaponData = dofile("weapon_data.lua")(utils)
    local reader = dofile("inventory_reader.lua")(utils)
    local iron = library.core
    local observer = library.observer.new(function()
        local container = Game.GetScriptableServiceContainer()
        return container and container:GetService(CName.new("IFWeaponLifecycleRecorder"))
    end, function()
        return intervention
    end)
    mod.observer = observer
    local resolverLibrary = library.resolver
    local weaponResolver =
        dofile("shaker/appearance_resolver.lua")(resolverLibrary, iron).new(logging)
    local weaponCatalogue = dofile("shaker/weapon_catalogue.lua").new(iron, logging)
    mod.weapon_catalogue_status = weaponCatalogue.status
    local catalogueReady, interventionWanted = false, true
    local weaponTransmog =
        dofile("shaker/weapon_transmog.lua")(utils, weaponData, weaponResolver, logging, iron)
    local scopeResolver = library.scope
    local attachmentRuntime = dofile("shaker/attachment_transmog.lua")
    local scopeTransmog = attachmentRuntime(
        utils,
        library.model,
        logging,
        iron,
        scopeResolver,
        weaponTransmog.equippedIDs,
        { kind = "scope", slot = "AttachmentSlots.Scope" }
    )
    local muzzleTransmog = attachmentRuntime(
        utils,
        library.model,
        logging,
        iron,
        scopeResolver.muzzle,
        weaponTransmog.equippedIDs,
        { kind = "muzzle", slot = "AttachmentSlots.PowerModule" }
    )
    local attachmentChanges, advanceAttachmentPreview
    local function attachmentLifecycle()
        local container = Game.GetScriptableServiceContainer()
        return container and container:GetService(CName.new("IFInventoryPreviewLifecycle"))
    end
    local function attachmentContext()
        local ps = Game.GetPlayerSystem()
        return Game.GetTransactionSystem(), Game.GetPlayer(), ps and ps:GetInventoryPuppet()
    end
    attachmentChanges = dofile("shaker/attachment_changes.lua")(library.model, {
        enabled = function()
            return intervention
        end,
        inventoryOpen = function()
            local selection = SSSelectionService.Get()
            return weaponTransmog.menuOpen()
                and selection
                and selection:GetItemModeController() ~= nil
        end,
        isPlayer = function(owner, id)
            local player = Game.GetPlayer()
            return owner
                and player
                and tostring(owner:GetEntityID().hash) == tostring(player:GetEntityID().hash)
                and ItemID.IsValid(id)
                and weaponTransmog.owns(id)
        end,
        slotRelevant = function(slot)
            if not slot or slot.hash == 0 then
                return true
            end -- implicit install slot
            for _, name in ipairs({ "AttachmentSlots.Scope", "AttachmentSlots.PowerModule" }) do
                local expected = TweakDBID.new(name)
                if slot.hash == expected.hash and slot.length == expected.length then
                    return true
                end
            end
            return false
        end,
        key = utils.item_instance_key,
        previewEntity = function(id)
            local preview, _, puppet = weaponTransmog.attachmentPreview(id)
            if
                preview
                and not Game.GetTransactionSystem()
                    :IsSlotSpawningAnyItem(puppet, TweakDBID.new("AttachmentSlots.WeaponRight"))
            then
                return tostring(preview:GetEntityID().hash)
            end
        end,
        attachmentSkinned = function(id)
            return scopeTransmog.hasPreference(id) or muzzleTransmog.hasPreference(id)
        end,
        before = function(...)
            return ObserveBefore(...)
        end,
        after = function(...)
            return ObserveAfter(...)
        end,
        arm = function(id)
            local service = attachmentLifecycle()
            local t, _, puppet = attachmentContext()
            if not service or not t or not puppet or not puppet:IsAttached() then
                return false
            end
            return service:Arm(t:CreatePreviewItemID(id), puppet:GetEntityID()),
                tostring(puppet:GetEntityID().hash)
        end,
        disarm = function()
            local service = attachmentLifecycle()
            if service then
                service:Disarm()
            end
        end,
        refresh = function(job)
            return advanceAttachmentPreview(job)
        end,
    })
    advanceAttachmentPreview = dofile("shaker/attachment_preview_refresh.lua")(
        library.model,
        library.refresh,
        weaponTransmog,
        scopeTransmog,
        attachmentChanges,
        {
            context = attachmentContext,
            spawning = function(ts, puppet)
                return ts:IsSlotSpawningAnyItem(
                    puppet,
                    TweakDBID.new("AttachmentSlots.WeaponRight")
                )
            end,
            match = function(expected, actual)
                return IronFixerPreviewIdentity.Matches(expected, actual)
            end,
            watch = function(entity)
                attachmentLifecycle():WatchRetirement(entity)
            end,
            retired = function(entity)
                return Game.FindEntityByID(entity) == nil
            end,
        },
        muzzleTransmog
    )
    mod.attachment_change_status = attachmentChanges.status
    mod.ironfixer = iron
    mod.ironfixer_resolver = resolverLibrary
    mod.ironfixer_scope = scopeResolver
    mod.weapon_transmog_debug = function()
        return weaponTransmog.debug_drawn()
    end
    local geometryLibrary = library.geometry
    local weaponGeometryModule = dofile("shaker/weapon_geometry.lua")(geometryLibrary)
    mod.ironfixer_geometry = geometryLibrary
    local weaponGeometry = weaponGeometryModule.new(weaponResolver, weaponTransmog, utils, logging)
    weaponTransmog.geometry = weaponGeometry
    mod.weapon_geometry_enable = function(value)
        if value ~= false and not weaponResolver.enable(true) then
            return false
        end
        return weaponGeometry.enable(value ~= false)
    end
    local decalLibrary = library.decals
    local weaponDecals = dofile("shaker/weapon_decals.lua")(decalLibrary).new(
        weaponResolver,
        weaponTransmog,
        utils,
        weaponGeometryModule,
        logging
    )
    mod.ironfixer_decals = decalLibrary
    weaponTransmog.decals = weaponDecals
    local refreshLibrary = library.refresh
    local weaponRefresh =
        dofile("shaker/weapon_refresh.lua")(refreshLibrary).new(weaponTransmog, utils, logging)
    mod.ironfixer_refresh = refreshLibrary
    weaponTransmog.refreshBridge = weaponRefresh
    mod.weapon_refresh_enable = function(value)
        return weaponRefresh.enable(value == true)
    end
    mod.weapon_refresh_animation = function(mode)
        return weaponRefresh.animation(mode)
    end
    mod.weapon_decals_enable = function(value)
        if value ~= false and not mod.weapon_geometry_enable(true) then
            return false
        end
        return weaponDecals.enable(value ~= false)
    end
    mod.weapon_decals_test = function(apply)
        return weaponDecals.test(apply == true)
    end
    mod.weapon_composition_status = function()
        return weaponDecals.composition_status()
    end
    mod.weapon_decals_clear = function()
        weaponDecals.clear()
    end
    mod.weapon_geometry_test = function(apply)
        return weaponGeometry.test(apply == true)
    end
    mod.weapon_geometry_restore = function()
        return weaponGeometry.restore()
    end
    -- Console override retained for isolating resolver issues during testing.
    mod.weapon_resolver_enable = function(value)
        return weaponResolver.enable(value ~= false)
    end
    mod.weapon_donor_status = function()
        return {
            native = library.previewDonor.status(),
            queued = #weaponResolver.queue,
            variant = weaponResolver.active and weaponResolver.active.variant,
            blocked = weaponResolver.blocked,
        }
    end
    -- Concise persistence diagnostic, never dump component objects.
    mod.weapon_saved_finish_status = function()
        local systems = Game.GetScriptableSystemsContainer()
        local sys = systems and systems:Get("SSRuntimeWeaponSystem")
        if not sys then
            return "weapon save system unavailable"
        end
        local counts = {
            "saved=" .. tostring(sys:SavedFinishCount()),
            "restore=" .. tostring(sys:SavedRestoreCount()),
        }
        for _, id in ipairs(weaponTransmog.equippedIDs() or {}) do
            local finish = sys:SavedFinish(id)
            if finish then
                counts[#counts + 1] = "item "
                    .. utils.item_instance_key(id)
                    .. " | meshes="
                    .. #finish.geometry
                    .. " | decals="
                    .. #finish.decals
                    .. " | bytes="
                    .. #finish.mapBytes
            end
        end
        return table.concat(counts, "\n")
    end
    -- Read-only comparison of the currently held assembly and resolved target.
    -- A preview fallback or a partially applied geometry swap is visible here.
    mod.weapon_reconstruction_debug = function()
        local p = Game.GetPlayer()
        local w = p and p:GetWeaponRight()
        if not w or not w:IsAttached() then
            return "draw the intended weapon first"
        end
        local id = w:GetItemID()
        local variant = weaponTransmog.current(id)
        local target = weaponResolver.geometry(variant)
        if not variant or variant == "" then
            return "Original appearance | item=" .. utils.item_instance_key(id)
        end
        if not target then
            return "no resolved target; select the finish first: " .. tostring(variant)
        end
        local raw = weaponResolver.geometry_snapshot(w)
        local source = {}
        for name, e in pairs(raw) do
            source[name] = e
        end
        source = weaponDecals.filterSource(w, source)
        local plan, unmatchedSource, unmatchedTarget, paired =
            weaponGeometryModule.plan(source, target)
        local recipes = weaponResolver.saved_recipes(variant) or {}
        local lines = {
            "variant="
                .. tostring(variant)
                .. " | item="
                .. utils.item_instance_key(id)
                .. " | entity="
                .. tostring(w:GetEntityID().hash),
        }
        local composition, hidden, reason =
            decalLibrary.plan(source, target, recipes, weaponGeometryModule)
        local systems = Game.GetScriptableSystemsContainer()
        local state = systems and systems:Get("SSRuntimeWeaponSystem")
        local saved = state and state:SavedFinish(id)
        local persisted = {}
        if saved and saved.composition then
            for _, r in ipairs(saved.decals) do
                local chars = {}
                for _, b in ipairs(r.nameBytes or {}) do
                    chars[#chars + 1] = string.char(b)
                end
                local name = #chars > 0 and table.concat(chars) or iron.name(r.componentName)
                persisted[name] = r
            end
        end
        lines[#lines + 1] = saved
                and saved.composition
                and ("COMPOSITION: stored " .. #saved.decals .. " additions / " .. #saved.hidden .. " source meshes")
            or (
                composition
                    and ("COMPOSITION: " .. #composition .. " additions / " .. #(hidden or {}) .. " source meshes")
                or ("COMPOSITION: " .. tostring(reason))
            )
        local function rows(label, entries)
            local names = {}
            for name in pairs(entries) do
                names[#names + 1] = name
            end
            table.sort(names)
            lines[#lines + 1] = label .. " (" .. #names .. ")"
            for i = 1, math.min(#names, 32) do
                local name = names[i]
                local entry = entries[name]
                local status = ""
                if label == "UNMATCHED TARGET" then
                    local reason = weaponResolver.recipe_rejection(variant, name)
                    status = " | recipe="
                        .. (
                            recipes[name] and "captured"
                            or (persisted[name] and "stored" or (reason or "not captured"))
                        )
                    if raw[name] and raw[name].hashKey == entry.hashKey then
                        status = status .. " | present on held entity"
                    end
                end
                lines[#lines + 1] = name
                    .. " | "
                    .. entry.hashKey
                    .. " | "
                    .. entry.look
                    .. " | provider="
                    .. tostring(entry.appearanceHashKey)
                    .. " | binding="
                    .. tostring(entry.skinBind)
                    .. "/"
                    .. tostring(entry.parentBind)
                    .. status
            end
            if #names > 32 then
                lines[#lines + 1] = "... " .. (#names - 32) .. " more"
            end
        end
        local retained = 0
        for name, e in pairs(paired) do
            if e.hashKey == target[name].hashKey then
                retained = retained + 1
            end
        end
        lines[#lines + 1] = "RETAINED (" .. retained .. ")"
        lines[#lines + 1] = "REPLACEMENTS (" .. #plan .. ")"
        for i = 1, math.min(#plan, 32) do
            local pair = plan[i]
            lines[#lines + 1] = pair.source.name .. " -> " .. pair.target.name
        end
        rows("UNMATCHED SOURCE", unmatchedSource)
        rows("UNMATCHED TARGET", unmatchedTarget)
        local result = table.concat(lines, "\n")
        logging.manual("diagnostic", result)
        return result
    end
    -- Manual cold-load proof only. No preview entity or persisted cache is used;
    -- the Dex record and resource were obtained from the in-game diagnostic.
    mod.weapon_fresh_dex_probe = function(slot, resourceHash, chunkMask, assignResource, cloneFresh)
        slot = slot or 0
        if type(slot) ~= "number" or slot < 0 or slot > 2 or slot % 1 ~= 0 then
            return false
        end
        if
            tostring(resourceHash):gsub("[Uu][Ll][Ll]$", "") ~= "10519318086033445989"
            or tostring(chunkMask):gsub("[Uu][Ll][Ll]$", "") ~= "18446744073709551615"
        then
            print("[SkinShaker] Fresh Dex probe needs its exact uint64 resource hash and mask")
            return false
        end
        local p = Game.GetPlayer()
        local systems = Game.GetScriptableSystemsContainer()
        local equipment = p and systems and systems:Get("EquipmentSystem")
        local data = equipment and equipment:GetPlayerData(p)
        local id = data and data:GetItemInEquipSlot(gamedataEquipmentArea.Weapon, slot)
        local state = systems and systems:Get("SSRuntimeWeaponSystem")
        local ts = Game.GetTransactionSystem()
        if not id or not ItemID.IsValid(id) or not state or not ts or not ts:HasItem(p, id) then
            print("[SkinShaker] Fresh Dex probe: equipped item unavailable")
            return false
        end
        local variant = state:Variant(id)
        if variant ~= TweakDBID.new("Items.SCP_Preset_Liberty_Default__dex") then
            print("[SkinShaker] Fresh Dex probe: slot has no matching saved Dex preference")
            return false
        end
        local container = Game.GetScriptableServiceContainer()
        local assembler = container and container:GetService(CName.new("SSWeaponDecalAssembler"))
        if not assembler then
            return false
        end
        -- Keep the decimal hashes lossless in LuaJIT. Do not mix with the normal
        -- decal state; the opt-in test ends at restart or explicit Clear().
        mod.weapon_decals_enable(false)
        mod.weapon_resolver_enable(false)
        local armed = assembler:ArmFreshDex(
            id,
            variant,
            resourceHash,
            chunkMask,
            assignResource ~= false and not cloneFresh,
            cloneFresh == true
        )
        if armed then
            weaponDecals.isolateProbe(id)
        end
        print("[SkinShaker] Fresh Dex probe armed: " .. tostring(armed))
        return armed
    end
    -- RTTI and load snapshots go to the mod's CET log rather than flooding the
    -- overlay. These probes are read-only and can be called behind the loading screen.
    local function weapon_diag_log(message)
        return logging.manual("diagnostic", message)
    end
    -- Explicit file sink for interactive CET console commands. Never call print
    -- here: the console may have replaced print with a wrapper around this sink.
    mod.debug_log = function(...)
        if not (spdlog and spdlog.info) then
            return false
        end
        local parts = {}
        for i = 1, select("#", ...) do
            parts[i] = tostring((select(i, ...)))
        end
        local ok = pcall(spdlog.info, "[Console] " .. table.concat(parts, "\t"))
        return ok
    end
    mod.weapon_dump_rtti = function(...)
        local names = { ... }
        if #names == 0 then
            return false, "specify an RTTI type explicitly"
        end
        for _, name in ipairs(names) do
            local ok, result = pcall(function()
                return tostring(DumpType(name, true))
            end)
            weapon_diag_log(
                "RTTI "
                    .. tostring(name)
                    .. "\n"
                    .. (ok and result or ("ERROR: " .. tostring(result)))
            )
        end
        return true
    end
    -- Inspect the real target component before Clone() discards native resource
    -- state. The callback is one-shot and retains no entity or component handles.
    mod.weapon_decal_dump = function(mode, needle, verbose)
        needle = needle or "decal_d01_dex"
        local function inspect(entity, label)
            if not entity or not entity:IsAttached() then
                return false
            end
            local function properties(obj, class, prefix)
                local ok, dump = pcall(function()
                    return tostring(DumpType(class, true))
                end)
                if not ok then
                    weapon_diag_log(prefix .. " RTTI unavailable: " .. tostring(dump))
                    return
                end
                local inProperties = false
                for line in dump:gmatch("[^\r\n]+") do
                    if line:find("properties:", 1, true) then
                        inProperties = true
                    elseif inProperties then
                        if line:match("^%s*}%s*,?%s*$") then
                            break
                        end
                        local name, typ = line:match("^%s*([%w_]+):%s*(.-),?%s*$")
                        if name then
                            local read, value = pcall(function()
                                return obj[name]
                            end)
                            weapon_diag_log(
                                prefix
                                    .. "."
                                    .. name
                                    .. " ("
                                    .. typ
                                    .. ") = "
                                    .. (
                                        read and tostring(value)
                                        or ("unavailable: " .. tostring(value))
                                    )
                            )
                        end
                    end
                end
            end
            for _, c in ipairs(entity:GetComponents()) do
                local name = tostring(c:GetName())
                if name:find(needle, 1, true) then
                    local function read(fn)
                        local ok, value = pcall(fn)
                        return ok and tostring(value) or "unavailable"
                    end
                    local summary = "Decal "
                        .. tostring(label)
                        .. " | appearancePath.hash="
                        .. read(function()
                            return ResRef.GetHash(c.appearancePath)
                        end)
                        .. " | appearanceName="
                        .. read(function()
                            return c.appearanceName
                        end)
                        .. " | mesh.hash="
                        .. read(function()
                            return c.mesh.hash
                        end)
                        .. " | meshAppearance="
                        .. read(function()
                            return c.meshAppearance
                        end)
                        .. " | ID="
                        .. read(function()
                            return c.id
                        end)
                        .. " | "
                        .. name
                    weapon_diag_log(summary)
                    if verbose ~= true then
                        return true
                    end
                    weapon_diag_log("Decal inspection " .. tostring(label) .. ": " .. name)
                    properties(c, "entSkinnedMeshComponent", "component")
                    for _, key in ipairs({
                        "mesh",
                        "appearancePath",
                        "skinning",
                        "localTransform",
                        "parentTransform",
                    }) do
                        local ok, v = pcall(function()
                            return c[key]
                        end)
                        if ok and v then
                            local got, class = pcall(function()
                                return v:GetClassName()
                            end)
                            if got and class then
                                local className = tostring(class):match("%[%[%s*(.-)%s*%-%-%]%]")
                                    or tostring(class)
                                properties(v, className, key)
                            end
                            for _, field in ipairs({
                                "hash",
                                "bindName",
                                "enabled",
                                "position",
                                "orientation",
                                "scale",
                                "Position",
                                "Orientation",
                            }) do
                                local read, value = pcall(function()
                                    return v[field]
                                end)
                                if read and value ~= nil then
                                    weapon_diag_log(key .. "." .. field .. " = " .. tostring(value))
                                end
                            end
                        end
                    end
                    return true
                end
            end
            return false
        end
        if mode == "target" then
            weaponResolver.inspectNext = inspect
            return true
        elseif mode == "cancel" then
            weaponResolver.inspectNext = nil
            return true
        end
        local p = Game.GetPlayer()
        return inspect(p and p:GetWeaponRight(), "held")
    end
    -- One-shot target probe: include disabled/non-skinned meshes too, since the
    -- geometry planner intentionally omits certain component classes.
    mod.weapon_assembly_probe = function(mode, needle)
        needle = needle or "umbra"
        local function inspect(entity, label)
            if not entity or not entity:IsAttached() then
                return false
            end
            local function read(fn)
                local ok, value = pcall(fn)
                if not ok or value == nil then
                    return "?"
                end
                local str = tostring(value)
                return str:match("%[%[%s*(.-)%s*%-%-%]%]") or str
            end
            local rows = {}
            for _, c in ipairs(entity:GetComponents()) do
                local name = read(function()
                    return c:GetName()
                end)
                if name:lower():find(needle:lower(), 1, true) then
                    local row = name
                        .. " | "
                        .. read(function()
                            return c:GetClassName()
                        end)
                        .. " | mesh="
                        .. read(function()
                            return c.mesh.hash
                        end)
                        .. " | look="
                        .. read(function()
                            return c.meshAppearance
                        end)
                        .. " | enabled="
                        .. read(function()
                            return c:IsEnabled()
                        end)
                        .. " | LOD="
                        .. read(function()
                            return c.LODMode
                        end)
                        .. " | skin="
                        .. read(function()
                            return c.skinning.bindName
                        end)
                        .. " | parent="
                        .. read(function()
                            return c.parentTransform.bindName
                        end)
                        .. " | app="
                        .. read(function()
                            return ResRef.GetHash(c.appearancePath)
                        end)
                    rows[#rows + 1] = row
                end
            end
            if #rows == 0 then
                return false
            end
            table.sort(rows)
            weapon_diag_log(
                "Assembly probe: " .. tostring(label) .. " | " .. #rows .. " matching components"
            )
            for i = 1, math.min(#rows, 40) do
                weapon_diag_log(rows[i])
            end
            return true
        end
        if mode == "target" then
            weaponResolver.inspectNext = inspect
            return true
        end
        if mode == "cancel" then
            weaponResolver.inspectNext = nil
            return true
        end
        local p = Game.GetPlayer()
        return inspect(p and p:GetWeaponRight(), "held")
    end
    mod.weapon_load_diagnostics = function()
        local function check(label, fn)
            local ok, value = pcall(fn)
            weapon_diag_log(
                label .. ": " .. (ok and tostring(value) or ("unavailable: " .. tostring(value)))
            )
        end
        check("player/weapon", function()
            local p = Game.GetPlayer()
            local w = p and p:GetWeaponRight()
            return "player="
                .. tostring(p ~= nil)
                .. " weapon="
                .. tostring(w ~= nil)
                .. " attached="
                .. tostring(w and w:IsAttached())
                .. " components="
                .. tostring(w and #w:GetComponents())
        end)
        check("resolver", function()
            local j = weaponResolver.active
            return "blocked="
                .. tostring(weaponResolver.blocked)
                .. " queued="
                .. tostring(#weaponResolver.queue)
                .. " job="
                .. tostring(j and j.variant)
                .. " donor="
                .. library.model.format(library.previewDonor.status())
        end)
        for _, name in ipairs({ "inkLoadingLayer", "inkGameNotificationsLayer", "inkMenuLayer" }) do
            check(name, function()
                local ink = Game.GetInkSystem()
                local l = ink and ink:GetLayer(CName.new(name))
                local list = {}
                if l then
                    for _, c in ipairs(l:GetGameControllers()) do
                        list[#list + 1] = tostring(c:GetClassName())
                    end
                end
                return table.concat(list, ", ")
            end)
        end
        return true
    end
    mod.weapon_transmog_clear = function()
        local player = Game.GetPlayer()
        local weapon = player and player:GetWeaponRight()
        if not weapon then
            return false
        end
        return weaponTransmog.forget(weapon:GetItemID())
    end
    mod.scope_transmog_clear = function()
        local player = Game.GetPlayer()
        local weapon = player and player:GetWeaponRight()
        if not weapon then
            return false
        end
        return scopeTransmog.forget(weapon:GetItemID())
    end

    -- CET-facing diagnostic selection surface, independent of the native palette.
    local finishes = dofile("finish_api.lua")(reader, weaponData, weaponTransmog, scopeTransmog, {
        GetVariants = function(id)
            return SSInventoryVariants.GetVariants(id)
        end,
        GetVariantsById = function(id)
            return SSInventoryVariants.GetVariantsById(id)
        end,
        GetIconicVariantsById = function(id)
            return SSInventoryVariants.GetIconicVariantsById(id)
        end,
        GetIconicVariants = function(id)
            return SSInventoryVariants.GetIconicVariants(id)
        end,
        AttachmentVariants = function(id)
            return SSAttachmentCatalogue.Variants(id)
        end,
        AttachmentCandidates = function(id)
            return SSAttachmentCatalogue.Options(id, false)
        end,
    }, muzzleTransmog)
    mod.weapon_looks = finishes.weapon_looks
    mod.weapon_skin = function(...)
        if not intervention then
            return { ok = false, message = "Engine intervention disabled; enable explicitly first." }
        end
        return finishes.weapon_skin(...)
    end
    mod.scope_looks = finishes.scope_looks
    mod.scope_diagnostics = finishes.scope_diagnostics
    mod.scope_skin = function(...)
        if not intervention then
            return { ok = false, message = "Engine intervention disabled; enable explicitly first." }
        end
        return finishes.scope_skin(...)
    end

    mod.muzzle_looks = finishes.muzzle_looks
    mod.muzzle_skin = function(...)
        if not intervention then
            return { ok = false, message = "Engine intervention disabled; enable explicitly first." }
        end
        return finishes.muzzle_skin(...)
    end
    local palette = dofile("palette_bridge.lua")(
        reader,
        weaponData,
        weaponTransmog,
        scopeTransmog,
        utils,
        logging,
        muzzleTransmog
    )

    local settings = dofile("settings_bridge.lua")(function()
        return Game.GetScriptableServiceContainer():GetService(CName.new("SSPaletteService"))
    end, logging.configure, weaponRefresh.animation)

    local function syncNativeIntervention(value, early)
        local container = Game.GetScriptableSystemsContainer()
        local system = container and container:Get("SSRuntimeWeaponSystem")
        if not system then
            return
        end
        if early then
            system:SetInterventionPolicy(value)
        elseif system.SetInterventionEnabled then
            system:SetInterventionEnabled(value)
        end
    end
    -- One event schedules work; no engine calls when the consumers are idle.
    local runtimeEvents
    local eventStatus = { hooks = {}, signals = 0, last = nil, available = false }
    local function invalidateRuntime(reason)
        if not intervention then
            return
        end
        eventStatus.signals = eventStatus.signals + 1
        eventStatus.last = reason
        weaponTransmog.invalidate()
        scopeTransmog.invalidate()
        muzzleTransmog.invalidate()
        weaponDecals.invalidate()
        weaponRefresh.invalidate()
    end
    mod.runtime_event_status = function()
        return {
            available = eventStatus.available,
            hooks = eventStatus.hooks,
            signals = eventStatus.signals,
            last = eventStatus.last,
            preview = { scope = scopeTransmog.previewStatus, muzzle = muzzleTransmog.previewStatus },
            work = {
                weapon = weaponTransmog.workCount or 0,
                scope = scopeTransmog.workCount or 0,
                muzzle = muzzleTransmog.workCount or 0,
                decals = weaponDecals.workCount or 0,
                refresh = weaponRefresh.workCount or 0,
            },
        }
    end

    local function installRuntimeEvents()
        local function hook(name, cls, method, cb)
            local ok = pcall(ObserveAfter, cls, method, cb)
            eventStatus.hooks[name] = ok
            return ok
        end
        local signalHook = hook("native", "SSRuntimeEvents", "Signal", function(_, reason)
            local name = iron.name(reason)
            if name == "session-start" then
                -- A freshly loaded ScriptableSystem defaults off; authorize its native
                -- restoration before assembly starts, respecting console opt-out.
                syncNativeIntervention(intervention, true)
            elseif name == "session-end" then
                attachmentChanges.clear()
                weaponTransmog.cancel()
                scopeTransmog.cancel()
                muzzleTransmog.cancel()
                weaponDecals.cancelDispatch()
                weaponRefresh.reset_session()
            else
                if name == "session-ready" then
                    syncNativeIntervention(intervention)
                    if intervention then
                        palette.ready(true)
                        settings.invalidate()
                    end
                end
                invalidateRuntime(name)
            end
        end)
        local container = Game.GetScriptableServiceContainer()
        runtimeEvents = container and container:GetService(CName.new("SSRuntimeEvents"))
        eventStatus.available = signalHook and runtimeEvents and runtimeEvents:Start() == true
            or false
        -- Inventory selection, equipment changes and menu edges can leave the
        -- same entity mounted. They are separate from native assembly signals.
        for _, row in ipairs({
            { "menu", "gameuiPopupsManager", "OnMenuUpdate" },
            { "chooser", "InventoryItemModeLogicController", "OnItemChooserItemChanged" },
            { "item-mode", "gameuiInventoryGameController", "OpenItemMode" },
            { "overview", "gameuiInventoryGameController", "OpenDefaultMode" },
            { "item-mode-end", "InventoryItemModeLogicController", "OnUninitialize" },
            { "equip", "EquipmentSystemPlayerData", "EquipItem" },
            { "unequip", "EquipmentSystemPlayerData", "UnequipItem" },
        }) do
            local name = row[1]
            hook(name, row[2], row[3], function()
                invalidateRuntime(name)
            end)
        end
        attachmentChanges.onComplete = function(status)
            -- A terminal native abort may leave a perfectly current preview mounted.
            -- Reconcile once through the same identity checks, never restart a job.
            if status == "reconciled" or status == "native-aborted" then
                invalidateRuntime("attachment")
            end
        end
        hook("settings", "SSUserSettings", "OnModSettingsChange", settings.invalidate)
        return eventStatus.available
    end

    -- Default-on after successful initialization; explicit off remains diagnostic.
    function mod.engine_intervention_enable(value)
        interventionWanted = value == true
        if value ~= true then
            intervention = false
            if runtimeEvents then
                runtimeEvents:SetEnabled(false)
            end
            attachmentChanges.clear()
            weaponTransmog.cancel()
            scopeTransmog.cancel()
            muzzleTransmog.cancel()
            palette.ready(false)
            mod.weapon_refresh_enable(false)
            mod.weapon_decals_enable(false)
            mod.weapon_geometry_enable(false)
            mod.weapon_resolver_enable(false)
            syncNativeIntervention(false)
            return false
        end
        if intervention then
            return true
        end
        if not catalogueReady then
            return false
        end
        if not eventStatus.available then
            return false
        end
        if not mod.weapon_decals_enable(true) then
            mod.engine_intervention_enable(false)
            return false
        end
        mod.weapon_refresh_enable(true)
        intervention = true
        runtimeEvents:SetEnabled(true)
        palette.ready(true)
        syncNativeIntervention(true, not Game.GetPlayer())
        settings.invalidate()
        invalidateRuntime("enabled")
        return true
    end
    function mod.engine_intervention_status()
        return intervention
    end
    -- Explicit test convenience; no automatic game option writes.
    local quietWorld
    function mod.debug_test_environment(action)
        if not quietWorld then
            quietWorld = library.debugWorld(GameOptions, function()
                return mod.engine_intervention_enable(false)
            end)
        end
        return quietWorld.format(quietWorld.run(action))
    end

    local function guarded(label, fn, ...)
        local ok, err = pcall(fn, ...)
        if not ok then
            logging.warn("lifecycle", label .. ": " .. tostring(err))
        end
    end
    lifecycle.init = function()
        guarded("attachment callbacks", attachmentChanges.install)
        guarded("refresh hook", weaponRefresh.install_hooks)
        guarded("resolver hooks", weaponResolver.install_hooks)
        mod.ready = true
        local ok, available = pcall(installRuntimeEvents)
        if ok and available then
            local started, err = pcall(weaponCatalogue.start)
            if not started then
                logging.warn("catalogue", "startup failed: " .. tostring(err))
                weaponCatalogue.abort()
            end
            catalogueReady = weaponCatalogue.done()
            if catalogueReady then
                guarded("default intervention", mod.engine_intervention_enable, true)
            end
        else
            catalogueReady = true
            logging.warn(
                "lifecycle",
                "Runtime events unavailable; intervention remains disabled: " .. tostring(available)
            )
        end
        guarded("user settings", settings.tick, 0, true)
        logging.trace("lifecycle", "Skin Shaker runtime ready")
    end
    lifecycle.update = function(dt)
        if not mod.ready then
            return
        end
        if not catalogueReady then
            local ok, done = pcall(weaponCatalogue.tick, dt)
            if not ok then
                logging.warn("catalogue", "startup failed: " .. tostring(done))
                weaponCatalogue.abort()
                done = true
            end
            if not done then
                return
            end
            catalogueReady = true
            if interventionWanted then
                guarded("default intervention", mod.engine_intervention_enable, true)
            end
        end
        guarded("user settings", settings.tick, dt)
        guarded("lifecycle observer", observer.tick, dt)
        attachmentChanges.flush() -- one-shot dispatch only when an event queued a job
        guarded("palette selection", palette.tick, dt)
        if intervention then
            guarded("scope updates", scopeTransmog.tick, dt)
            guarded("muzzle updates", muzzleTransmog.tick, dt)
            guarded("weapon runtime", weaponTransmog.tick, dt)
            guarded("decal updates", weaponDecals.tick, dt)
            guarded("refresh updates", weaponRefresh.tick, dt)
        elseif weaponRefresh.isFast and weaponRefresh.isFast() then
            -- Do not strand an already-started detach/holster operation on disable.
            guarded("refresh cleanup", weaponRefresh.tick, dt)
        end
    end
    lifecycle.shutdown = function()
        guarded("observer shutdown", observer.stop)
        if runtimeEvents then
            guarded("runtime event shutdown", function()
                runtimeEvents:Stop()
            end)
        end
        guarded("native shutdown", syncNativeIntervention, false)
        attachmentChanges.clear()
        guarded("palette shutdown", palette.ready, false)
        if intervention then
            guarded("decal cleanup", weaponDecals.clear)
        end
        guarded("resolver shutdown", weaponResolver.shutdown)
        mod.ready = false
    end
end -- wire

registerForEvent("onInit", function()
    local ok, library = pcall(GetMod, "IronFixer")
    if not ok or not library then
        logging.warn(
            "lifecycle",
            "IronFixer is missing; install both CET folders from the runtime package"
        )
        return
    end
    local wired, err = pcall(wire, library)
    if not wired then
        logging.warn("lifecycle", "IronFixer wiring failed: " .. tostring(err))
        return
    end
    lifecycle.init()
end)
registerForEvent("onUpdate", function(dt)
    if mod.ready and lifecycle.update then
        lifecycle.update(dt)
    end
end)
registerForEvent("onShutdown", function()
    if mod.ready and lifecycle.shutdown then
        lifecycle.shutdown()
    end
end)
return mod
