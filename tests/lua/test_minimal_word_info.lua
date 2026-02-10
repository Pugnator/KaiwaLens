-- Minimal test to check Grammar.analyzeWord availability

-- Ensure dictionaries are initialized
print("Checking dictionaries...")
if isJmDictEmpty() then
    print("JMdict is empty, updating (this may take a while)...")
    if not updateJmDict(true) then
        error("Failed to update JMdict")
    end
end
if isUniDicEmpty() then
    print("UniDic is empty, updating (this may take a while)...")
    if not updateUniDic(true) then
        error("Failed to update UniDic")
    end
end
print("✓ Dictionaries ready")

print("\nTesting Grammar module...")

if Grammar then
    print("✓ Grammar module is available")
    
    if Grammar.analyzeWord then
        print("✓ Grammar.analyzeWord function exists")
        
        -- Try to call it
        print("\nCalling Grammar.analyzeWord('本')...")
        local result = Grammar.analyzeWord("本")
        
        if result then
            print("✓ Grammar.analyzeWord returned a result")
            print("  input: " .. tostring(result.input))
            print("  pos: " .. tostring(result.pos))
            print("  dictionary_form: " .. tostring(result.dictionary_form))
            print("  conjugation_table entries: " .. tostring(#result.conjugation_table))
        else
            print("✗ Grammar.analyzeWord returned nil")
        end
    else
        print("✗ Grammar.analyzeWord function not found")
    end
else
    print("✗ Grammar module not available")
end

print("\nTest complete")
