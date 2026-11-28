#include <mp/client/imgui_chat.hpp>

#include "imgui.h"

namespace mp {

void ImGuiChat::sync(const AdapterClient& client) noexcept
{
    if (generation_ != client.chat_generation() || !client.chat_available()) {
        generation_ = client.chat_generation();
        draft_.fill(0);
        open_ = focus_ = pending_ = false;
        opening_scan_ = 0;
        feedback_ = nullptr;
    }
}

bool ImGuiChat::capturing(const AdapterClient& client) noexcept
{
    sync(client);
    return open_;
}

bool ImGuiChat::message(const AdapterClient& client, UINT message, WPARAM key, LPARAM flags) noexcept
{
    sync(client);
    if (message == WM_KILLFOCUS || (message == WM_ACTIVATEAPP && !key)) {
        open_ = focus_ = false;
        opening_scan_ = 0;
        return false;
    }
    constexpr LPARAM scan_mask = 0x00ff0000;
    if (message == WM_KEYDOWN && key == 'T' && !open_ && client.chat_available() &&
        !(flags & (1L << 30))) {
        open_ = focus_ = true;
        opening_scan_ = flags & scan_mask;
        return true;
    }
    if (opening_scan_ && (flags & scan_mask) == opening_scan_) {
        if (message == WM_CHAR) return true;
        if (message == WM_KEYUP) opening_scan_ = 0;
    }
    if (open_ && message == WM_KEYDOWN && key == VK_ESCAPE) {
        open_ = focus_ = false;
        return true;
    }
    return false;
}

void ImGuiChat::draw(AdapterClient& client)
{
    sync(client);
    if (pending_) {
        if (const auto result = client.take_chat_result()) {
            pending_ = false;
            if (result->error) {
                feedback_ = error_message(*result->error);
                focus_ = open_;
            } else {
                draft_.fill(0);
                open_ = focus_ = false;
            }
        }
    }
    const auto& history = client.chat_history();
    if (!open_ && history.empty() && !feedback_) return;
    const auto size = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(12, size.y - 20), ImGuiCond_Always, ImVec2(0, 1));
    const auto width = size.x < 48.0f ? 24.0f : size.x < 660.0f ? size.x - 24.0f : 636.0f;
    ImGui::SetNextWindowSize(ImVec2(width, open_ ? 214.0f : 112.0f), ImGuiCond_Always);
    const auto flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | (open_ ? 0 : ImGuiWindowFlags_NoInputs);
    if (ImGui::Begin("##mp_chat", nullptr, flags)) {
        if (ImGui::BeginChild("##history", ImVec2(0, open_ ? -52.0f : feedback_ ? -24.0f : 0.0f))) {
            const bool follow = !open_ || ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 2;
            const auto start = !open_ && history.size() > 5 ? history.size() - 5 : 0;
            for (auto i = start; i < history.size(); ++i) {
                const auto& entry = history[i];
                ImGui::TextWrapped("%s: %s", entry.sender.nickname.c_str(), entry.text.c_str());
            }
            if (follow && !history.empty()) ImGui::SetScrollHereY(1);
        }
        ImGui::EndChild();
        if (open_) {
            if (focus_) { ImGui::SetKeyboardFocusHere(); focus_ = false; }
            ImGui::PushItemWidth(-1);
            const auto input_flags = ImGuiInputTextFlags_EnterReturnsTrue | (pending_ ? ImGuiInputTextFlags_ReadOnly : 0);
            if (ImGui::InputText("##message", draft_.data(), draft_.size(), input_flags) && !pending_ && draft_[0]) {
                pending_ = client.submit_chat(draft_.data());
                feedback_ = pending_ ? nullptr : "Message could not be sent.";
                focus_ = !pending_;
            }
            ImGui::PopItemWidth();
            if (pending_) ImGui::TextUnformatted("Sending...");
        }
        if (feedback_) ImGui::TextUnformatted(feedback_);
    }
    ImGui::End();
}

}
