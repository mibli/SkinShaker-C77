-- Manual CET option overrides, never invoked on load or by a worker.
-- Get returns "" for absent options; do not mistake GetBool's false for presence.
return function(options, disable)
    options = options or {}
    local D = {}
    local rows = {
        { "Crowd", "Enabled", "false" },
        { "Crowd", "EnablePedestrians", "false" },
        { "Crowd", "EnableVehicles", "false" },
        { "Traffic", "StopSpawn", "true" },
        { "Crowd", "BaseParkedCarProbability", "0" },
    }
    local saved = {}
    local function equivalent(a, b)
        return a == b or (tonumber(a) ~= nil and tonumber(a) == tonumber(b))
    end
    local function read(r)
        local ok, v = pcall(options.Get, r[1], r[2])
        if ok and type(v) == "string" and v ~= "" then
            return v
        end
    end
    local function write(r, v)
        local ok = pcall(options.Set, r[1], r[2], v)
        local actual = read(r)
        return ok and equivalent(actual, v), actual
    end
    function D.run(action)
        local out = {}
        if action == "quiet" then
            local ok, result = pcall(disable)
            out.intervention = ok and result == false and "disabled" or "unconfirmed"
            if out.intervention ~= "disabled" then
                return out
            end
        elseif action ~= "restore" and action ~= "status" then
            return { error = "expected quiet, restore or status" }
        end
        out.options = {}
        for i, r in ipairs(rows) do
            local current = read(r)
            local entry = {
                option = r[1] .. "/" .. r[2],
                current = current,
                saved = saved[i],
                desired = r[3],
            }
            if not current then
                entry.status = "unavailable"
            elseif action == "quiet" then
                -- Preserve the first baseline, even if a failed write was partial.
                if saved[i] == nil then
                    saved[i] = current
                end
                entry.saved = saved[i]
                if equivalent(current, r[3]) then
                    entry.status = "already-quiet"
                else
                    local success, actual = write(r, r[3])
                    entry.current = actual
                    entry.status = success and "quiet" or "unconfirmed"
                end
            elseif action == "restore" then
                if saved[i] == nil then
                    entry.status = "no-baseline"
                elseif equivalent(current, saved[i]) then
                    saved[i] = nil
                    entry.status = "already-restored"
                elseif not equivalent(current, r[3]) then
                    entry.status = "external-change-preserved"
                else
                    local success, actual = write(r, saved[i])
                    entry.current = actual
                    entry.status = success and "restored" or "unconfirmed"
                    if success then
                        saved[i] = nil
                    end
                end
            else
                entry.status = "observed"
            end
            out.options[#out.options + 1] = entry
        end
        return out
    end
    function D.format(report)
        local lines = {}
        if report.error then
            return report.error
        end
        if report.intervention then
            lines[#lines + 1] = "Intervention: " .. report.intervention
        end
        for _, r in ipairs(report.options or {}) do
            lines[#lines + 1] = r.option
                .. " | "
                .. r.status
                .. " | current="
                .. tostring(r.current)
                .. " | prior="
                .. tostring(r.saved)
        end
        return table.concat(lines, "\n")
    end
    return D
end
