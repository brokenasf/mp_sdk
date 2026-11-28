assert(mp.commands.add("veh", function(player, ...)
    if select("#", ...) ~= 0 then
        player:sendMessage("Usage: /veh")
        return
    end
    local queued = mp.adapter.gta6.veh(player:getId())
    if not queued then
        player:sendMessage("Vehicle request is busy. Try again shortly.")
    end
end))
