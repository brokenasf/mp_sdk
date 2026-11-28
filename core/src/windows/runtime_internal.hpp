#pragma once

#include <windows.h>

namespace mp::windows {
extern HMODULE module;
bool make_log_path(const wchar_t* directory, const wchar_t* filename, wchar_t* path, size_t capacity);
bool start_log(const wchar_t* directory);
void stop_log();
bool start_crash_reporting(const wchar_t* directory);
bool stop_crash_reporting();
bool start_hooks();
bool stop_hooks();
bool imgui_active();

extern thread_local const char* current_hook;
class hook_scope {
public:
    explicit hook_scope(const char* name) : previous(current_hook) { current_hook = name; }
    ~hook_scope() { current_hook = previous; }
    hook_scope(const hook_scope&) = delete;
    hook_scope& operator=(const hook_scope&) = delete;
private:
    const char* previous;
};
}