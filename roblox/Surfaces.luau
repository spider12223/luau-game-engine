local M = Enum.Material
local Surfaces = {
	concrete = M.Concrete, plaster = M.Plaster, brick = M.Brick, planks = M.WoodPlanks, metal = M.Metal, asphalt = M.Asphalt, paving = M.Pavement, tiles = M.ClayRoofTiles, glass = M.Glass, marble = M.Marble,
	gravel = M.Pebble, felt = M.Fabric, canvas = M.Fabric, sandbag = M.Fabric, banner = M.Fabric, sandstone = M.Sandstone, camo = M.Fabric, paint = M.SmoothPlastic, armour = M.DiamondPlate, leaves = M.LeafyGrass,
	bark = M.Wood, burnt = M.Basalt, broken = M.Slate, a_facade = M.Concrete, a_tower = M.Glass, mark = M.SmoothPlastic, lit = M.Neon, tread = M.Rubber, wear = M.Concrete,
}
function Surfaces.build() end
function Surfaces.mean(_, c) return c end
return Surfaces
