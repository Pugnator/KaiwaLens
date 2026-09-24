local function is_truthy(value)
    if not value then
        return false
    end

    value = value:lower()
    return value == "1" or value == "true" or value == "yes"
end

local force_reset = is_truthy(os.getenv("KAIWA_FORCE_DICT_RESET"))

if force_reset then
    print("[prepare_dict] Force reset requested; dropping dictionary tables.")
    removeDictionaries()
end

local ok, empty = pcall(isJmDictEmpty)
if not ok then
    print(string.format("[prepare_dict] Failed to check JMdict state (%s); rebuilding.", tostring(empty)))
    empty = true
end

if empty then
    print("[prepare_dict] JMdict is empty; running update.")
    updateJmDict(true)
else
    print("[prepare_dict] JMdict already populated; skipping update.")
end

-- Check and prepare Tatoeba dictionary (needed for English search tests)
local ok_tatoeba, empty_tatoeba = pcall(isTatoebaDictEmpty)
if not ok_tatoeba then
    print(string.format("[prepare_dict] Failed to check Tatoeba state (%s); rebuilding.", tostring(empty_tatoeba)))
    empty_tatoeba = true
end

if empty_tatoeba then
    print("[prepare_dict] Tatoeba is empty; running update.")
    updateTatoebaDict(true)
else
    print("[prepare_dict] Tatoeba already populated; skipping update.")
end
