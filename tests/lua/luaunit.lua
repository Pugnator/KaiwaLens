local ok, module_or_err = pcall(require, "LuaUnit")
if not ok then
    ok, module_or_err = pcall(require, "luaunit.luaunit")
end

if not ok then
    error(string.format("Unable to load LuaUnit module: %s", tostring(module_or_err)))
end

if type(module_or_err) == "table" and module_or_err.luaunit then
    module_or_err = module_or_err.luaunit
end

package.loaded["luaunit"] = module_or_err
_G.luaunit = module_or_err
return module_or_err
