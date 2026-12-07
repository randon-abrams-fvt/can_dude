#include "app.hpp"
#include "font.hpp"
#include "resources.h"
#include "windows_dialog.hpp"

#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <imgui.h>
#include <implot.h>
#include <backends/imgui_impl_dx11.h>
#include <backends/imgui_impl_win32.h>

#include <stdexcept>
#include <string>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {

using Microsoft::WRL::ComPtr;
UINT resize_width{};
UINT resize_height{};

void check(HRESULT result, const char* operation) {
    if (FAILED(result)) {
        throw std::runtime_error(std::string(operation) + " failed (HRESULT " +
                                 std::to_string(result) + ")");
    }
}

LRESULT WINAPI window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (ImGui_ImplWin32_WndProcHandler(window, message, wparam, lparam)) {
        return 1;
    }
    switch (message) {
    case WM_SIZE:
        if (wparam != SIZE_MINIMIZED) {
            resize_width = LOWORD(lparam);
            resize_height = HIWORD(lparam);
        }
        return 0;
    case WM_SYSCOMMAND:
        if ((wparam & 0xfff0) == SC_KEYMENU) {
            return 0;
        }
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

struct Renderer {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swap_chain;
    ComPtr<ID3D11RenderTargetView> target;

    explicit Renderer(HWND window) {
        DXGI_SWAP_CHAIN_DESC descriptor{};
        descriptor.BufferCount = 2;
        descriptor.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        descriptor.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        descriptor.OutputWindow = window;
        descriptor.SampleDesc.Count = 1;
        descriptor.Windowed = TRUE;
        descriptor.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        const D3D_FEATURE_LEVEL levels[]{D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
        check(D3D11CreateDeviceAndSwapChain(
                  nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
                  D3D11_SDK_VERSION, &descriptor, swap_chain.GetAddressOf(),
                  device.GetAddressOf(), nullptr, context.GetAddressOf()),
              "DirectX initialization");
        create_target();
    }

    void create_target() {
        ComPtr<ID3D11Texture2D> back_buffer;
        check(swap_chain->GetBuffer(0, IID_PPV_ARGS(back_buffer.GetAddressOf())), "Get back buffer");
        check(device->CreateRenderTargetView(back_buffer.Get(), nullptr, target.GetAddressOf()),
              "Create render target");
    }

    void resize() {
        if (!resize_width || !resize_height) {
            return;
        }
        context->OMSetRenderTargets(0, nullptr, nullptr);
        target.Reset();
        check(swap_chain->ResizeBuffers(0, resize_width, resize_height, DXGI_FORMAT_UNKNOWN, 0),
              "Resize buffers");
        resize_width = resize_height = 0;
        create_target();
    }
};

struct Gui {
    bool platform_ready{};
    bool renderer_ready{};
    Gui() {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImPlot::CreateContext();
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard |
                                     ImGuiConfigFlags_DockingEnable;
        ImGui::StyleColorsDark();
    }
    ~Gui() {
        if (renderer_ready) {
            ImGui_ImplDX11_Shutdown();
        }
        if (platform_ready) {
            ImGui_ImplWin32_Shutdown();
        }
        ImPlot::DestroyContext();
        ImGui::DestroyContext();
    }
};

int run(HWND window) {
    Renderer renderer(window);
    Gui gui;
    const auto instance = GetModuleHandleW(nullptr);
    const auto font_resource = FindResourceW(instance, MAKEINTRESOURCEW(IDR_UI_FONT), RT_RCDATA);
    if (!font_resource) {
        throw std::runtime_error("Embedded Roboto Mono Nerd Font resource was not found");
    }
    const auto font_data = LoadResource(instance, font_resource);
    if (!font_data) {
        throw std::runtime_error("Cannot read the embedded Roboto Mono Nerd Font resource");
    }
    can_dude::load_ui_font(LockResource(font_data), SizeofResource(instance, font_resource));
    gui.platform_ready = ImGui_ImplWin32_Init(window);
    gui.renderer_ready = ImGui_ImplDX11_Init(renderer.device.Get(), renderer.context.Get());
    if (!gui.platform_ready || !gui.renderer_ready) {
        throw std::runtime_error("ImGui backend initialization failed");
    }
    can_dude::App app([window] { return can_dude::choose_dbc_file(window); });
    ShowWindow(window, SW_SHOWDEFAULT);
    UpdateWindow(window);
    bool quit = false;
    while (!quit) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
            if (message.message == WM_QUIT) {
                quit = true;
            }
        }
        if (quit) {
            break;
        }
        if (IsIconic(window)) {
            Sleep(20);
            continue;
        }
        renderer.resize();
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        app.render();
        ImGui::Render();
        constexpr float background[]{0.10f, 0.10f, 0.10f, 1.0f};
        ID3D11RenderTargetView* target = renderer.target.Get();
        renderer.context->OMSetRenderTargets(1, &target, nullptr);
        renderer.context->ClearRenderTargetView(target, background);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        const HRESULT result = renderer.swap_chain->Present(1, 0);
        check(result, "Present");
        if (result == DXGI_STATUS_OCCLUDED) {
            Sleep(40);
        }
    }
    return 0;
}

}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    ImGui_ImplWin32_EnableDpiAwareness();
    const wchar_t* class_name = L"CanDudeWindow";
    WNDCLASSEXW window_class{sizeof(WNDCLASSEXW)};
    window_class.style = CS_CLASSDC;
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.lpszClassName = class_name;
    if (!RegisterClassExW(&window_class)) {
        MessageBoxW(nullptr, L"Cannot register window class.", L"CAN Dude", MB_ICONERROR);
        return 1;
    }
    HWND window = CreateWindowW(class_name, L"CAN Dude", WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT, 1600, 900,
                                nullptr, nullptr, instance, nullptr);
    int result = 1;
    if (!window) {
        MessageBoxW(nullptr, L"Cannot create window.", L"CAN Dude", MB_ICONERROR);
    } else {
        try {
            result = run(window);
        } catch (const std::exception& error) {
            MessageBoxA(window, error.what(), "CAN Dude", MB_ICONERROR);
        }
        DestroyWindow(window);
    }
    UnregisterClassW(class_name, instance);
    return result;
}
