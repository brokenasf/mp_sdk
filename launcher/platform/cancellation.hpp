#pragma once

#include <Windows.h>
#include <stdexcept>

namespace cancellation {

class event {
public:
    explicit event(BOOL manual_reset = TRUE) : m_handle(CreateEventW(nullptr, manual_reset, FALSE, nullptr))
    {
        if (!m_handle) throw std::runtime_error("create_event");
    }

    ~event() { CloseHandle(m_handle); }
    event(const event&) = delete;
    event& operator=(const event&) = delete;

    HANDLE handle() const { return m_handle; }
    void signal() const { SetEvent(m_handle); }
    bool signaled() const { return WaitForSingleObject(m_handle, 0) == WAIT_OBJECT_0; }

    void throw_if_signaled() const
    {
        if (signaled()) throw std::runtime_error("launch_cancelled");
    }

private:
    HANDLE m_handle;
};

}
