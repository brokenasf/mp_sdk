#include "check.hpp"

#include <mp/client/adapter_client.hpp>
#include <mp/shared/types/ipv4.hpp>

#ifdef _WIN32
#  include <mp/adapter/windows_launch.hpp>
#  include <mp/client/imgui_chat.hpp>
#  include "../sdk/examples/game_adapter/windows_key.hpp"
#  include <GL/gl.h>
#endif
#include <mp/server/server_session.hpp>

#include <chrono>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace std::chrono_literals;

template <class Condition, class Step>
void wait_for(Condition condition, Step step)
{
    const auto deadline = std::chrono::steady_clock::now() + 4s;
    while (!condition() && std::chrono::steady_clock::now() < deadline) {
        step();
        std::this_thread::sleep_for(2ms);
    }
    CHECK(condition());
}

void loopback(const std::filesystem::path& path, mp::MovementMode mode, bool supported)
{
    mp::ServerConfig config;
    config.bind = "127.0.0.1";
    config.port = 0;
    config.movement_mode = mode;
    if (mode == mp::MovementMode::input) {
        config.simulate_input = [](const mp::EntityState& state, const mp::InputCommand& command,
                                   std::chrono::milliseconds step, mp::EntityState& next) {
            if (command.bytes.size() != 1 || command.bytes.front() > 1) return false;
            next = state;
            next.velocity[0] = command.bytes.front() ? 5.f : 0.f;
            next.position[0] += next.velocity[0] * std::chrono::duration<float>(step).count();
            return true;
        };
    }
    mp::ServerSession server(config);
    CHECK(server.start());

    mp::PlayerId player{};
    unsigned disconnects{};
    bool rejected{};
    mp::ClientCallbacks callbacks;
    callbacks.connected = [&](const mp::SessionInfo& session) { player = session.player; };
    callbacks.disconnected = [&] { ++disconnects; };
    callbacks.error = [&](mp::Error error) { rejected = error == mp::Error::incompatible_protocol; };
    mp::AdapterClient client(std::move(callbacks));
    CHECK(client.load(path) == MP_OK);
    CHECK(!client.connect("localhost", server.port(), "Adapter"));
    CHECK(client.connect("127.0.0.1", server.port(), "Adapter"));
    const auto step = [&] { server.tick(); client.tick(2); };
    wait_for([&] { return player || rejected; }, step);
    if (supported) {
        CHECK(player && !rejected);
        const auto previous = player;
        const auto entity = server.player_entity(player);
        CHECK(entity);
        CHECK(server.set_player_world(player, 1, {}));
        CHECK(server.create_object(1, {}));
        wait_for([&] {
            const auto current = server.entity(entity);
            return current && current->world == 1 && current->state.position[0] > 0;
        }, step);
        client.disconnect();
        wait_for([&] { return disconnects == 1; }, step);
        player = 0;
        CHECK(client.connect("127.0.0.1", server.port(), "Adapter"));
        wait_for([&] { return player != 0; }, step);
        CHECK(player != previous);
    } else {
        CHECK(rejected && !player);
        wait_for([&] { return disconnects == 1; }, step);
    }
    CHECK(client.shutdown() == MP_OK);
    server.stop();
}

