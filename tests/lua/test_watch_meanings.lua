-- Spec 058: policy decisions remain in Lua; exercise contextual POS, not kana lists.
local lu = require('LuaUnit')
local policy = require('ReadingAnnotations')
local originalMorph = Morph
local function withUnits(text, units, expected)
    Morph = {analyze = function(input) lu.assertEquals(input, text); return units end}
    local ok, value = pcall(policy.grammarMask, text)
    Morph = originalMorph
    lu.assertTrue(ok)
    lu.assertEquals(value, expected)
end
function test_WatchMeaningPolicy()
    lu.assertEquals(policy.inlineMeaning('', 0, 1, 'long (distance, time); lengthy'), 'long')
    lu.assertEquals(policy.inlineMeaning('', 0, 1, 'to end; to finish'), 'to end')
    lu.assertEquals(policy.inlineMeaning('g', 0, 1, 'moth'), '')
    lu.assertEquals(policy.inlineMeaning('llggg', 0, 5, 'to end'), 'to end')
    lu.assertEquals(policy.inlineMeaning('llggg', 2, 5, 'auxiliary'), '')
    lu.assertEquals(policy.inlineMeaning('g', 1, 2, 'unknown'), 'unknown')
end
function test_GrammarUsesContextualClasses()
    local ga = '\u{304c}'
    withUnits(ga, {{surface=ga, pos='\u{52a9}\u{8a5e}', found=true}}, 'g')
    withUnits(ga, {{surface=ga, pos='\u{540d}\u{8a5e}', found=true}}, 'l')
    withUnits(ga, {{surface=ga, pos='\u{52a9}\u{8a5e}', found=false}}, 'l')
    withUnits(' \n' .. ga .. ' ', {{surface=ga, pos='\u{52a9}\u{8a5e}', found=true}}, 'llgl')
    withUnits(ga, {{surface='x', pos='\u{52a9}\u{8a5e}', found=true}}, '')
end
os.exit(lu.LuaUnit.run())
