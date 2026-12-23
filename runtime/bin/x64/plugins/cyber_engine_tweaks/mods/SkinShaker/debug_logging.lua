-- CET's per-mod logfile is the sole sink. Never replace the global print.
-- Debug settings are independent of saves and survive a game restart.
local Logging = {}
local categories = {
    "assembly",
    "catalogue",
    "geometry",
    "inventory",
    "ironfixer",
    "lifecycle",
    "refresh",
    "resolver",
    "scope",
    "weapon",
}
local valid = {}
for _, name in ipairs(categories) do
    valid[name] = true
end

function Logging.new(sink, settingsPath)
    local enabled, selected = false, {}
    local recent, recentCount = {}, 0
    local self = {}
    local function emit(level, category, message)
        if not sink then
            return false
        end
        local ok, result = pcall(
            sink,
            level,
            "[SkinShaker][" .. category .. "][" .. level .. "] " .. tostring(message)
        )
        return ok and result ~= false
    end
    local function names()
        local result = {}
        for _, name in ipairs(categories) do
            if selected[name] then
                result[#result + 1] = name
            end
        end
        return result
    end
    local function status()
        local values = names()
        return "debug="
            .. (enabled and "on" or "off")
            .. " | categories="
            .. (#values == 0 and "all" or table.concat(values, ","))
    end
    self.status = status
    local function parse(list)
        local result = {}
        for _, name in ipairs(list) do
            if not valid[name] then
                return nil, "unknown debug category: " .. tostring(name)
            end
            result[name] = true
        end
        return result
    end
    if settingsPath then
        pcall(function()
            local file = io.open(settingsPath, "r")
            if not file then
                return
            end
            local text = file:read(2048) or ""
            file:close()
            local flag, list = text:match("^enabled=([01])\ncategory=([%a,]*)")
            if flag then
                local entries = {}
                for name in list:gmatch("[^,]+") do
                    entries[#entries + 1] = name
                end
                local parsed = parse(entries)
                if parsed then
                    selected = parsed
                    enabled = flag == "1"
                end
            end
        end)
    end
    function self.isEnabled(category)
        return enabled
            and (
                next(selected) == nil
                or selected[category] == true
                or (category == "ironfixer" and selected.resolver == true)
            )
    end
    function self.trace(category, message)
        if self.isEnabled(category) then
            return emit("debug", category, message)
        end
        return false
    end
    -- Exceptional failures remain visible even in a quiet release build.
    -- Repeated identical reports are bounded to one per 10-second window.
    local function issue(level, category, message)
        local key = level .. ":" .. category .. ":" .. tostring(message)
        local now = os.time()
        if recent[key] and now - recent[key] < 10 then
            return false
        end
        if not recent[key] then
            if recentCount >= 128 then
                recent, recentCount = {}, 0
            end
            recentCount = recentCount + 1
        end
        recent[key] = now
        return emit(level, category, message)
    end
    function self.warn(category, message)
        return issue("warn", category, message)
    end
    function self.error(category, message)
        return issue("error", category, message)
    end
    -- A deliberately invoked diagnostic is not subject to the debug filter.
    function self.manual(category, message)
        return emit("info", category, message)
    end
    function self.configure(value, ...)
        if value == nil then
            return status()
        end
        if type(value) ~= "boolean" then
            return false, "expected true or false"
        end
        local args = { ... }
        local parsed, err = parse(args)
        if not parsed then
            return false, err
        end
        if #args > 0 or value then
            selected = parsed
        end
        enabled = value
        if settingsPath then
            local ok, written = pcall(function()
                local file = io.open(settingsPath, "w")
                if not file then
                    return false
                end
                local result = file:write(
                    "enabled="
                        .. (enabled and "1" or "0")
                        .. "\ncategory="
                        .. table.concat(names(), ",")
                        .. "\n"
                )
                local closed = file:close()
                return result ~= nil and closed ~= nil
            end)
            if not ok or not written then
                self.warn("lifecycle", "debug settings could not be saved")
                return status() .. " | session only (settings not saved)"
            end
        end
        self.manual("lifecycle", status())
        return status()
    end
    return self
end
return Logging
