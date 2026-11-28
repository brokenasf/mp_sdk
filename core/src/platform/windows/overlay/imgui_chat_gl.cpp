#include <mp/client/imgui_chat.hpp>

#include "imgui_fonts.hpp"
#include "imgui_impl_opengl2.h"
#include "imgui_impl_win32.h"

#include <GL/gl.h>
#include <cstdlib>
#include <cstring>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {

struct Context {
    ImGuiContext* previous = ImGui::GetCurrentContext();
    explicit Context(void* selected) { ImGui::SetCurrentContext(static_cast<ImGuiContext*>(selected)); }
    ~Context() { ImGui::SetCurrentContext(previous); }
};

struct GlContext {
    HDC previous_dc = wglGetCurrentDC();
    HGLRC previous = wglGetCurrentContext();
    bool changed{};

    bool bind(HDC dc, HGLRC context)
    {
        if (!context) return previous && previous_dc == dc;
        changed = previous != context || previous_dc != dc;
        return !changed || wglMakeCurrent(dc, context);
    }

    ~GlContext()
    {
        if (changed) wglMakeCurrent(previous_dc, previous);
    }
};

template<class Fn>
Fn gl_function(const char* name)
{
    const auto address = wglGetProcAddress(name);
    const auto value = reinterpret_cast<std::intptr_t>(address);
    if (value == -1 || (value >= 0 && value <= 3)) return nullptr;
    return reinterpret_cast<Fn>(address);
}

void new_gl_frame()
{
    if (ImGui::GetIO().Fonts->TexID) {
        ImGui_ImplOpenGL2_NewFrame();
        return;
    }

    // The backend uploads the atlas on its first frame from a tightly packed CPU buffer.
    const auto version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    char* minor_text{};
    const auto major = version ? std::strtol(version, &minor_text, 10) : 0;
    const auto minor = minor_text && *minor_text == '.' ? std::strtol(minor_text + 1, nullptr, 10) : 0;
    const bool core_pixel_buffers = major > 2 || (major == 2 && minor >= 1);
    const auto extensions = core_pixel_buffers ? nullptr : reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
    const bool pixel_buffers = core_pixel_buffers || (extensions &&
        (std::strstr(extensions, "GL_ARB_pixel_buffer_object") || std::strstr(extensions, "GL_EXT_pixel_buffer_object")));
    using BindBuffer = void (APIENTRY*)(GLenum, GLuint);
    auto bind_buffer = pixel_buffers ? gl_function<BindBuffer>("glBindBuffer") : nullptr;
    if (pixel_buffers && !bind_buffer) bind_buffer = gl_function<BindBuffer>("glBindBufferARB");
    constexpr GLenum unpack_buffer = 0x88EC, unpack_buffer_binding = 0x88EF;

    glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
    GLint old_buffer{};
    if (bind_buffer) {
        glGetIntegerv(unpack_buffer_binding, &old_buffer);
        bind_buffer(unpack_buffer, 0);
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    ImGui_ImplOpenGL2_NewFrame();
    if (bind_buffer) bind_buffer(unpack_buffer, old_buffer);
    glPopClientAttrib();
}

void draw_gl(ImDrawData* data)
{
    constexpr GLenum texture_unit = 0x84C0, active_texture = 0x84E0, client_active_texture = 0x84E1;
    constexpr GLenum current_program = 0x8B8D, array_buffer = 0x8892, element_buffer = 0x8893;
    constexpr GLenum array_binding = 0x8894, element_binding = 0x8895, vao_binding = 0x85B5;
    const auto program = gl_function<void (APIENTRY*)(GLuint)>("glUseProgram");
    const auto texture = gl_function<void (APIENTRY*)(GLenum)>("glActiveTexture");
    const auto client_texture = gl_function<void (APIENTRY*)(GLenum)>("glClientActiveTexture");
    const auto buffer = gl_function<void (APIENTRY*)(GLenum, GLuint)>("glBindBuffer");
    const auto vao = gl_function<void (APIENTRY*)(GLuint)>("glBindVertexArray");
    constexpr GLenum draw_framebuffer = 0x8CA9, draw_framebuffer_binding = 0x8CA6;
    const auto framebuffer = gl_function<void (APIENTRY*)(GLenum, GLuint)>("glBindFramebuffer");
    GLint old_framebuffer{};
    if (framebuffer) {
        glGetIntegerv(draw_framebuffer_binding, &old_framebuffer);
        framebuffer(draw_framebuffer, 0);
    }
    glPushAttrib(GL_COLOR_BUFFER_BIT | GL_ENABLE_BIT);
    GLboolean double_buffered{};
    glGetBooleanv(GL_DOUBLEBUFFER, &double_buffered);
    glDrawBuffer(double_buffered ? GL_BACK : GL_FRONT);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_STENCIL_TEST);
    GLint old_program{}, old_texture{}, old_array{}, old_elements{}, old_vao{};
    GLint old_client_texture{};
    if (program) { glGetIntegerv(current_program, &old_program); program(0); }
    if (texture) { glGetIntegerv(active_texture, &old_texture); texture(texture_unit); }
    if (client_texture) { glGetIntegerv(client_active_texture, &old_client_texture); client_texture(texture_unit); }
    if (vao) { glGetIntegerv(vao_binding, &old_vao); vao(0); }
    glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
    if (buffer) {
        glGetIntegerv(array_binding, &old_array);
        glGetIntegerv(element_binding, &old_elements);
        buffer(array_buffer, 0);
        buffer(element_buffer, 0);
    }
    ImGui_ImplOpenGL2_RenderDrawData(data);
    if (buffer) { buffer(array_buffer, old_array); buffer(element_buffer, old_elements); }
    glPopClientAttrib();
    if (vao) vao(old_vao);
    if (client_texture) client_texture(old_client_texture);
    if (texture) texture(old_texture);
    if (program) program(old_program);
    glPopAttrib();
    if (framebuffer) framebuffer(draw_framebuffer, old_framebuffer);
}

}

