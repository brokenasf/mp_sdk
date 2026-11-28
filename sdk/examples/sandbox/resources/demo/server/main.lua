mp.events.on("playerJoin", function(player)
    assert(player:spawn(3, 0, 0))
    local label, value = mp.adapter.sandbox.describe(41)
    assert(value == 42)
    assert(player:sendMessage(label))
end)

mp.events.on("playerReady", function(player)
    mp.log("Sandbox server ready")
    mp.timers.after(100, function()
        assert(player:sendMessage("resource timer"))
    end)
end)

mp.events.onRemote("requestInfo", function(player, id, text)
    assert(id == player:getId())
    assert(text:sub(1, #"hello from cache") == "hello from cache")
    assert(player:sendMessage("F2 received"))
    assert(mp.events.emitClient(player, "reply", "hello from server"))
end)

mp.events.onRemote("keyWithoutPlayer", function(player)
    assert(player:sendMessage("F2 without player argument"))
end)

mp.events.onRemote("replyAck", function(player, text)
    assert(text == "hello from server")
    assert(player:sendMessage("server reply"))
end)

mp.commands.add("tp", function(player)
    assert(player:teleport(7, 0, 0))
    assert(player:sendMessage("teleported"))
end)

mp.commands.add("sdk_status", function()
    for _, player in ipairs(mp.players.list()) do
        assert(player:sendMessage("console command"))
    end
end, "console")
