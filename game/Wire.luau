--!native
--!optimize 2
local Wire = {}
local data, at, size = buffer.create(65536), 0, 65536
local function room(n)
	if at + n <= size then return end
	while at + n > size do size *= 2 end
	local more = buffer.create(size)
	buffer.copy(more, 0, data, 0, at)
	data = more
end
local function u8(v) room(1) buffer.writeu8(data, at, v) at += 1 end
local function u32(v) room(4) buffer.writeu32(data, at, v) at += 4 end
local function f32(v) room(4) buffer.writef32(data, at, v) at += 4 end
local function text(s) u32(#s) room(#s) buffer.writestring(data, at, s) at += #s end
local put
function put(v, path)
	local t = typeof(v)
	if v == nil then u8(0) elseif v == true then u8(1) elseif v == false then u8(2)
	elseif t == "number" then
		if v % 1 == 0 and v >= 0 and v < 4294967296 then if v < 256 then u8(3) u8(v) else u8(4) u32(v) end
		else u8(5) room(8) buffer.writef64(data, at, v) at += 8 end
	elseif t == "string" then u8(6) text(v)
	elseif t == "vector" or t == "Vector3" then u8(7) f32(v.X) f32(v.Y) f32(v.Z)
	elseif t == "buffer" then local n = buffer.len(v) u8(8) u32(n) room(n) buffer.copy(data, at, v) at += n
	elseif t == "table" then
		local n, keys = #v, 0
		for k in v do keys += 1 if n == 0 and type(k) ~= "string" then error(`message {path}: a list with gaps would be lost on Roblox`) end end
		if n > 0 then
			if keys ~= n then error(`message {path}: a table with mixed keys would be lost on Roblox`) end
			u8(9) u32(n)
			for i = 1, n do put(v[i], path) end
		else
			u8(10) u32(keys)
			for k, q in v do text(k) put(q, `{path}.{k}`) end
		end
	else error(`message {path}: cannot send a {t}`) end
end
function Wire.pack(v)
	at = 0
	put(v, v.t or "?")
	return data, at
end
local from, pos
local function ru32() local v = buffer.readu32(from, pos) pos += 4 return v end
local function rf32() local v = buffer.readf32(from, pos) pos += 4 return v end
local function rtext() local n = ru32() local s = buffer.readstring(from, pos, n) pos += n return s end
local get
function get()
	local k = buffer.readu8(from, pos)
	pos += 1
	if k == 0 then return nil elseif k == 1 then return true elseif k == 2 then return false
	elseif k == 3 then pos += 1 return buffer.readu8(from, pos - 1) elseif k == 4 then return ru32()
	elseif k == 5 then pos += 8 return buffer.readf64(from, pos - 8) elseif k == 6 then return rtext()
	elseif k == 7 then local x, y, z = rf32(), rf32(), rf32() return Vector3.new(x, y, z)
	elseif k == 8 then local n = ru32() local b = buffer.create(n) buffer.copy(b, 0, from, pos, n) pos += n return b
	elseif k == 9 then local n = ru32() local t = table.create(n) for i = 1, n do t[i] = get() end return t
	elseif k == 10 then local t = {} for _ = 1, ru32() do local key = rtext() t[key] = get() end return t end
	error("broken message")
end
function Wire.unpack(b) from, pos = b, 0 return get() end
return Wire
