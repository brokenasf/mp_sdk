assert(mp.adapter == nil or mp.adapter.sandbox == nil or mp.adapter.sandbox.describe == nil)

mp.events.on("playerReady", function(player)
    assert(player:sendMessage("alternate resource"))
end)
