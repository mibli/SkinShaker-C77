-- SkinShaker's exact-item refresh queue and ownership policy.
return function(Refresh)
    local M = {}
    function M.new(runtime, utils, logger)
        local enabled, job, elapsed = false, nil, 0
        local waiting, sequence = {}, 0 -- exact item keys; one active transition at a time
        local animation, lastGameplay = "instant", nil
        local fastFor, dirty = 0, true
        local function log(s, warning)
            if logger then
                if warning then
                    logger.warn("refresh", s)
                else
                    logger.trace("refresh", s)
                end
            else
                print("[SkinShaker] Weapon refresh: " .. s)
            end
        end
        local function key(id)
            return id and ItemID.IsValid(id) and utils.item_instance_key(id) or ""
        end
        local function entity(w)
            return w and tostring(w:GetEntityID().hash) or ""
        end
        local function context()
            local p = Game.GetPlayer()
            local c = Game.GetScriptableSystemsContainer()
            local es = c and c:Get("EquipmentSystem")
            local e = p and es and es:GetPlayerData(p)
            local ts = Game.GetTransactionSystem()
            local extras = c and c:Get("SSWeaponRefreshService")
            if p and es and e and ts then
                return p, es, e, ts, extras
            end
        end
        local function itemAt(e, s)
            return e:GetItemInEquipSlot(gamedataEquipmentArea.Weapon, s)
        end
        local function finish(reason)
            if reason then
                log(reason)
            end
            if job and job.stage ~= "waiting" then
                fastFor = 0.35
            end
            if job and waiting[job.key] == job then
                waiting[job.key] = nil
            end
            job = nil
            if next(waiting) then
                dirty = true
            end
        end
        local function hand(p)
            local w = p:GetWeaponRight()
            return w and key(w:GetItemID()) or "", w
        end
        local function left_hand(p, ts)
            local w = ts:GetItemInSlot(p, TweakDBID.new("AttachmentSlots.WeaponLeft"))
            return w and key(w:GetItemID()) or ""
        end
        local self = {}
        function self.invalidate()
            dirty = true
        end
        function self.reset_session()
            job, elapsed, lastGameplay, fastFor, waiting, sequence, dirty =
                nil, 0, nil, 0, {}, 0, true
        end
        function self.isFast()
            return fastFor > 0
                or (job ~= nil and (job.stage ~= "waiting" or job.previewPending == true))
        end
        function self.animation(mode)
            if mode ~= nil then
                if mode ~= "instant" and mode ~= "normal" and mode ~= "first_equip" then
                    return false
                end
                animation = mode
            end
            return animation
        end
        function self.enable(value)
            enabled = value == true
            dirty = enabled
            -- Do not abandon a request after it detached a preview or holstered a weapon.
            if not enabled then
                for k, v in pairs(waiting) do
                    if v ~= job or (v.stage == "waiting" and not v.previewPending) then
                        waiting[k] = nil
                    end
                end
                if job and job.stage == "waiting" and not job.previewPending then
                    finish()
                end
            end
            return enabled
        end
        function self.noteSelection(id)
            dirty = true
            local k = key(id)
            for otherKey, v in pairs(waiting) do
                if otherKey ~= k and v.stage == "waiting" then
                    v.origin = "restore"
                    v.mode = "instant"
                end
            end
        end
        function self.isPending(id, variant)
            local k = key(id)
            local v = waiting[k]
            return (v and v.variant == variant)
                or (job and job.key == k and job.variant == variant)
                or false
        end
        function self.queue(id, variant, expected, origin)
            if not enabled or (not runtime.menuOpen() and origin ~= "restore") or key(id) == "" then
                return false
            end
            local p, es, e, ts = context()
            if not p or not ts:HasItem(p, id) then
                return false
            end
            local s = e:GetSlotIndex(id)
            if type(s) ~= "number" or s < 0 or s > 2 or key(itemAt(e, s)) ~= key(id) then
                return false
            end
            local k = key(id)
            local existing = waiting[k]
            -- Passive recovery must not replace an already queued explicit selection.
            if
                origin == "restore"
                and existing
                and existing.variant == variant
                and existing.slot == s
            then
                return true
            end
            if origin ~= "restore" then
                -- Only the newest intentional selection may automatically draw a gun.
                -- Older requests stay pending, but never interrupt the current weapon.
                self.noteSelection(id)
            end
            local prior = runtime.menuOpen()
                    and lastGameplay
                    and lastGameplay.owner == entity(p)
                    and lastGameplay
                or nil
            local before = prior and prior.held or hand(p)
            local leftBefore = prior and prior.left or left_hand(p, ts)
            sequence = sequence + 1
            waiting[k] = {
                id = id,
                key = k,
                variant = variant,
                expected = expected or {},
                slot = s,
                owner = entity(p),
                stage = "waiting",
                age = 0,
                sequence = sequence,
                wasHeld = before ~= "" or leftBefore ~= "",
                heldKnown = prior ~= nil or before ~= "" or leftBefore ~= "",
                beforeKey = before,
                beforeLeft = leftBefore,
                origin = origin,
                forcePreview = origin == "reset",
                mode = origin == "restore" and "instant" or animation,
            }
            log("queued slot " .. s .. " for one refresh")
            if not job then
                job = waiting[k]
            end
            dirty = true
            return true
        end
        local missing = Refresh.missing
        local function preview_step(p, ts, menu)
            if job.previewPending then
                if not menu then
                    job.previewPending = nil
                    return
                end
                local w, puppet = runtime.preview()
                if not puppet or entity(puppet) ~= job.previewOwner then
                    job.previewPending = nil
                    return
                end
                -- Do not override a preview that was changed by the inventory UI.
                if w then
                    job.previewPending = nil
                    return
                end
                local result = Refresh.attachPreview(ts, puppet, p, job.previewID)
                job.previewPending = nil
                log(
                    result.ok and "preview reattached"
                        or "preview reattach refused; reopen inventory",
                    result.status == "exception"
                )
                return
            end
            if
                job.previewDone
                or not menu
                or not enabled
                or runtime.current(job.id) ~= job.variant
            then
                return
            end
            local w, puppet = runtime.preview()
            if not w or not puppet then
                return
            end
            local original = runtime.previewOriginalID and runtime.previewOriginalID(w)
            if key(w:GetItemID()) ~= job.key and key(original) ~= job.key then
                return
            end
            job.previewDone = true
            -- Returning to the original finish has no target decal set to compare.
            -- The exact preview still needs a fresh assembly to restore materials.
            if
                not job.forcePreview and (not next(job.expected) or not missing(w, job.expected))
            then
                return
            end
            job.previewID = w:GetItemID()
            job.previewOwner = entity(puppet)
            job.previewPending = true
            local result = Refresh.detachPreview(ts, puppet, p)
            if not result.ok then
                -- If the native call threw after detaching, the next poll can repair it.
                if result.status ~= "exception" then
                    job.previewPending = nil
                end
                log("preview detach refused", result.status == "exception")
            else
                log("preview detached for rebuild")
            end
        end
        local function matching_slot(p, e, ts, v)
            v = v or job
            return v
                and entity(p) == v.owner
                and key(itemAt(e, v.slot)) == v.key
                and ts:HasItem(p, v.id)
        end
        local function prune(p, e, ts)
            for k, v in pairs(waiting) do
                if
                    v.stage == "waiting"
                    and not v.previewPending
                    and entity(p) == v.owner
                    and ts:HasItem(p, v.id)
                    and not matching_slot(p, e, ts, v)
                then
                    local slot = e:GetSlotIndex(v.id)
                    if
                        type(slot) == "number"
                        and slot >= 0
                        and slot <= 2
                        and key(itemAt(e, slot)) == v.key
                    then
                        v.slot = slot
                        log("same item moved to slot " .. slot .. "; kept pending refresh")
                    end
                end
                if not matching_slot(p, e, ts, v) or runtime.current(v.id) ~= v.variant then
                    waiting[k] = nil
                    if v == job and v.stage == "waiting" then
                        job = nil
                    end
                    log("equipment or selection changed; discarded slot " .. v.slot)
                end
            end
            if job and not matching_slot(p, e, ts, job) then
                finish("equipment changed; cancelled")
            end
        end
        local function choose(p, ts, menu, closing)
            if job and job.stage ~= "waiting" then
                return
            end
            if job and job.previewPending and menu then
                return
            end
            if job and job.previewPending then
                job.previewPending = nil
            end
            local current = hand(p)
            local left = left_hand(p, ts)
            if closing and current == "" and lastGameplay and lastGameplay.owner == entity(p) then
                current, left = lastGameplay.held, lastGameplay.left
            end
            local previewKey = ""
            if menu then
                local w = runtime.preview()
                if w then
                    local original = runtime.previewOriginalID and runtime.previewOriginalID(w)
                    previewKey = key(original or w:GetItemID())
                end
            end
            local best, priority = nil, -1
            for _, v in pairs(waiting) do
                if v.stage == "waiting" then
                    local score
                    if menu then
                        score = (previewKey == v.key and not v.previewDone) and 3
                            or (v.origin ~= "restore" and 2 or 1)
                    elseif v.origin ~= "restore" then
                        score = 3
                    elseif left == "" and (current == v.key or current == "") then
                        score = current == v.key and 2 or 1
                    end
                    if
                        score
                        and (score > priority or (score == priority and v.sequence > best.sequence))
                    then
                        best, priority = v, score
                    end
                end
            end
            job = best
            if job and not menu and job.origin == "restore" then
                job.wasHeld = current == job.key
                job.heldKnown = true
                job.beforeKey, job.beforeLeft = current, left
            end
        end
        local function rebuild(p, e, ts)
            if not matching_slot(p, e, ts) then
                finish("equipment changed; cancelled")
                return
            end
            -- Proven in-game: same item, same slot, block active-slot changes.
            -- The weapon stays in its loadout; no RemoveItem/UnequipRequest.
            local result = Refresh.rebuild(e, job.id, job.slot)
            if result.ok then
                log("rebuilt original item in slot " .. job.slot)
            else
                log("in-place rebuild failed: " .. tostring(result.error or result.status), true)
            end
            job.stage = "rebuilding"
            job.age = 0
            job.settleFrames = 0
        end
        local function draw(p, es)
            job.stage = "drawing"
            job.age = 0
            local result = Refresh.draw(p, es, job.id, job.mode)
            if not result.ok then
                finish("draw request unavailable; draw manually")
                return
            end
            log("draw requested (" .. job.mode .. ")")
        end
        function self.tick(dt, closing)
            dt = dt or 0
            fastFor = math.max(0, fastFor - dt)
            if not enabled and not job then
                return
            end
            -- Waiting on a menu or another natural draw is not an active transition.
            -- Only explicit invalidation, a detached preview lease or an active
            -- timed holster/rebuild/draw step can access the engine.
            if
                not closing
                and not dirty
                and (not job or (job.stage == "waiting" and not job.previewPending))
            then
                return
            end
            dirty = false
            self.workCount = (self.workCount or 0) + 1
            local step = closing and 0 or dt
            if not runtime.ready() then
                lastGameplay = nil
                if job then
                    finish("world context lost; cancelled")
                end
                waiting = {}
                return
            end
            local p, es, e, ts, extras = context()
            if not p then
                lastGameplay = nil
                if job then
                    finish("player unavailable; cancelled")
                end
                waiting = {}
                return
            end
            local menu = runtime.menuOpen()
            if closing then
                menu = false
            end
            prune(p, e, ts)
            choose(p, ts, menu, closing)
            if not job then
                if not menu then
                    lastGameplay = { owner = entity(p), held = hand(p), left = left_hand(p, ts) }
                end
                return
            end
            if entity(p) ~= job.owner then
                finish("player changed; cancelled")
                return
            end
            if job.stage == "waiting" then
                if closing then
                    dirty = true
                end
                preview_step(p, ts, menu)
                if not enabled or runtime.current(job.id) ~= job.variant then
                    if not job.previewPending then
                        finish("selection changed; cancelled")
                    end
                    return
                end
                if menu or job.previewPending then
                    return
                end
                if not matching_slot(p, e, ts) then
                    finish("equipment changed; cancelled")
                    return
                end
                local current, held = hand(p)
                local left = left_hand(p, ts)
                -- An intentional selection may replace the previously drawn weapon.
                -- A passive save recovery, however, must not switch weapons for V.
                if
                    job.origin == "restore"
                    and ((current ~= "" and current ~= job.key) or left ~= "")
                then
                    job = nil
                    return -- preserve pending request until a matching natural draw
                end
                if not job.heldKnown and (current ~= "" or left ~= "") then
                    job.wasHeld = true
                end
                if
                    next(job.expected)
                    and current == job.key
                    and not missing(held, job.expected)
                then
                    finish("held weapon already has selected decals")
                    return
                end
                if current ~= "" or left ~= "" or (closing and job.wasHeld) then
                    if not Refresh.holster(extras).ok then
                        -- During the exit callback the game may not yet accept the request;
                        -- retry via the ordinary gameplay-frame path, once the menu closes.
                        if closing then
                            dirty = true
                            return
                        end
                        finish("instant holster refused")
                        return
                    end
                    job.holsteringKey = current ~= "" and current or job.beforeKey
                    job.holsteringLeft = left ~= "" and left or job.beforeLeft
                    job.stage = "holstering"
                    job.age = 0
                    job.emptyAge = 0
                    job.emptyFrames = 0
                    job.repeatHolster = closing and current == ""
                    log("instant holster requested" .. (closing and " at menu exit" or ""))
                elseif not closing then
                    rebuild(p, e, ts)
                end
                return
            end
            -- Do not draw into a newly opened menu. No loadout slot was emptied.
            if menu then
                return
            end
            if not matching_slot(p, e, ts) then
                finish("equipment changed; cancelled")
                return
            end
            local current = hand(p)
            local left = left_hand(p, ts)
            if job.stage == "holstering" then
                if
                    (current ~= "" and current ~= job.holsteringKey)
                    or (left ~= "" and left ~= job.holsteringLeft)
                then
                    finish("weapon changed during rebuild; stopped")
                    return
                end
            elseif (current ~= "" and current ~= job.key) or left ~= "" then
                finish("weapon changed during rebuild; stopped")
                return
            end
            local action, repeatHolster = Refresh.advance(job, step, current, left)
            if repeatHolster then
                -- The old hand can briefly return after menu exit. Reassert only once.
                Refresh.holster(extras)
            end
            if action == "holster-timeout" then
                finish("holster not confirmed; stopped")
            elseif action == "holstered" then
                if not enabled or runtime.current(job.id) ~= job.variant then
                    job.mode = "instant"
                    if job.wasHeld then
                        draw(p, es)
                    else
                        finish("selection changed; left holstered")
                    end
                    return
                end
                rebuild(p, e, ts)
            elseif action == "rebuilt" then
                if not job.wasHeld then
                    if current == job.key then
                        if Refresh.holster(extras).ok then
                            log("restoring originally holstered state")
                        end
                    end
                    finish("original item remains equipped; left holstered")
                elseif current == job.key then
                    finish("original item already drawn; no extra draw")
                else
                    draw(p, es)
                end
            elseif action == "drawn" then
                finish("original item restored to hands")
            elseif action == "draw-timeout" then
                finish("draw not confirmed; draw manually")
            end
        end
        function self.menuUpdate(inMenu)
            dirty = true
            if
                inMenu ~= false
                or not enabled
                or (not job and next(waiting) == nil)
                or (job and job.stage ~= "waiting")
            then
                return
            end
            self.tick(0, true)
        end
        function self.install_hooks()
            ObserveBefore("gameuiPopupsManager", "OnMenuUpdate", function(controller, inMenu)
                if type(inMenu) ~= "boolean" and type(controller) == "boolean" then
                    inMenu = controller
                end
                if type(inMenu) ~= "boolean" then
                    return
                end
                local ok, err = pcall(self.menuUpdate, inMenu)
                if not ok then
                    log("menu exit callback failed: " .. tostring(err), true)
                end
            end)
        end
        return self
    end
    return M
end
