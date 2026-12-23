-- IronFixer is a passive CET library. Load only Lua modules here;
-- callers own all runtime workers, hooks, state and diagnostics.
local core = dofile("ironfixer.lua")
local decals = dofile("decals.lua")(core)
local recipe = dofile("weapon_recipe.lua")
local values = dofile("model_values.lua")(core)
local model = dofile("weapon_model.lua")(core, recipe, values)
local previewDonor = dofile("preview_donor.lua")()
local additionProbe = dofile("addition_probe.lua")(values)
return {
    core = core,
    recipe = recipe,
    model = model,
    reconciliation = dofile("reconciliation.lua")(),
    debugWorld = dofile("debug_world.lua"),
    additionProbe = additionProbe,
    extractionProbe = dofile("extraction_probe.lua")(values),
    discovery = dofile("discovery.lua")(values),
    executor = dofile("reconciliation_executor.lua")(values, model, additionProbe),
    observer = dofile("lifecycle_observer.lua")(values, model),
    resolver = dofile("appearance_resolver.lua")(core, model, previewDonor),
    previewDonor = previewDonor,
    scope = dofile("scope_appearance.lua"),
    geometry = dofile("geometry.lua"),
    decals = decals,
    refresh = dofile("refresh.lua"),
    materials = dofile("materials.lua")(core),
}
