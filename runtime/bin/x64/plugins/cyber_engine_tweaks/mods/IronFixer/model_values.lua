-- Value-only diagnostic primitives. No game calls at module load.
-- "unavailable" means nil in this view; it does not prove a field is absent
-- in the authored/cooked resource. Empty arrays and false/zero are values.
return function(core)
    local V = {}

    function V.capture(read, convert)
        local ok, raw = pcall(read)
        if not ok then
            return { status = "error", detail = tostring(raw) }
        end
        if raw == nil then
            return { status = "unavailable" }
        end
        local converted, value = pcall(convert or V.scalar, raw)
        if not converted then
            return { status = "invalid", detail = tostring(value) }
        end
        if value == nil then
            return { status = "invalid", detail = "unsupported value" }
        end
        return { status = "available", value = value }
    end

    function V.scalar(raw)
        local kind = type(raw)
        if kind == "string" or kind == "boolean" or kind == "number" then
            return raw
        end
        -- CET uints may be cdata. Do not retain native objects or stringify a
        -- pointer into an identity. Accept only the explicit integer notation.
        return V.uint(raw)
    end

    function V.uint(raw)
        if type(raw) == "number" then
            if raw < 0 or raw % 1 ~= 0 then
                return nil
            end
            if raw > 9007199254740991 and not (math.type and math.type(raw) == "integer") then
                return nil
            end
            if raw <= 9007199254740991 then
                return string.format("%.0f", raw)
            end
        end
        local digits = tostring(raw):gsub("[Uu][Ll][Ll]$", "")
        if digits:match("^%d+$") then
            return digits
        end
    end

    function V.name(raw)
        local label = core.name(raw)
        if type(raw) == "string" then
            return { label = raw, key = "label:" .. raw }
        end
        local h = V.capture(function()
            return raw.hash
        end, V.uint)
        local lo = V.capture(function()
            return raw.hash_lo
        end, V.uint)
        local hi = V.capture(function()
            return raw.hash_hi
        end, V.uint)
        local key
        if h.value then
            key = "hash:" .. h.value
        elseif lo.value and hi.value then
            key = "words:" .. hi.value .. ":" .. lo.value
        elseif label ~= "" then
            key = "label:" .. label
        end
        return {
            label = label ~= "" and label or nil,
            key = key,
            hash = h,
            hashLow = lo,
            hashHigh = hi,
        }
    end

    function V.record(raw)
        if type(raw) == "string" then
            return { label = raw, key = "label:" .. raw }
        end
        local hash = V.capture(function()
            return raw.hash
        end, V.uint)
        local length = V.capture(function()
            return raw.length
        end, V.uint)
        local label = core.name(raw)
        return {
            label = label ~= "" and label or nil,
            hash = hash,
            length = length,
            key = hash.value and length.value and hash.value .. ":" .. length.value or nil,
        }
    end

    local function coordinates(raw, keys)
        local result = {}
        for _, key in ipairs(keys) do
            local value = raw[key]
            if type(value) ~= "number" or value ~= value or math.abs(value) == math.huge then
                return nil
            end
            result[key] = value
        end
        return result
    end

    function V.vector3(raw)
        return coordinates(raw, { "x", "y", "z" })
    end
    function V.vector4(raw)
        return coordinates(raw, { "x", "y", "z", "w" })
    end
    function V.quaternion(raw)
        return coordinates(raw, { "i", "j", "k", "r" })
    end

    -- A detached value, never a native binding, token or component handle.
    function V.pose(raw)
        return {
            position = V.field(raw, "Translation", V.vector4),
            rotation = V.field(raw, "Rotation", V.quaternion),
            scale = V.field(raw, "Scale", V.vector4),
        }
    end

    function V.enum(raw)
        local value = V.scalar(raw)
        if value ~= nil then
            return value
        end
        -- CET enum labels include type and member. Do not retain userdata addresses.
        local text = tostring(raw)
        if text:match("^%w[%w_]*%s*:%s*[%w_]+%s*%(%-?%d+%)$") then
            return text
        end
    end

    function V.array(raw, convert)
        if type(raw) ~= "table" then
            return nil
        end
        local values, extent = {}, 0
        for i in pairs(raw) do
            if type(i) ~= "number" or i < 1 or i % 1 ~= 0 or i > 65536 then
                return nil
            end
            if i > extent then
                extent = i
            end
        end
        -- Do not let ipairs silently discard later entries after an unreadable
        -- or sparse occurrence. The public arrays are expected to be 1-based.
        for i = 1, extent do
            values[i] = V.capture(function()
                return raw[i]
            end, function(value)
                return (convert or V.scalar)(value, i)
            end)
        end
        return values
    end

    function V.list(convert)
        return function(raw)
            return V.array(raw, convert)
        end
    end

    function V.field(object, key, convert)
        return V.capture(function()
            return object[key]
        end, convert)
    end

    function V.value(field)
        if field and field.status == "available" then
            return field.value
        end
    end

    -- A deterministic formatter for plain snapshots only. No handle or table
    -- address is emitted as an identity. Also used for multiset comparisons.
    local function render(value, indent, lines)
        if type(value) ~= "table" then
            return type(value) == "string" and string.format("%q", value) or tostring(value)
        end
        local keys = {}
        for k in pairs(value) do
            keys[#keys + 1] = k
        end
        table.sort(keys, function(a, b)
            if type(a) == type(b) then
                return a < b
            end
            return type(a) < type(b)
        end)
        if #keys == 0 then
            return "{}"
        end
        lines[#lines + 1] = "{"
        for _, k in ipairs(keys) do
            local prefix = indent .. "  " .. tostring(k) .. ": "
            local n = #lines
            local scalar = render(value[k], indent .. "  ", lines)
            if scalar then
                lines[#lines + 1] = prefix .. scalar
            else
                lines[n + 1] = prefix .. lines[n + 1]
            end
        end
        lines[#lines + 1] = indent .. "}"
    end
    function V.format(snapshot)
        local lines = {}
        local scalar = render(snapshot, "", lines)
        return scalar or table.concat(lines, "\n")
    end

    return V
end
