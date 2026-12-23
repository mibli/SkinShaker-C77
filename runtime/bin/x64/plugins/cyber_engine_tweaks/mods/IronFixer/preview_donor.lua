-- Native donor acquisition only. No mesh construction, destination mutation,
-- saved preferences, resource cache, periodic scanning or onUpdate hook.
-- Consumer is synchronous and must copy what it needs before returning.
return function(ports)
    ports = ports or {}
    local D, active, closing, installed, sequence = {}, nil, nil, false, 0
    local last, lastMismatches = "idle", 0
    local finishing, idleCallback, pendingIdle = false, nil, false
    local function signalIdle()
        if not active and not closing and not finishing and not pendingIdle and idleCallback then
            pcall(idleCallback)
        end
    end
    function D.onIdle(callback)
        idleCallback = callback
    end

    local function service()
        local c = Game.GetScriptableServiceContainer()
        return c and c:GetService(CName.new("IFNativePreviewDonor"))
    end
    local function inventoryHost()
        local s = SSSelectionService.Get()
        return s and s:GetItemModeController()
    end
    local function expected(source)
        return Game.GetTransactionSystem():CreatePreviewItemID(source)
    end
    local function notification(id, marker)
        local data = NewObject("InventoryItemPreviewData")
        data.itemID = id
        data.itemName = marker
        data.queueName = CName.new("modal_popup_fullscreen")
        data.notificationName =
            CName.new("base\\gameplay\\gui\\widgets\\notifications\\item_preview.inkwidget")
        data.isBlocking = false
        data.useCursor = false
        return data
    end
    local function notify(job, status, detail)
        last = status .. (detail and (": " .. tostring(detail)) or "")
        local cb = job.done
        job.done = nil
        if cb then
            pcall(cb, status, detail)
        end
    end
    local function finish(job, status, detail)
        if active ~= job then
            return
        end
        active = nil
        finishing = true
        job.finishing = true
        -- Close only the notification whose marker we supplied. Release native
        -- references before collecting, as in the proven legacy close path.
        local errors = {}
        local function attempt(label, action)
            local ok, err = pcall(action)
            if not ok then
                errors[#errors + 1] = label .. ": " .. tostring(err)
            end
        end
        if job.armed then
            attempt("identity diagnostics", function()
                lastMismatches = job.service:Mismatches()
            end)
            attempt("disarm", function()
                job.service:Disarm()
            end)
        end
        local token = job.token
        if (token or job.controller) and not job.closed then
            closing = job
        end
        if job.controller and not job.closed then
            attempt("token", function()
                token = job.controller.data.token or token
            end)
            attempt("clear", function()
                job.controller:ClearPreview()
            end)
        end
        if token and not job.closed then
            attempt("close", function()
                token:TriggerCallback(nil)
            end)
        end
        job.controller, job.data, job.token, job.service, job.entity, job.consume =
            nil, nil, nil, nil, nil, nil
        token = nil
        if closing == job then
            attempt("release", ports.collect or function()
                collectgarbage("collect")
            end)
        end
        if #errors > 0 then
            status, detail = "cleanup-failed", table.concat(errors, "; ")
        end
        notify(job, status, detail)
        finishing = false
        signalIdle()
    end

    -- Both the marker-confirmed controller and native ready callback must
    -- have arrived; ShowGameNotification may invoke either synchronously.
    local function deliver(job)
        if
            active ~= job
            or job.opening
            or job.delivering
            or not job.controller
            or not job.entity
        then
            return
        end
        job.delivering = true
        local entity = job.entity
        job.entity = nil
        local ok, result = pcall(job.consume, entity)
        entity = nil
        if not ok then
            finish(job, "consumer-error", result)
        elseif result == false then
            finish(job, "rejected")
        else
            finish(job, "completed")
        end
    end

    function D.install()
        if installed then
            return true
        end
        local observeAfter, observeBefore =
            ports.after or ObserveAfter, ports.before or ObserveBefore
        observeAfter("ItemPreviewGameController", "OnInitialize", function(controller)
            local job = active or closing
            if not job or not controller.data or controller.data.itemName ~= job.marker then
                return
            end
            if closing == job then
                -- A notification may initialize after an early cancel. It is still
                -- ours; hide and close it without reviving the completed request.
                pcall(function()
                    local root = controller:GetRootWidget()
                    root:SetVisible(false)
                    root:SetOpacity(0)
                    controller:DisableCamera()
                    local token = controller.data.token
                    controller:ClearPreview()
                    if token then
                        token:TriggerCallback(nil)
                    end
                end)
                return
            end
            job.controller = controller
            local ok, err = pcall(function()
                local root = controller:GetRootWidget()
                root:SetVisible(false)
                root:SetOpacity(0)
                controller:DisableCamera()
            end)
            if not ok then
                job.error = err
                if not job.opening then
                    finish(job, "hide-failed", err)
                end
                return
            end
            deliver(job)
        end)
        observeBefore("ItemPreviewGameController", "OnUninitialize", function(controller)
            local job = active or closing
            if not job or not controller.data or controller.data.itemName ~= job.marker then
                return
            end
            job.closed, job.controller = true, nil
            pendingIdle = true
            if closing == job then
                closing = nil
            end
            if active == job and not job.opening then
                finish(job, "closed-before-ready")
            end
        end)
        observeAfter("ItemPreviewGameController", "OnUninitialize", function()
            if pendingIdle then
                pendingIdle = false
                signalIdle()
            end
        end)
        observeAfter("IFNativePreviewDonor", "Ready", function(native, entity)
            local job = active
            if not job or job.finishing or job.entity then
                return
            end
            -- A native service gates the exact preview ItemID and both lifecycle
            -- callbacks. The controller marker gates notification ownership.
            job.entity = entity
            deliver(job)
        end)
        observeAfter("IFNativePreviewDonor", "Aborted", function(native, reason)
            local job = active
            if not job then
                return
            end
            if job.opening then
                job.error = tostring(reason)
            else
                finish(job, "aborted", reason)
            end
        end)
        installed = true
        return true
    end

    -- Explicit selection. Caller passes a body source ItemID (or a prepared
    -- appearance donor), not a destination entity or manually composed preview.
    function D.request(source, consume, done)
        if active or closing or finishing then
            return false, "donor-busy"
        end
        if not installed then
            return false, "install-hooks-first"
        end
        if not source or type(consume) ~= "function" then
            return false, "invalid-request"
        end
        local ok, host, native, id = pcall(function()
            return (ports.host or inventoryHost)(),
                (ports.service or service)(),
                (ports.expected or expected)(source)
        end)
        if not ok or not host or not native or not id then
            return false, "donor-host-or-identity-unavailable"
        end
        sequence = sequence + 1
        local job = {
            service = native,
            marker = "IF_NATIVE_DONOR_" .. sequence,
            consume = consume,
            done = done,
            opening = true,
        }
        active = job
        last, lastMismatches = "opening", 0
        local opened, err = pcall(function()
            if not native:Arm(id) then
                error("native callback registration or preview identity unavailable")
            end
            job.armed = true
            job.data = (ports.notification or notification)(id, job.marker)
            job.token = host:ShowGameNotification(job.data)
            if not job.token then
                error("notification unavailable")
            end
        end)
        job.opening = false
        if not opened or job.error or job.closed then
            finish(job, "request-failed", err or job.error or "closed during opening")
            return false, last
        end
        deliver(job)
        if active == job then
            last = "awaiting-native-assembly"
        end
        return true, last
    end

    function D.cancel()
        if active then
            finish(active, "cancelled")
            return true
        end
        return false
    end
    function D.status()
        return {
            status = last,
            active = active ~= nil or finishing,
            closing = closing ~= nil,
            mismatches = active and active.service and active.service:Mismatches()
                or lastMismatches,
        }
    end
    return D
end
