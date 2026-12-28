--!native
--!optimize 2
local Mesh = {}
local B = {}
B.__index = B
local V = Vector3.new

function Mesh.new(seed)
	return setmetatable({ p = {}, n = {}, c = {}, t = {}, m = {}, walls = {}, rng = Random.new(seed or 1) }, B)
end

function B:vert(p, n, c)
	local i = #self.p + 1
	self.p[i], self.n[i], self.c[i], self.m[i] = p, n, c, self.mat
	return i
end
function B:face(...)
	local ids = { ... }
	local a, b, c = ids[1], ids[2], ids[3]
	local n = (self.p[b] - self.p[a]):Cross(self.p[c] - self.p[a])
	if n.Magnitude < 1e-9 and ids[4] then n = (self.p[c] - self.p[a]):Cross(self.p[ids[4]] - self.p[a]) end
	local out = n:Dot(self.n[a] + self.n[c]) > 0
	for i = 2, #ids - 1 do table.insert(self.t, out and { a, ids[i], ids[i + 1] } or { a, ids[i + 1], ids[i] }) end
end
local function outline(pts)
	local o = {}
	for i, q in pts do
		local p, r = V(q[1], q[2], 0), q[3]
		if r then
			local a, b = pts[(i - 2) % #pts + 1], pts[i % #pts + 1]
			a, b = V(a[1], a[2], 0) - p, V(b[1], b[2], 0) - p
			local ua, ub = a.Unit, b.Unit
			local half = math.acos(math.clamp(ua:Dot(ub), -1, 1)) / 2
			if half < 1.5 then
				local d = math.min(r / math.tan(half), a.Magnitude * 0.49, b.Magnitude * 0.49)
				local c = p + (ua + ub).Unit * (d / math.cos(half))
				local v0, v1, th = p + ua * d - c, p + ub * d - c, math.pi - 2 * half
				local n = math.max(2, math.ceil(th / 0.42))
				for k = 0, n do table.insert(o, c + (v0 * math.sin((1 - k / n) * th) + v1 * math.sin(k / n * th)) / math.sin(th)) end
				continue
			end
		end
		table.insert(o, p)
	end
	local clean, sum = {}, 0
	for i, p in o do if (p - o[i % #o + 1]).Magnitude > 1e-4 then table.insert(clean, p) end end
	for i, p in clean do local q = clean[i % #clean + 1] sum += p.X * q.Y - q.X * p.Y end
	if sum < 0 then local r = {} for i = #clean, 1, -1 do table.insert(r, clean[i]) end clean = r end
	return clean
end
local function ears(p)
	local left, tris, guard = {}, {}, 0
	for i in p do left[i] = i end
	local function side(a, b, c) return (b.X - a.X) * (c.Y - a.Y) - (b.Y - a.Y) * (c.X - a.X) end
	while #left > 3 and guard < 4000 do
		local cut
		for i = 1, #left do
			guard += 1
			local ia, ib, ic = left[(i - 2) % #left + 1], left[i], left[i % #left + 1]
			local a, b, c = p[ia], p[ib], p[ic]
			if side(a, b, c) > 1e-9 then
				local free = true
				for _, k in left do
					if k ~= ia and k ~= ib and k ~= ic and side(a, b, p[k]) >= 0 and side(b, c, p[k]) >= 0 and side(c, a, p[k]) >= 0 then free = false break end
				end
				if free then table.insert(tris, { ia, ib, ic }) table.remove(left, i) cut = true break end
			end
		end
		if not cut then table.remove(left, 1) end
	end
	if #left == 3 then table.insert(tris, left) end
	return tris
end
function B:plate(cf, pts, width, color, bevel)
	local p = outline(pts)
	local count, half = #p, width / 2
	bevel = math.min(bevel or 0.012, half * 0.9)
	local turn, light = cf - cf.Position, color:Lerp(Color3.new(1, 1, 1), 0.06)
	local edge, inset = {}, {}
	for i in p do local d = p[i % count + 1] - p[i] edge[i] = V(d.Y, -d.X, 0).Unit end
	for i in p do
		local a, b = edge[(i - 2) % count + 1], edge[i]
		local m = a + b
		m = m.Magnitude > 0.01 and m.Unit or b
		inset[i] = p[i] - m * (bevel / math.max(m:Dot(b), 0.4))
	end
	local function soft(i, k)
		local a = edge[k]
		local b = edge[k == i and (i - 2) % count + 1 or i]
		return a:Dot(b) > 0.78 and (a + b).Unit or a
	end
	local function at(x, q) return cf * V(x, q.Y, q.X) end
	local function to(x, n) return (turn * V(x, n.Y, n.X)).Unit end
	for i in p do
		local j = i % count + 1
		local ni, nj = soft(i, i), soft(j, i)
		local w = half - bevel
		self:face(self:vert(at(-w, p[i]), to(0, ni), color), self:vert(at(w, p[i]), to(0, ni), color), self:vert(at(w, p[j]), to(0, nj), color), self:vert(at(-w, p[j]), to(0, nj), color))
		if bevel > 0 then
			for x = -1, 1, 2 do self:face(self:vert(at(x * w, p[i]), to(x, ni), light), self:vert(at(x * w, p[j]), to(x, nj), light), self:vert(at(x * half, inset[j]), to(x, nj), light), self:vert(at(x * half, inset[i]), to(x, ni), light)) end
		end
	end
	local flat = ears(inset)
	for x = -1, 1, 2 do
		local ids, n = {}, to(x, V(0, 0, 0))
		for i, q in inset do ids[i] = self:vert(at(x * half, q), n, color) end
		for _, t in flat do self:face(ids[t[1]], ids[t[2]], ids[t[3]]) end
	end
end
function B:bar(cf, pts, z0, z1, color, bevel) self:plate(cf * CFrame.new(0, 0, (z0 + z1) / 2) * CFrame.Angles(0, math.pi / 2, 0), pts, math.abs(z1 - z0), color, bevel) end
function B:strip(cf, path, thick, width, color, bevel)
	local a, b = {}, {}
	for i, q in path do
		local p = V(q[1], q[2], 0)
		local s, e = path[math.max(i - 1, 1)], path[math.min(i + 1, #path)]
		local d = (V(e[1], e[2], 0) - V(s[1], s[2], 0)).Unit
		local n = V(-d.Y, d.X, 0) * thick / 2
		table.insert(a, { p.X + n.X, p.Y + n.Y }) table.insert(b, 1, { p.X - n.X, p.Y - n.Y })
	end
	for _, q in b do table.insert(a, q) end
	self:plate(cf, a, width, color, bevel or thick * 0.25)
end
function B:lathe(cf, nodes, sides, color)
	local turn, was = cf - cf.Position, self.mat
	local normals = {}
	for i = 1, #nodes - 1 do local z, r = nodes[i + 1][1] - nodes[i][1], nodes[i + 1][2] - nodes[i][2] normals[i] = V(r, -z, 0).Unit end
	local c = color
	for i = 1, #nodes - 1 do
		local a, b, n = nodes[i], nodes[i + 1], normals[i]
		if a[3] then c = a[3] end
		if a[4] then self.mat = a[4] end
		local na = normals[i - 1] and normals[i - 1]:Dot(n) > 0.75 and (normals[i - 1] + n).Unit or n
		local nb = normals[i + 1] and normals[i + 1]:Dot(n) > 0.75 and (normals[i + 1] + n).Unit or n
		local last
		for s = 0, sides do
			local x, y = math.cos(s / sides * math.pi * 2), math.sin(s / sides * math.pi * 2)
			local ring = { self:vert(cf * V(x * a[2], y * a[2], a[1]), turn * V(x * na.Y, y * na.Y, na.X), c), self:vert(cf * V(x * b[2], y * b[2], b[1]), turn * V(x * nb.Y, y * nb.Y, nb.X), c) }
			if last then
				if a[2] < 1e-4 then self:face(last[1], last[2], ring[2]) elseif b[2] < 1e-4 then self:face(last[1], last[2], ring[1]) else self:face(last[1], last[2], ring[2], ring[1]) end
			end
			last = ring
		end
	end
	self.mat = was
end

function B:poly(points, center, color)
	local normal = (points[2] - points[1]):Cross(points[3] - points[1])
	if normal.Magnitude < 1e-7 then return end
	normal = normal.Unit
	local mid = Vector3.zero
	for _, p in points do mid += p / #points end
	if normal:Dot(mid - center) < 0 then
		normal = -normal
		local r = {}
		for i = #points, 1, -1 do table.insert(r, points[i]) end
		points = r
	end
	local ids = {}
	for i, p in points do ids[i] = self:vert(p, normal, color) end
	for i = 2, #ids - 1 do table.insert(self.t, { ids[1], ids[i], ids[i + 1] }) end
end

function B:box(cf, size, color, bevel, top)
	local h = size / 2
	local b = math.min(bevel or 0.05, h.X * 0.8, h.Y * 0.8, h.Z * 0.8)
	top = top or 1
	local function pt(s, axis)
		local x, y, z = s[1] * (axis == 1 and h.X or h.X - b), s[2] * (axis == 2 and h.Y or h.Y - b), s[3] * (axis == 3 and h.Z or h.Z - b)
		local k = 1 + (top - 1) * (y / h.Y + 1) / 2
		return cf * V(x * k, y, z * k)
	end
	local center = cf.Position
	table.insert(self.walls, { cf, size })
	for axis = 1, 3 do
		local u, w = axis % 3 + 1, (axis + 1) % 3 + 1
		for sign = -1, 1, 2 do
			local ring = {}
			for _, q in { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } } do
				local s = { 0, 0, 0 }
				s[axis], s[u], s[w] = sign, q[1], q[2]
				table.insert(ring, pt(s, axis))
			end
			self:poly(ring, center, color)
			for other = -1, 1, 2 do
				local s1, s2 = { 0, 0, 0 }, { 0, 0, 0 }
				s1[axis], s1[u], s1[w] = sign, other, -1
				s2[axis], s2[u], s2[w] = sign, other, 1
				self:poly({ pt(s1, axis), pt(s2, axis), pt(s2, u), pt(s1, u) }, center, color:Lerp(Color3.new(1, 1, 1), 0.07))
			end
		end
	end
	for x = -1, 1, 2 do
		for y = -1, 1, 2 do
			for z = -1, 1, 2 do
				local s = { x, y, z }
				self:poly({ pt(s, 1), pt(s, 2), pt(s, 3) }, center, color)
			end
		end
	end
end

function B:tube(path, sides, low, high, ribs)
	local rings = {}
	for i, node in path do
		local a, b = path[math.max(i - 1, 1)][1], path[math.min(i + 1, #path)][1]
		local dir = (b - a).Unit
		local ref = math.abs(dir.Y) > 0.9 and Vector3.xAxis or Vector3.yAxis
		local right = dir:Cross(ref).Unit
		local up = right:Cross(dir)
		local ring = {}
		for s = 0, sides do
			local ang = s / sides * math.pi * 2
			local out = right * math.cos(ang) + up * math.sin(ang)
			local r = node[2] * (ribs and (s % 2 == 0 and 1 or 0.8) or 1)
			ring[s] = self:vert(node[1] + out * r, out, low:Lerp(high or low, (i - 1) / math.max(#path - 1, 1)):Lerp(Color3.new(), ribs and s % 2 * 0.18 or 0))
		end
		rings[i] = ring
	end
	for i = 1, #rings - 1 do
		for s = 0, sides - 1 do
			local a, b, c, d = rings[i][s], rings[i][s + 1], rings[i + 1][s + 1], rings[i + 1][s]
			local n = (self.p[b] - self.p[a]):Cross(self.p[d] - self.p[a])
			if n:Dot(self.n[a]) > 0 then
				table.insert(self.t, { a, b, c })
				table.insert(self.t, { a, c, d })
			else
				table.insert(self.t, { a, c, b })
				table.insert(self.t, { a, d, c })
			end
		end
	end
	for _, e in { { 1, 2 }, { #path, #path - 1 } } do
		if path[e[1]][2] > 0.02 then
			local ring = {}
			for s = 0, sides - 1 do table.insert(ring, self.p[rings[e[1]][s]]) end
			self:poly(ring, path[e[2]][1], e[1] == 1 and low or high or low)
		end
	end
end

local spheres = {}
local function sphere(detail)
	if spheres[detail] then return spheres[detail] end
	local g = (1 + math.sqrt(5)) / 2
	local p = {}
	for _, v in { V(-1, g, 0), V(1, g, 0), V(-1, -g, 0), V(1, -g, 0), V(0, -1, g), V(0, 1, g), V(0, -1, -g), V(0, 1, -g), V(g, 0, -1), V(g, 0, 1), V(-g, 0, -1), V(-g, 0, 1) } do table.insert(p, v.Unit) end
	local t = { { 1, 12, 6 }, { 1, 6, 2 }, { 1, 2, 8 }, { 1, 8, 11 }, { 1, 11, 12 }, { 2, 6, 10 }, { 6, 12, 5 }, { 12, 11, 3 }, { 11, 8, 7 }, { 8, 2, 9 }, { 4, 10, 5 }, { 4, 5, 3 }, { 4, 3, 7 }, { 4, 7, 9 }, { 4, 9, 10 }, { 5, 10, 6 }, { 3, 5, 12 }, { 7, 3, 11 }, { 9, 7, 8 }, { 10, 9, 2 } }
	for _ = 1, detail do
		local mids, nt = {}, {}
		local function mid(a, b)
			local k = math.min(a, b) * 4096 + math.max(a, b)
			if not mids[k] then
				table.insert(p, ((p[a] + p[b]) / 2).Unit)
				mids[k] = #p
			end
			return mids[k]
		end
		for _, f in t do
			local a, b, c = mid(f[1], f[2]), mid(f[2], f[3]), mid(f[3], f[1])
			for _, q in { { f[1], a, c }, { f[2], b, a }, { f[3], c, b }, { a, b, c } } do table.insert(nt, q) end
		end
		t = nt
	end
	spheres[detail] = { p = p, t = t }
	return spheres[detail]
end

function B:blob(cf, size, low, high, rough, detail, faceted)
	local s = sphere(detail or 1)
	local off = self.rng:NextNumber(0, 90)
	local pts, cols = {}, {}
	for i, u in s.p do
		local r = 1 + math.noise(u.X * 1.6 + off, u.Y * 1.6, u.Z * 1.6) * rough * 1.6
		pts[i] = cf * (u * r * size / 2)
		cols[i] = low:Lerp(high, math.clamp(u.Y * 0.5 + 0.5 + math.noise(u.X * 3 + off, u.Y * 3, u.Z * 3) * 0.35, 0, 1))
	end
	if faceted then
		for _, f in s.t do
			self:poly({ pts[f[1]], pts[f[2]], pts[f[3]] }, cf.Position, cols[f[1]]:Lerp(cols[f[2]], 0.5))
		end
	else
		local base = #self.p
		for i, u in s.p do self:vert(pts[i], cf:VectorToWorldSpace(u / (size / size.Magnitude)).Unit, cols[i]) end
		for _, f in s.t do table.insert(self.t, { base + f[1], base + f[2], base + f[3] }) end
	end
end

function B:leaves(cf, size, count, length, low, high)
	for i = 1, count do
		local y = 1 - (i - 0.5) / count * 1.75
		local ring, ang = math.sqrt(math.max(1 - y * y, 0)), i * 2.39996 + self.rng:NextNumber(-0.3, 0.3)
		local u = V(math.cos(ang) * ring, y, math.sin(ang) * ring)
		local root = cf * (u * size / 2 * 0.9)
		local out = (cf:VectorToWorldSpace(u) + V(0, self.rng:NextNumber(-0.7, 0.35), 0)).Unit
		local side = out:Cross(V(self.rng:NextNumber(-1, 1), 1, self.rng:NextNumber(-1, 1))).Unit
		local l = length * self.rng:NextNumber(0.75, 1.3)
		local c = low:Lerp(high, math.clamp(y * 0.5 + 0.5 + self.rng:NextNumber(-0.22, 0.22), 0, 1))
		local n = cf:VectorToWorldSpace(u)
		local a, b, d, e = self:vert(root, n, c:Lerp(low, 0.5)), self:vert(root + out * l * 0.5 + side * l * 0.3, n, c), self:vert(root + out * l, n, c:Lerp(high, 0.4)), self:vert(root + out * l * 0.5 - side * l * 0.3, n, c)
		table.insert(self.t, { a, b, d })
		table.insert(self.t, { a, d, e })
	end
end

function B:blade(from, dir, length, width, droop, low, high, segs)
	local flat = V(dir.X, 0, dir.Z)
	local side = (flat.Magnitude > 0.05 and flat.Unit or Vector3.xAxis):Cross(Vector3.yAxis).Unit
	local last
	for i = 0, segs do
		local t = i / segs
		local mid = from + dir * length * t - V(0, droop * t * t, 0)
		local w = width * (0.35 + 1.1 * t) * (1 - t) ^ 0.7 + 0.02
		local c = low:Lerp(high, t)
		local n = (Vector3.yAxis + dir * 0.3).Unit
		local row = { self:vert(mid - side * w - V(0, w * 0.45, 0), n, c), self:vert(mid, n, c:Lerp(Color3.new(), 0.12)), self:vert(mid + side * w - V(0, w * 0.45, 0), n, c) }
		if last then
			for k = 1, 2 do
				table.insert(self.t, { last[k], last[k + 1], row[k + 1] })
				table.insert(self.t, { last[k], row[k + 1], row[k] })
			end
		end
		last = row
	end
end

function B:cyl(from, to, r, color, sides, r2)
	self:tube({ { from, r }, { to, r2 or r } }, sides or 10, color)
end

function B:bake(double)
	local id, lo, hi = Host.mesh(self.p, self.n, self.c, self.t, double or false, self.m)
	return { id = id, lo = lo, hi = hi, center = (lo + hi) / 2, size = hi - lo, tris = #self.t, walls = self.walls }
end
local block
function Mesh.place(shape, cf, color, skin, coat)
	local list = shape.walls
	local ids = { Host.spawn(shape.id, cf, nil, color, skin or 0, #list > 0 and 1 or 1 + 2 + 4, 0, coat or 0) }
	if #list > 0 and not block then
		local b = Mesh.new()
		b:box(CFrame.identity, Vector3.one, Color3.new(1, 1, 1), 0)
		block = b:bake().id
	end
	for _, q in list do table.insert(ids, Host.spawn(block, cf * q[1], q[2], nil, 0, 2 + 4, 0, 0, 0, 1, true)) end
	return ids
end

return Mesh