#ifdef _WIN32
void opengl_chat(mp::AdapterClient& client)
{
    const auto window = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW,
        0, 0, 640, 480, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(window);
    RECT client_area{};
    CHECK(GetClientRect(window, &client_area));
    const auto surface = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
        0, 0, client_area.right, client_area.bottom, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(surface);
    const auto dc = GetDC(surface);
    CHECK(dc);
    PIXELFORMATDESCRIPTOR format{};
    format.nSize = sizeof(format);
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.iPixelType = PFD_TYPE_RGBA;
    format.cColorBits = 24;
    const auto selected = ChoosePixelFormat(dc, &format);
    CHECK(selected && SetPixelFormat(dc, selected, &format));
    const auto context = wglCreateContext(dc);
    CHECK(context && !wglGetCurrentContext());
    ShowWindow(window, SW_SHOWNOACTIVATE);

    mp::OpenGLChatOverlay chat;
    CHECK(chat.render(window, dc, client, context));
    CHECK(!wglGetCurrentContext());
    CHECK(chat.message(window, WM_KEYDOWN, 'T', 1, client));
    CHECK(chat.capturing(client));
    CHECK(wglMakeCurrent(dc, context));
    glClearColor(1, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    unsigned char pixel[4]{};
    glReadBuffer(GL_BACK);
    glReadPixels(100, 100, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    CHECK(pixel[0] == 255 && pixel[2] == 255);
    glDrawBuffer(GL_NONE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    CHECK(chat.render(window, dc, client, context));
    GLint draw_buffer{};
    glGetIntegerv(GL_DRAW_BUFFER, &draw_buffer);
    CHECK(draw_buffer == GL_NONE);
    GLboolean color_mask[4]{};
    glGetBooleanv(GL_COLOR_WRITEMASK, color_mask);
    CHECK(!color_mask[0] && !color_mask[1] && !color_mask[2] && !color_mask[3]);
    glReadPixels(100, 100, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    CHECK(pixel[0] < 128 && pixel[2] < 128);
    CHECK(wglMakeCurrent(nullptr, nullptr));
    CHECK(chat.message(window, WM_KEYDOWN, VK_ESCAPE, 1, client));
    CHECK(!chat.capturing(client));
    chat.shutdown();
    CHECK(!wglGetCurrentContext() && wglDeleteContext(context));
    ReleaseDC(surface, dc);
    DestroyWindow(window);
}
#endif

void chat_loopback(const std::filesystem::path& path)
{
    struct Rules : mp::ServerRules {
        bool allow_chat(const mp::PlayerInfo&, std::string_view text) override { return text != "denied"; }
    };
    mp::ServerConfig config;
    config.bind = "127.0.0.1";
    config.port = 0;
    mp::ServerSession server(config, std::make_unique<Rules>());
    CHECK(server.start());
    unsigned callbacks{};
    std::vector<mp::ChatMessage> received;
    mp::PlayerId receiver{};
    mp::ClientCallbacks events;
    events.chat = [&](const mp::ChatMessage&) { ++callbacks; };
    mp::ClientCallbacks receiver_events;
    receiver_events.connected = [&](const mp::SessionInfo& session) { receiver = session.player; };
    receiver_events.chat = [&](const mp::ChatMessage& message) { received.push_back(message); };
    mp::AdapterClient left(events);
    mp::ClientSession right(std::move(receiver_events));
    std::vector<std::unique_ptr<mp::ClientSession>> senders;
    CHECK(left.load(path) == MP_OK);
    CHECK(!left.send_chat("offline"));
    CHECK(left.connect("127.0.0.1", server.port(), "Left"));
    CHECK(right.connect("127.0.0.1", server.port(), "Right"));
    const auto step = [&] {
        server.tick();
        left.tick(2);
        right.tick();
        for (const auto& sender : senders) sender->tick();
    };
    wait_for([&] { return left.chat_available() && receiver; }, step);
#ifdef _WIN32
    opengl_chat(left);
#endif
    CHECK(!left.send_chat(" "));
    CHECK(!left.submit_chat(std::string(257, 'x')));
    CHECK(!left.submit_chat("\xD0"));
    std::optional<mp::ChatResult> result;
    const auto wait_for_result = [&] {
        wait_for([&] {
            if (!result) result = left.take_chat_result();
            return result.has_value();
        }, step);
        return *std::exchange(result, std::nullopt);
    };
    CHECK(left.submit_chat("denied"));
    CHECK(!left.submit_chat("pending"));
    const auto denied = wait_for_result();
    CHECK(denied.error == mp::Error::denied && left.chat_history().empty());
    const auto hello = std::string(u8"\u041F\u0440\u0438\u0432\u0435\u0442") + std::string(244, '.');
    CHECK(hello.size() == 256);
    CHECK(left.submit_chat(hello) && right.send_chat("Hello"));
    CHECK(left.chat_history().empty());
    const auto accepted = wait_for_result();
    CHECK(accepted.request != denied.request && !accepted.error);
    wait_for([&] { return left.chat_history().size() == 2 && received.size() == 2; }, step);
    CHECK(callbacks == 2);
    CHECK(left.chat_history()[0].text == received[0].text);
    CHECK(left.chat_history()[1].text == received[1].text);
    CHECK(left.chat_history()[0].text == hello || left.chat_history()[1].text == hello);
    CHECK(left.submit_chat("too soon"));
    const auto limited = wait_for_result();
    CHECK(limited.request != accepted.request && limited.error == mp::Error::rate_limited);

    // Exercise real server limits without waiting a second per message from one sender.
    for (unsigned i = 0; i < 18; ++i) {
        auto sender = std::make_unique<mp::ClientSession>();
        CHECK(sender->connect("127.0.0.1", server.port(), "Sender" + std::to_string(i)));
        senders.push_back(std::move(sender));
    }
    wait_for([&] { return server.metrics().active_players == 20; }, step);
    for (unsigned batch = 0; batch < 11; ++batch) {
        const auto previous = received.size();
        const auto ready = std::chrono::steady_clock::now() + 1050ms;
        wait_for([&] { return std::chrono::steady_clock::now() >= ready; }, step);
        for (unsigned i = 0; i < senders.size(); ++i) {
            CHECK(senders[i]->send_chat("Message " + std::to_string(batch) + "-" + std::to_string(i)));
        }
        wait_for([&] { return received.size() == previous + senders.size() && callbacks == received.size(); }, step);
    }
    CHECK(received.size() == 200 && left.chat_history().size() == 200);
    CHECK(right.send_chat("Message 201"));
    wait_for([&] { return received.size() == 201 && callbacks == 201; }, step);
    CHECK(left.chat_history().size() == 200);
    for (std::size_t i = 0; i < left.chat_history().size(); ++i) {
        CHECK(left.chat_history()[i].text == received[i + 1].text);
    }
    const auto generation = left.chat_generation();
    left.disconnect();
    CHECK(left.chat_history().empty() && left.chat_generation() != generation && !left.chat_available());
    CHECK(left.shutdown() == MP_OK);
    server.stop();
}

}

int main(int argc, char** argv)
{

    CHECK(mp::is_ipv4_address("127.0.0.1"));
    CHECK(mp::is_ipv4_address("255.0.100.254"));
    for (const auto* invalid : {"localhost", "127.1", "127.0.0.256", "127.0.0.01", "127.0.0.1.",
                                "127..0.1", "127.0.0.-1", " 127.0.0.1", "127.0.0.1:42"})
        CHECK(!mp::is_ipv4_address(invalid));
#ifdef _WIN32
    constexpr LPARAM extended = LPARAM{1} << 24;
    CHECK(sandbox::key_name('G', 0) == "G");
    CHECK(sandbox::key_name(VK_SPACE, 0) == "Space");
    CHECK(sandbox::key_name(VK_NUMPAD1, 0) == "Numpad1");
    CHECK(sandbox::key_name(VK_END, 0) == "Numpad1");
    CHECK(sandbox::key_name(VK_END, extended) == "End");
    CHECK(sandbox::key_name(VK_CONTROL, extended) == "RightControl");
    CHECK(sandbox::key_name(VK_F24, 0) == "F24");
    CHECK(sandbox::key_name(VK_MEDIA_PLAY_PAUSE, 0) == "VK_B3");
    const wchar_t* launch[] = {L"game.exe", L"adapter file.dll", L"127.0.0.1", L"12345", L"Player"};
    const auto parsed = mp::parse_adapter_launch(5, launch);
    CHECK(parsed && parsed->address == "127.0.0.1" && parsed->port == 12345 && parsed->nickname == "Player");
    CHECK(parsed->module.is_absolute() && parsed->module.filename() == L"adapter file.dll");
    launch[2] = L"localhost";
    CHECK(!mp::parse_adapter_launch(5, launch));

    CHECK(SetEnvironmentVariableW(mp::adapter_address_env, L"127.0.0.1"));
    CHECK(SetEnvironmentVariableW(mp::adapter_port_env, L"65535"));
    CHECK(SetEnvironmentVariableW(mp::adapter_nickname_env, L"Player Two"));
    const auto connection = mp::read_adapter_connection();
    CHECK(connection && connection->address == "127.0.0.1" && connection->port == 65535 &&
          connection->nickname == "Player Two");
    CHECK(SetEnvironmentVariableW(mp::adapter_port_env, L"65536"));
    CHECK(!mp::read_adapter_connection());
    CHECK(SetEnvironmentVariableW(mp::adapter_address_env, nullptr));
    CHECK(SetEnvironmentVariableW(mp::adapter_port_env, nullptr));
    CHECK(SetEnvironmentVariableW(mp::adapter_nickname_env, nullptr));
    CHECK(!mp::read_adapter_connection());
#endif
    CHECK(argc == 8);
    mp::AdapterClient client;
    CHECK(client.load("relative.dll") == MP_INVALID_ARGUMENT);
    const auto valid = std::filesystem::u8path(argv[1]);
    CHECK(client.load(valid.parent_path() / "file-that-does-not-exist.dll") == MP_RUNTIME_ERROR);
    CHECK(client.load(std::filesystem::u8path(argv[2])) == MP_RUNTIME_ERROR);
    for (int i = 3; i <= 5; ++i)
        CHECK(client.load(std::filesystem::u8path(argv[i])) == MP_INVALID_ARGUMENT);

    CHECK(client.load(std::filesystem::u8path(argv[6])) == MP_BUSY);
    CHECK(client.load(valid) == MP_BUSY);
    CHECK(client.shutdown() == MP_OK);
    CHECK(client.load(valid) == MP_OK);
    CHECK(client.shutdown() == MP_OK);

    loopback(valid, mp::MovementMode::state, true);
    loopback(valid, mp::MovementMode::input, false);
    chat_loopback(valid);
#ifndef _WIN32
    // Windows' Sandbox DLL requires the exported data fixture in its own EXE.
    loopback(std::filesystem::u8path(argv[7]), mp::MovementMode::state, true);
    loopback(std::filesystem::u8path(argv[7]), mp::MovementMode::input, true);
#endif
}
