#include "check.hpp"
#include "protocol/message_codec.hpp"
#include "protocol/messages/resource.hpp"
#include "resources/resource_store.hpp"
#include "resources/resource_io.hpp"
#include "resources/server_resources.hpp"
#include "scripting/script_host.hpp"
#include "scripting/server_adapter.hpp"

#include <mp/adapter/server_adapter.h>

#include <limits>
#include <fstream>
#include <map>
#include <stdexcept>
#include <thread>

namespace {

void queued_events()
{
    using mp::script::RemoteResult;
    mp::Entity player{10, 0, mp::EntityKind::player, {}, {7, "sender"}};
    bool present = true;
    std::vector<std::string> delivered;
    mp::script::Services services;
    services.player_entity = [&](mp::PlayerId) { return present ? player.id : 0; };
    services.entity = [&](mp::EntityId) -> std::optional<mp::Entity> {
        return present ? std::optional<mp::Entity>(player) : std::nullopt;
    };
    services.log = [&](std::string_view value) { delivered.emplace_back(value); };
    mp::script::ScriptHost host(true, std::move(services));
    CHECK(host.start("test", {{"test.lua", R"lua(
        mp.events.on("fill", function() end)
        local remove
        mp.events.onRemote("route", function(player, text)
            assert(player:getId() == 7)
            mp.log("first:" .. text)
            if text == "resumed" then
                assert(mp.events.off(remove))
                mp.events.onRemote("route", function() mp.log("new") end)
            end
        end)
        remove = mp.events.onRemote("route", function() mp.log("removed") end)
        mp.events.onRemote("route", function(_, text) mp.log("last:" .. text) end)
    )lua"}}, {}));
    for (int i = 0; i < 127; ++i) host.emit("fill");
    CHECK(host.remote("test", "route", 7, {std::string("resumed")}) == RemoteResult::queued);
    const auto fence = host.event_fence();
    host.tick();
    CHECK(delivered.size() == 1 && delivered[0] == "first:resumed");
    CHECK(host.events_pending(fence));
    host.tick();
    CHECK(delivered.size() == 2 && delivered[1] == "last:resumed");
    CHECK(!host.events_pending(fence));
    CHECK(host.remote("test", "route", 7, {std::string("gone")}) == RemoteResult::queued);
    present = false;
    host.tick();
    CHECK(delivered.size() == 2);
    present = true;
    CHECK(host.remote("test", "route", 7, {std::string("next")}) == RemoteResult::queued);
    host.tick();
    CHECK((delivered == std::vector<std::string>{"first:resumed","last:resumed","first:next","last:next","new"}));
}

void resource_files()
{
    namespace fs = std::filesystem;
    using namespace mp::resource;
    struct Temporary {
        fs::path path = fs::temp_directory_path() /
            ("mp-files-" + std::to_string(mp::script::Clock::now().time_since_epoch().count()));
        ~Temporary() { std::error_code error; fs::remove_all(path, error); }
    } temporary;
    const auto root = temporary.path;
    CHECK(fs::create_directories(root / "assets"));
    std::ofstream(root / "assets/value.txt") << "value";
    CHECK(io::read_file(root, "assets/value.txt", 5, true) == "value");
    const auto rejected = [](const auto& operation) {
        try { operation(); } catch (const std::runtime_error&) { return true; }
        return false;
    };
    CHECK(rejected([&] { io::read_file(root, "assets/../assets/value.txt", 5); }));
    fs::create_hard_link(root / "assets/value.txt", root / "link.txt");
    CHECK(rejected([&] { io::read_file(root, "assets/value.txt", 5, true); }));
#ifndef _WIN32
    fs::rename(root / "assets", root / "moved");
    fs::create_directory_symlink(root / "moved", root / "assets");
    CHECK(rejected([&] { io::read_file(root, "assets/value.txt", 5); }));
#endif

    const Cache cache(root / "cache", "127.0.0.1", 1234);
    const File file{"value.txt", io::sha256("value"), 5};
    CHECK(rejected([&] { cache.store(file, "other"); }));
    CHECK(!cache.read(file));
    auto other = std::async(std::launch::async, [&] { cache.store(file, "value"); });
    cache.store(file, "value");
    other.get();
    CHECK(cache.read(file) == "value");
    const auto saved = root / "cache/127.0.0.1_1234" / file.sha256;
    const auto written = fs::last_write_time(saved);
    cache.store(file, "value");
    CHECK(fs::last_write_time(saved) == written);
}

void resource_cleanup_order()
{
    mp::EntityId next{};
    std::vector<mp::EntityId> removed;
    mp::script::Services services;
    services.create_object = [&](mp::WorldId, const mp::EntityState&) { return ++next; };
    services.destroy_object = [&](mp::EntityId id) { removed.push_back(id); return true; };
    mp::script::ScriptHost host(true, std::move(services));
    CHECK(host.start("dependency", {{"test.lua", R"lua(
        assert(mp.world.createObject(0))
        mp.commands.add("fatal", function() while true do end end, "console")
    )lua"}}, {}));
    CHECK(host.start("dependent", {{"test.lua", "assert(mp.world.createObject(0))"}}, {}));
    CHECK(!host.start("partial", {{"test.lua", "assert(mp.world.createObject(0)); error('startup')"}}, {}));
    CHECK((removed == std::vector<mp::EntityId>{3}));
    CHECK(host.command("fatal") == mp::script::CommandResult::failed);
    CHECK(host.failure() == "dependency");
    CHECK((removed == std::vector<mp::EntityId>{3}));
    host.stop_all();
    CHECK((removed == std::vector<mp::EntityId>{3, 2, 1}));
}

void transfer_order()
{
    using namespace mp;
    ServerResources transfer({}, {
        [](PlayerId, const PacketWriter&) { return ServerResources::Delivery::sent; },
        [](PlayerId) {},
        [](PlayerId) { CHECK(false); }
    }, false);
    resource::Plan plan;
    plan.catalog_bytes = "{}";
    plan.files = {"zero", "one", "two"};
    const auto now = ServerResources::Clock::now();
    transfer.publish(std::move(plan));
    const auto generation = transfer.generation();
    transfer.join(1, now);
    transfer.pump(now);
    CHECK(transfer.request_file(1, {generation, 1}, now));
    transfer.pump(now);
    CHECK(!transfer.request_file(1, {generation, 1}, now));
    CHECK(!transfer.request_file(1, {generation, 0}, now));
    CHECK(transfer.request_file(1, {generation, 2}, now));
    transfer.pump(now);
    CHECK(transfer.acknowledge(1, {generation}, now));
    transfer.pump(now);
    CHECK(transfer.ready(1));
}

void client_sandbox()
{
    std::vector<std::string> keys;
    mp::script::Services services;
    services.log = [&](std::string_view message) { keys.emplace_back(message); };
    mp::script::ScriptHost client(false, std::move(services));
    CHECK(client.start("client", {{"client.lua", R"lua(
        assert(ffi == nil and require == nil and package == nil)
        assert(io == nil and os == nil and load == nil and loadfile == nil and dofile == nil)
        assert(debug == nil and coroutine == nil and mp.adapter == nil and table.move == nil)
        local removed = mp.keys.bind("G", function() error("removed binding") end)
        assert(mp.keys.unbind(removed) and not mp.keys.unbind(removed))
        mp.keys.bind("G", function() mp.log("G") end)
        mp.keys.bind("Space", function() mp.log("Space") end)
        mp.keys.bind("Numpad1", function() mp.log("Numpad1") end)
        mp.keys.bind("VK_B3", function() mp.log("VK_B3") end)
    )lua"}}, {}));
    for (const auto* key : {"Space", "Numpad1", "G", "VK_B3", "F2"}) client.key(key);
    client.tick();
    CHECK((keys == std::vector<std::string>{"Space", "Numpad1", "G", "VK_B3"}));
    CHECK(!client.start("bytecode", {{"client.lua", std::string("\x1bLua", 4)}}, {}));
    CHECK(!client.start("executable", {{"client.lua", std::string("MZ\0\0", 4)}}, {}));

    const auto catalog = [](std::string_view path) {
        return R"json({"apiVersion":1,"files":[{"path":")json" + std::string(path) +
            R"json(","sha256":"0000000000000000000000000000000000000000000000000000000000000000","size":0}],
               "resources":[{"name":"test","version":"1","dependencies":[],"capabilities":[],
                             "files":[0],"entryPoints":[]}]})json";
    };
    CHECK(mp::resource::parse_catalog(catalog("assets/example.txt")).files.size() == 1);
    for (const auto path : {"assets/example.EXE", "client/helper.DLL", "shared/plugin.so.1", "ui/run.sh"}) {
        bool rejected = false;
        try {
            mp::resource::parse_catalog(catalog(path));
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        CHECK(rejected);
    }
}

void wire_roundtrip()
{
    const std::string binary{"\0\xff", 2};
    const mp::wire::ResourceFileChunk message{1, 2, 3, binary};
    const auto chunk = mp::wire::pack(message, true);
    CHECK(chunk.bytes() == mp::wire::pack(message).bytes());
    CHECK(chunk.trace().find("payload:raw.bytes@16=2") != std::string_view::npos);
    mp::PacketReader file_reader(chunk.bytes().data(), chunk.bytes().size(), true);
    std::uint16_t kind{};
    CHECK(file_reader.u16(kind, "kind"));
    CHECK(kind == static_cast<std::uint16_t>(mp::wire::Kind::resource_file_chunk));
    mp::wire::ResourceFileChunk file;
    CHECK(mp::wire::unpack(file_reader, file));
    CHECK(file.generation == 1 && file.index == 2 && file.offset == 3 && file.bytes == binary);
    CHECK(file_reader.trace() == chunk.trace());

    const mp::wire::ScriptEvent event{3, "demo", "update", {true, std::numeric_limits<std::int64_t>::min(),
                                                           12.5, std::string("Привет")}};
    const auto packet = mp::wire::pack(event);
    mp::PacketReader reader(packet.bytes().data(), packet.bytes().size());
    CHECK(reader.u16(kind));
    mp::wire::ScriptEvent copy;
    CHECK(mp::wire::unpack(reader, copy));
    CHECK(copy.generation == 3 && copy.resource == event.resource && copy.name == event.name);
    CHECK(copy.arguments == event.arguments);

    mp::PacketReader truncated(packet.bytes().data(), packet.bytes().size() - 1, true);
    CHECK(truncated.u16(kind));
    CHECK(!mp::wire::unpack(truncated, copy));
    CHECK(truncated.trace().find("=invalid") != std::string_view::npos);
    const auto nan = mp::wire::pack(mp::wire::ScriptEvent{1, "demo", "update",
                                                         {std::numeric_limits<double>::quiet_NaN()}});
    CHECK(nan.bytes().empty());
}

void scripting(const char* adapter_path)
{
    using mp::script::CommandResult;
    mp::script::ServerAdapter adapter;
    std::string error;
    CHECK(!adapter.load("relative.so", error));
    CHECK(adapter.load(adapter_path, error));
    CHECK(adapter.supports("adapter.sandbox"));
    CHECK(adapter.supports("sandbox_world"));
    CHECK(adapter.functions().size() == 1);
    mp::script::Values result;
    CHECK(adapter.functions().front().invoke({std::int64_t{41}}, result, error));
    CHECK(result.size() == 2 && std::get<std::int64_t>(result[1]) == 42);
    CHECK(!adapter.functions().front().invoke({true}, result, error));

    mp::Entity player;
    player.id = 5;
    player.player = {7, "player"};
    player.kind = mp::EntityKind::player;
    std::map<mp::EntityId, mp::Entity> world{{player.id, player}};
    auto next_id = player.id;
    unsigned teleports{};
    unsigned messages{};
    std::vector<std::string> logs;
    mp::script::Services services;
    services.entity = [&](mp::EntityId id) -> std::optional<mp::Entity> {
        const auto at = world.find(id);
        if (at == world.end()) return std::nullopt;
        return at->second;
    };
    services.player_entity = [&](mp::PlayerId id) { return id == player.player.id ? player.id : 0; };
    services.list_entities = [&](std::optional<mp::WorldId>) {
        std::vector<mp::Entity> result(1024, player);
        for (std::size_t i = 0; i < result.size(); ++i) result[i].id = static_cast<mp::EntityId>(i + 1);
        return result;
    };
    services.teleport = [&](mp::PlayerId id, mp::WorldId world_id, const mp::EntityState& state) {
        CHECK(id == player.player.id && world_id == 2 && state.position[0] == 9);
        ++teleports;
        return true;
    };
    services.create_object = [&](mp::WorldId world_id, const mp::EntityState& state) {
        const auto id = ++next_id;
        world.emplace(id, mp::Entity{id, world_id, mp::EntityKind::object, state, {}});
        return id;
    };
    services.destroy_object = [&](mp::EntityId id) { return world.erase(id) == 1; };
    services.message = [&](mp::PlayerId id, std::string_view message) {
        CHECK(id == player.player.id && message == "ready");
        ++messages;
        return true;
    };
    services.capability = [](std::string_view name) { return name == "death"; };
    services.adapter_functions = adapter.functions();
    services.adapter_functions.push_back({"sandbox.blob", "adapter.sandbox.blob",
        [](const mp::script::Values& input, mp::script::Values& output, std::string&) {
            const auto sequence = std::get<std::int64_t>(input.front());
            for (std::int64_t i = 0; i < MP_LUA_MAX_VALUES; ++i) {
                output.emplace_back(std::string(4090, 'x') + std::to_string(sequence * 16 + i));
            }
            return true;
        }});
    services.log = [&](std::string_view detail) { logs.emplace_back(detail); };
    mp::script::ScriptHost host(true, std::move(services));
    CHECK(host.start("demo", {{"test", R"lua(
        assert(io == nil and os == nil and debug == nil and package == nil and table.move == nil)
        local label, value = mp.adapter.sandbox.describe(41)
        assert(label == "sandbox adapter" and value == 42)
        mp.commands.add("tp", function(player)
            assert(player:teleport(9, 0, 0, 2))
            mp.world.createObject(2)
        end)
        mp.events.onRemote("ping", function(player, text)
            assert(player:sendMessage(text))
        end)
    )lua"}}, {"adapter.sandbox.describe"}));
    CHECK(host.start("restricted", {{"test", R"lua(
        assert(mp.adapter == nil or mp.adapter.sandbox == nil or mp.adapter.sandbox.describe == nil)
    )lua"}}, {}));
    CHECK(host.command("tp", 7) == CommandResult::ok);
    CHECK(teleports == 1 && world.size() == 2);
    CHECK(host.remote("demo", "denied", 7, {std::string("ready")}) == mp::script::RemoteResult::not_found);
    CHECK(host.remote("demo", "ping", 7, {std::string("ready")}) == mp::script::RemoteResult::queued);
    CHECK(messages == 0);
    host.flush_events();
    CHECK(messages == 1);
    CHECK(host.start("stale", {{"test", R"lua(
        local player = assert(mp.players.get(7))
        assert(mp.hasCapability("death"))
        local removed = mp.events.on("death", function() error("removed callback ran") end)
        assert(mp.events.off(removed) and not mp.events.off(removed))
        mp.events.on("death", function(dead)
            assert(dead:exists() and dead:getId() == player:getId())
            mp.log("death player")
        end)
        local timer = mp.timers.after(1, function() error("cancelled timer ran") end)
        assert(mp.timers.cancel(timer) and not mp.timers.cancel(timer))
        mp.events.on("playerQuit", function(leaving)
            assert(leaving:getId() == player:getId())
            assert(leaving:getNickname() == "player" and not leaving:exists())
            mp.log("quit snapshot")
        end)
        mp.commands.add("stale", function()
            assert(not player:exists())
            player:getPosition()
        end, "console")
    )lua"}}, {}));
    host.emit("death", &player);
    host.flush_events();
    CHECK(!logs.empty() && logs.back() == "death player");
    world.erase(player.id);
    host.emit("playerQuit", &player);
    host.flush_events();
    CHECK(!logs.empty() && logs.back() == "quit snapshot");
    CHECK(host.command("stale") == CommandResult::failed);
    CHECK(host.running("stale"));
    world.emplace(player.id, player);
    host.stop("stale");
    host.stop("demo");
    CHECK(world.size() == 1);
    CHECK(host.command("tp", 7) == CommandResult::not_found);
    CHECK(!host.start("loop", {{"test", "while true do end"}}, {}));
    CHECK(!host.running("loop"));

    CHECK(!host.start("numeric_error", {{"test", "error(123)"}}, {}));
    CHECK(logs.back().find("Lua error") != std::string::npos);
    CHECK(!host.start("binary_error", {{"test", R"lua(error("before\0after"))lua"}}, {}));
    CHECK(logs.back().find(std::string("before\0after", 12)) != std::string::npos);

    for (const auto code : {
            "local held = {} while true do held[#held + 1] = mp.entities.list() end",
            "local held = {} for i = 1, 1000 do held[i] = {mp.adapter.sandbox.blob(i)} end"}) {
        logs.clear();
        CHECK(!host.start("memory", {{"test", code}}, {"adapter.sandbox.blob"}));
        CHECK(!host.running("memory"));
        CHECK(!logs.empty() && logs.back().find("memory") != std::string::npos);
    }

    CHECK(host.start("burst", {{"test", R"lua(
        local function deliver()
            assert(mp.players.get(7):sendMessage("ready"))
        end
        mp.events.on("entityCreated", deliver)
        mp.events.on("entityCreated", deliver)
    )lua"}}, {}));
    for (int i = 0; i < 300; ++i) host.emit("entityCreated", &player);
    host.flush_events();
    CHECK(messages < 601);
    for (int i = 0; i < 8; ++i) host.tick();
    CHECK(messages == 601);
    CHECK(!host.failure());
}

}

int main(int argc, char** argv)
{
    CHECK(argc == 2);
    wire_roundtrip();
    client_sandbox();
    queued_events();
    resource_cleanup_order();
    resource_files();
    transfer_order();
    scripting(argv[1]);
}
