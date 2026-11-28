assert(mp.adapter == nil)
assert(ffi == nil and require == nil and package == nil and io == nil and os == nil)
assert(load == nil and loadfile == nil and dofile == nil)

mp.events.on("playerReady", function()
    mp.log("Sandbox client ready")
end)

mp.events.onRemote("reply", function(text)
    assert(text == "hello from server")
    assert(mp.events.emitServer("replyAck", text))
end)

mp.keys.bind("F2", function(player)
    assert(player:exists())
    assert(player:getId() == mp.players.localPlayer():getId())
    assert(mp.events.emitServer("requestInfo", player:getId(), assert(mp.resources.read("assets/message.txt"))))
end)

mp.keys.bind("F2", function()
    assert(mp.events.emitServer("keyWithoutPlayer"))
end)