namespace mp {

OpenGLChatOverlay::~OpenGLChatOverlay() { shutdown(); }

bool OpenGLChatOverlay::render(HWND window, HDC dc, AdapterClient& client, HGLRC context)
{
    const auto drawable_window = dc ? WindowFromDC(dc) : nullptr;
    if (!window || !drawable_window ||
        (drawable_window != window && GetAncestor(drawable_window, GA_ROOT) != window)) return false;
    GlContext drawable;
    if (!drawable.bind(dc, context)) return false;
    const auto current = wglGetCurrentContext();
    if (imgui_ && (gl_ != current || window_ != window || WindowFromDC(dc_) != drawable_window)) shutdown();
    if (!imgui_) {
        Context restore(nullptr);
        IMGUI_CHECKVERSION();
        auto* created = ImGui::CreateContext();
        ImGui::SetCurrentContext(created);
        ImGui::GetIO().IniFilename = nullptr;
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        mp_imgui_load_fonts();
        if (!ImGui_ImplWin32_Init(drawable_window)) {
            ImGui::DestroyContext(created);
            return false;
        }
        ImGui_ImplOpenGL2_Init();
        imgui_ = created;
        window_ = window;
        gl_ = current;
    }
    dc_ = dc;

    Context active(imgui_);
    new_gl_frame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    chat_.draw(client);
    ImGui::Render();
    if (auto* data = ImGui::GetDrawData(); data && data->CmdListsCount) draw_gl(data);
    return true;
}

bool OpenGLChatOverlay::message(HWND window, UINT message, WPARAM key, LPARAM flags, AdapterClient& client)
{
    if (!imgui_ || window != window_) return false;
    Context active(imgui_);
    const bool consumed = chat_.message(client, message, key, flags);
    if (!consumed) ImGui_ImplWin32_WndProcHandler(window, message, key, flags);
    if (message == WM_KILLFOCUS || (message == WM_ACTIVATEAPP && !key)) {
        auto& io = ImGui::GetIO();
        for (auto& down : io.KeysDown) down = false;
        for (auto& down : io.MouseDown) down = false;
    }
    return consumed || (chat_.capturing(client) &&
        ((message >= WM_KEYFIRST && message <= WM_KEYLAST) ||
         (message >= WM_MOUSEFIRST && message <= WM_MOUSELAST)));
}

bool OpenGLChatOverlay::capturing(const AdapterClient& client) noexcept { return chat_.capturing(client); }

void OpenGLChatOverlay::shutdown() noexcept
{
    if (!imgui_) return;
    const auto previous_dc = wglGetCurrentDC();
    const auto previous_gl = wglGetCurrentContext();
    const bool changed = previous_gl != gl_;
    if (changed && !wglMakeCurrent(dc_, gl_)) wglMakeCurrent(nullptr, nullptr);
    Context active(imgui_);
    if (active.previous == imgui_) active.previous = nullptr;
    ImGui_ImplOpenGL2_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext(static_cast<ImGuiContext*>(imgui_));
    imgui_ = nullptr;
    window_ = nullptr;
    dc_ = nullptr;
    gl_ = nullptr;
    if (changed) wglMakeCurrent(previous_dc, previous_gl);
}

}
