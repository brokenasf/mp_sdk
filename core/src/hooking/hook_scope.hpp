#pragma once

namespace mp::windows {

extern thread_local const char* current_hook;

class hook_scope {
public:
    explicit hook_scope(const char* name) noexcept : previous_(current_hook) { current_hook = name; }
    ~hook_scope() { current_hook = previous_; }
    hook_scope(const hook_scope&) = delete;
    hook_scope& operator=(const hook_scope&) = delete;

private:
    const char* previous_;
};

}
