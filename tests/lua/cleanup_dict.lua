local function is_truthy(value)
    if not value then
        return false
    end

    value = value:lower()
    return value == "1" or value == "true" or value == "yes"
end

if is_truthy(os.getenv("KAIWA_FORCE_DICT_RESET")) then
    print("[cleanup_dict] Force reset requested; dropping dictionary tables.")
    removeDictionaries()
else
    print("[cleanup_dict] Preserving dictionaries between test runs (set KAIWA_FORCE_DICT_RESET=1 to reset).")
end
