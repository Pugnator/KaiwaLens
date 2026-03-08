function appendTable(t1, t2)
    for i = 1, #t2 do
        table.insert(t1, t2[i])
    end
end

function shuffleTable(t)
    math.randomseed(os.time())
    local rand = math.random
    local iterations = #t
    local j

    for i = iterations, 2, -1 do
        j = rand(i)
        t[i], t[j] = t[j], t[i]
    end
end

function containsValue(tab, val)
    for index, value in ipairs(tab) do
        if value == val then
            return true
        end
    end
    return false
end

function string:endswith(suffix)
    return self:sub(-#suffix) == suffix
end
