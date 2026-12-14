using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*,UINT,UINT);
PresentFn oPresent = nullptr;

using CommandQueueFn = void(__stdcall*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
CommandQueueFn oCmd = nullptr;

using ResizeBuffers1Fn = HRESULT(__stdcall*)(
	IDXGISwapChain3*,
	UINT,
	UINT,
	UINT,
	DXGI_FORMAT,
	UINT,
	const UINT*,
	IUnknown* const*
	);
ResizeBuffers1Fn oResize = nullptr;

using ResizeBuffersFn = HRESULT(STDMETHODCALLTYPE*)(
	IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
ResizeBuffersFn oResizeBuffers = nullptr;

#include <algorithm>
#include <atomic>
#include <cctype>
#include <mutex>
#include <string>
#include <vector>
#include <queue>

#include "../../../../Libs/imgui/JetBrainsMonoNL-Regular.h"
typedef HRESULT(__thiscall* drawIndexed)(struct ID3D11DeviceContext*, unsigned int, unsigned int, int);
drawIndexed oDrawIndexed;

bool imguiInit = false;

ID3D11Device* d3d11Device = nullptr;
ID3D12Device* d3d12Device = nullptr;

#include <d3d11on12.h>

struct WrappedBuffer
{
	winrt::com_ptr<ID3D12Resource> native;
	winrt::com_ptr<ID3D11Resource> wrapped;
	winrt::com_ptr<ID3D11RenderTargetView> rtv;
};

winrt::com_ptr<ID3D11Device> nativeD3D11;
winrt::com_ptr<ID3D11DeviceContext> context;
static winrt::com_ptr<ID3D11Device>        g_d3d11Device;
static winrt::com_ptr<ID3D11DeviceContext> g_d3d11Context;
static winrt::com_ptr<ID3D11On12Device>    g_d3d11on12Device;
winrt::com_ptr<ID3D12CommandQueue> g_d3d12CommandQueue{};

static std::vector<WrappedBuffer> g_wrappedBuffers;
static std::vector<winrt::com_ptr<ID3D11RenderTargetView>> g_nativeRTVs;
static IDXGISwapChain3* g_nativeSwapChain = nullptr;
static winrt::com_ptr<ID3D12Device> g_on12D3D12Device;

static std::recursive_mutex g_renderMutex;
static std::mutex g_queueMutex;
static std::atomic_bool g_imguiInit{ false };
static bool g_imguiDx11Backend = false;
static bool g_imguiWin32Backend = false;
enum class ImGuiBackendMode { None, NativeD3D11, D3D11On12 };
static ImGuiBackendMode g_imguiBackendMode = ImGuiBackendMode::None;
static winrt::com_ptr<ID3D11Device> g_imguiDevice;
static winrt::com_ptr<ID3D12Device> g_wrappedDevice;
static IDXGISwapChain3* g_wrappedSwapChain = nullptr;
static ID3D11Device* g_nativeRTVDevice = nullptr;

struct FrameTransform {
	glm::vec3 mOrigin{};
	glm::vec3 mPlayerPos{};
};

static inline std::queue<FrameTransform> FrameTransforms = {};
static inline int transformDelay = 3;

class ScopedVirtualProtect {
public:
	ScopedVirtualProtect(void* addr, size_t size, DWORD newProtect,
		bool instruction = true)
		: addr(addr), size(size), instruction(instruction) {
		restore = VirtualProtect(addr, size, newProtect, &oldProtect);
	}
	~ScopedVirtualProtect() {
		if (restore) {
			VirtualProtect(addr, size, oldProtect, &oldProtect);
		}
		if (instruction) {
			FlushInstructionCache(GetCurrentProcess(), addr, size);
		}
	}

private:
	void* addr;
	size_t size;
	DWORD oldProtect;
	bool instruction;
	bool restore;
};

#define GLUE1(a, b) a##b
#define GLUE(a, b) GLUE1(a, b)
#define ScopedVP(ptr, ...)                                                     \
  ScopedVirtualProtect GLUE(svp, __LINE__)((void *)(ptr), __VA_ARGS__);

void SetupImGuiStyle() {
	// Comfortable Light Orange style by SouthCraftX from ImThemes
	ImGuiStyle& style = ImGui::GetStyle();

	style.Alpha = 1.0f;
	style.DisabledAlpha = 1.0f;
	style.WindowPadding = ImVec2(20.0f, 20.0f);
	style.WindowRounding = 11.5f;
	style.WindowBorderSize = 0.0f;
	style.WindowMinSize = ImVec2(20.0f, 20.0f);
	style.WindowTitleAlign = ImVec2(0.5f, 0.5f);
	style.WindowMenuButtonPosition = ImGuiDir_None;
	style.ChildRounding = 20.0f;
	style.ChildBorderSize = 1.0f;
	style.PopupRounding = 17.4f;
	style.PopupBorderSize = 1.0f;
	style.FramePadding = ImVec2(20.0f, 3.4f);
	style.FrameRounding = 11.9f;
	style.FrameBorderSize = 0.0f;
	style.ItemSpacing = ImVec2(8.9f, 13.4f);
	style.ItemInnerSpacing = ImVec2(7.1f, 1.8f);
	style.CellPadding = ImVec2(12.1f, 9.2f);
	style.IndentSpacing = 0.0f;
	style.ColumnsMinSpacing = 8.7f;
	style.ScrollbarSize = 11.6f;
	style.ScrollbarRounding = 15.9f;
	style.GrabMinSize = 3.7f;
	style.GrabRounding = 20.0f;
	style.TabRounding = 9.8f;
	style.TabBorderSize = 0.0f;
	style.TabMinWidthForCloseButton = 0.0f;
	style.ColorButtonPosition = ImGuiDir_Right;
	style.ButtonTextAlign = ImVec2(0.5f, 0.5f);
	style.SelectableTextAlign = ImVec2(0.0f, 0.0f);

	style.Colors[ImGuiCol_Text] = ImVec4(0.0f, 0.0f, 0.0f, 1.0f);
	style.Colors[ImGuiCol_TextDisabled] = ImVec4(0.7254902f, 0.68235296f, 0.54901963f, 1.0f);
	style.Colors[ImGuiCol_WindowBg] = ImVec4(0.92156863f, 0.9137255f, 0.8980392f, 1.0f);
	style.Colors[ImGuiCol_ChildBg] = ImVec4(0.90588236f, 0.8980392f, 0.88235295f, 1.0f);
	style.Colors[ImGuiCol_PopupBg] = ImVec4(0.92156863f, 0.9137255f, 0.8980392f, 1.0f);
	style.Colors[ImGuiCol_Border] = ImVec4(0.84313726f, 0.83137256f, 0.80784315f, 1.0f);
	style.Colors[ImGuiCol_BorderShadow] = ImVec4(0.92156863f, 0.9137255f, 0.8980392f, 1.0f);
	style.Colors[ImGuiCol_FrameBg] = ImVec4(0.8862745f, 0.8745098f, 0.84705883f, 1.0f);
	style.Colors[ImGuiCol_FrameBgHovered] = ImVec4(0.84313726f, 0.83137256f, 0.80784315f, 1.0f);
	style.Colors[ImGuiCol_FrameBgActive] = ImVec4(0.84313726f, 0.83137256f, 0.80784315f, 1.0f);
	style.Colors[ImGuiCol_TitleBg] = ImVec4(0.9529412f, 0.94509804f, 0.92941177f, 1.0f);
	style.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.9529412f, 0.94509804f, 0.92941177f, 1.0f);
	style.Colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.92156863f, 0.9137255f, 0.8980392f, 1.0f);
	style.Colors[ImGuiCol_MenuBarBg] = ImVec4(0.9019608f, 0.89411765f, 0.8784314f, 1.0f);
	style.Colors[ImGuiCol_ScrollbarBg] = ImVec4(0.9529412f, 0.94509804f, 0.92941177f, 1.0f);
	style.Colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.88235295f, 0.8666667f, 0.8509804f, 1.0f);
	style.Colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.84313726f, 0.83137256f, 0.80784315f, 1.0f);
	style.Colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.88235295f, 0.8666667f, 0.8509804f, 1.0f);
	style.Colors[ImGuiCol_CheckMark] = ImVec4(0.96862745f, 0.050980393f, 0.15686275f, 1.0f);
	style.Colors[ImGuiCol_SliderGrab] = ImVec4(0.9647059f, 0.8f, 0.02745098f, 1.0f);
	style.Colors[ImGuiCol_SliderGrabActive] = ImVec4(0.96862745f, 0.5882353f, 0.03529412f, 1.0f);
	style.Colors[ImGuiCol_Button] = ImVec4(0.88235295f, 0.8666667f, 0.8509804f, 1.0f);
	style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.81960785f, 0.8117647f, 0.8039216f, 1.0f);
	style.Colors[ImGuiCol_ButtonActive] = ImVec4(0.84705883f, 0.84705883f, 0.84705883f, 1.0f);
	style.Colors[ImGuiCol_Header] = ImVec4(0.85882354f, 0.8352941f, 0.7921569f, 1.0f);
	style.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.89411765f, 0.89411765f, 0.89411765f, 1.0f);
	style.Colors[ImGuiCol_HeaderActive] = ImVec4(0.92156863f, 0.9137255f, 0.8980392f, 1.0f);
	style.Colors[ImGuiCol_Separator] = ImVec4(0.87058824f, 0.8509804f, 0.80784315f, 1.0f);
	style.Colors[ImGuiCol_SeparatorHovered] = ImVec4(0.84313726f, 0.8156863f, 0.7490196f, 1.0f);
	style.Colors[ImGuiCol_SeparatorActive] = ImVec4(0.84313726f, 0.8156863f, 0.7490196f, 1.0f);
	style.Colors[ImGuiCol_ResizeGrip] = ImVec4(0.85490197f, 0.85490197f, 0.85490197f, 1.0f);
	style.Colors[ImGuiCol_ResizeGripHovered] = ImVec4(0.96862745f, 0.050980393f, 0.15686275f, 1.0f);
	style.Colors[ImGuiCol_ResizeGripActive] = ImVec4(0.0f, 0.0f, 0.0f, 1.0f);
	style.Colors[ImGuiCol_Tab] = ImVec4(0.92156863f, 0.9137255f, 0.8980392f, 1.0f);
	style.Colors[ImGuiCol_TabHovered] = ImVec4(0.88235295f, 0.8666667f, 0.8509804f, 1.0f);
	style.Colors[ImGuiCol_TabActive] = ImVec4(0.88235295f, 0.8666667f, 0.8509804f, 1.0f);
	style.Colors[ImGuiCol_TabUnfocused] = ImVec4(0.92156863f, 0.9137255f, 0.8980392f, 1.0f);
	style.Colors[ImGuiCol_TabUnfocusedActive] = ImVec4(0.8745098f, 0.7254902f, 0.42745098f, 1.0f);
	style.Colors[ImGuiCol_PlotLines] = ImVec4(0.47843137f, 0.4f, 0.29803923f, 1.0f);
	style.Colors[ImGuiCol_PlotLinesHovered] = ImVec4(0.9607843f, 0.019607844f, 0.11764706f, 1.0f);
	style.Colors[ImGuiCol_PlotHistogram] = ImVec4(0.90588236f, 0.6627451f, 0.30980393f, 1.0f);
	style.Colors[ImGuiCol_PlotHistogramHovered] = ImVec4(0.6392157f, 0.39607844f, 0.043137256f, 1.0f);
	style.Colors[ImGuiCol_TableHeaderBg] = ImVec4(0.9529412f, 0.94509804f, 0.92941177f, 1.0f);
	style.Colors[ImGuiCol_TableBorderStrong] = ImVec4(0.9529412f, 0.94509804f, 0.92941177f, 1.0f);
	style.Colors[ImGuiCol_TableBorderLight] = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
	style.Colors[ImGuiCol_TableRowBg] = ImVec4(0.88235295f, 0.8666667f, 0.8509804f, 1.0f);
	style.Colors[ImGuiCol_TableRowBgAlt] = ImVec4(0.9019608f, 0.89411765f, 0.8784314f, 1.0f);
	style.Colors[ImGuiCol_TextSelectedBg] = ImVec4(0.0627451f, 0.0627451f, 0.0627451f, 1.0f);
	style.Colors[ImGuiCol_DragDropTarget] = ImVec4(0.5019608f, 0.4862745f, 0.0f, 1.0f);
	style.Colors[ImGuiCol_NavHighlight] = ImVec4(0.73333335f, 0.70980394f, 0.0f, 1.0f);
	style.Colors[ImGuiCol_NavWindowingHighlight] = ImVec4(0.5019608f, 0.4862745f, 0.0f, 1.0f);
	style.Colors[ImGuiCol_NavWindowingDimBg] = ImVec4(0.8039216f, 0.8235294f, 0.45490196f, 0.502f);
	style.Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.8039216f, 0.8235294f, 0.45490196f, 0.502f);
	style.Alpha = 0.75f;
}
bool aaa2 = true;
	ImDrawData* ImguiCalc() {
		ImGuiIO& io = ImGui::GetIO();
		io.DeltaTime = 1 / 60.0f;
		static bool aaa = false;
		if (Address::getClientInstance() && (uintptr_t)Address::getLocalPlayer())
		{
			if (ImGui::IsKeyDown(ImGuiKey::ImGuiKey_Tab))
			{
				auto jds = ImVec2(420, 10);
				auto sda = ImVec2(400 + ImGui::GetContentRegionAvail().x, 700);
				ImGui::SetNextWindowPos(jds, ImGuiCond_FirstUseEver);
				ImGui::SetNextWindowSize(sda, ImGuiCond_FirstUseEver);
				ImGui::Begin("Tablist");
				if (!aaa)
				{
					ImVec2 winSize = ImGui::GetWindowSize();
					float baseWidth = 300.0f;
					float scale = winSize.x / baseWidth;
					if (scale < 0.1f) scale = 0.1f;
					if (scale > 1.35f) scale = 1.35f;
					ImGui::SetWindowFontScale(scale);
					aaa = true;
				}
				auto* level = Address::getLocalPlayer()->getLevel();
				auto players = level->getPlayerList();
				std::vector<PlayerListEntry> result;
				result.reserve(players->size());
				for (const auto& pair : *players)
				{
					if (!pair.second.name.empty())
					{
						result.push_back(pair.second);
					}
				}
				auto sortByName = [](const PlayerListEntry& a, const PlayerListEntry& b)
				{
					return std::lexicographical_compare(a.name.begin(), a.name.end(), b.name.begin(), b.name.end(),
						[](char c1, char c2)
					{
						return std::tolower(static_cast<unsigned char>(c1)) <
							std::tolower(static_cast<unsigned char>(c2));
					});
				};
				std::sort(result.begin(), result.end(), sortByName);
				for (size_t i = 0; i < result.size(); i++)
				{
					std::string platform;
					switch ((uint8_t)result[i].buildPlatform)
					{
					case 1:
						platform = "Android";
						break;
					case 2:
						platform = "iOS";
						break;
					case 4:
						platform = "Amazon";
						break;
					case 7:
					case 8:
						platform = "Windows";
						break;
					case 11:
						platform = "PlayStation";
						break;
					case 12:
						platform = "Nintendo Switch";
						break;
					case 13:
						platform = "Xbox";
						break;
					case 14:
						platform = "ChromeOS";
						break;
					default:
						platform = std::to_string((uint8_t)result[i].buildPlatform);
						break;
					}
					ImGui::Text("%s", std::string("Name: " + result[i].name + "\nPlatform: " + platform + "\n").c_str());
				}
				ImGui::End();

			}
		}
		else
			aaa = false;
		return ImGui::GetDrawData();
}

static bool InitD3D11On12(IDXGISwapChain3* swapChain)
{
	if (!swapChain)
		return false;

	winrt::com_ptr<ID3D12Device> device12;
	if (FAILED(swapChain->GetDevice(IID_PPV_ARGS(device12.put()))))
		return false;

	winrt::com_ptr<ID3D12CommandQueue> commandQueue;
	{
		std::lock_guard<std::mutex> lock(g_queueMutex);
		if (g_d3d12CommandQueue)
			commandQueue.copy_from(g_d3d12CommandQueue.get());
	}
	if (!commandQueue)
		return false;

	const D3D12_COMMAND_QUEUE_DESC queueDesc = commandQueue->GetDesc();
	if (queueDesc.Type != D3D12_COMMAND_LIST_TYPE_DIRECT)
		return false;

	winrt::com_ptr<ID3D12Device> queueDevice;
	if (FAILED(commandQueue->GetDevice(IID_PPV_ARGS(queueDevice.put()))) || queueDevice.get() != device12.get())
		return false;

	IUnknown* queues[] = { commandQueue.get() };
	const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED;
	HRESULT hr = D3D11On12CreateDevice(
		device12.get(), flags, nullptr, 0, queues, 1, 0,
		g_d3d11Device.put(), g_d3d11Context.put(), nullptr);
	if (FAILED(hr)) {
		g_d3d11Device = nullptr;
		g_d3d11Context = nullptr;
		return false;
	}

	if (FAILED(g_d3d11Device->QueryInterface(IID_PPV_ARGS(g_d3d11on12Device.put())))) {
		g_d3d11Device = nullptr;
		g_d3d11Context = nullptr;
		return false;
	}

	g_on12D3D12Device = device12;
	return true;
}

static bool CreateWrappedBuffers(IDXGISwapChain3* swapChain)
{
	if (!swapChain || !g_d3d11on12Device || !g_d3d11Device)
		return false;

	DXGI_SWAP_CHAIN_DESC desc{};
	if (FAILED(swapChain->GetDesc(&desc)) || desc.BufferCount == 0)
		return false;

	std::vector<WrappedBuffer> newBuffers(desc.BufferCount);
	D3D11_RESOURCE_FLAGS flags{};
	flags.BindFlags = D3D11_BIND_RENDER_TARGET;

	for (UINT i = 0; i < desc.BufferCount; ++i) {
		auto& buffer = newBuffers[i];
		HRESULT hr = swapChain->GetBuffer(i, IID_PPV_ARGS(buffer.native.put()));
		if (FAILED(hr))
			return false;

		hr = g_d3d11on12Device->CreateWrappedResource(
			buffer.native.get(), &flags,
			D3D12_RESOURCE_STATE_PRESENT,
			D3D12_RESOURCE_STATE_PRESENT,
			IID_PPV_ARGS(buffer.wrapped.put()));
		if (FAILED(hr))
			return false;

		hr = g_d3d11Device->CreateRenderTargetView(buffer.wrapped.get(), nullptr, buffer.rtv.put());
		if (FAILED(hr))
			return false;
	}

	g_wrappedBuffers.swap(newBuffers);
	g_wrappedSwapChain = swapChain;
	g_wrappedDevice.copy_from(g_on12D3D12Device.get());
	return true;
}

static void RenderD3D12(IDXGISwapChain3* swapChain)
{
	if (!swapChain || !g_d3d11on12Device ||
		!g_d3d11Context || !g_d3d11Device)
		return;

	DXGI_SWAP_CHAIN_DESC desc{};

	if (FAILED(swapChain->GetDesc(&desc)) || desc.BufferCount == 0)
		return;

	const bool recreateBuffers =
		g_wrappedBuffers.empty() ||
		g_wrappedSwapChain != swapChain ||
		g_wrappedDevice.get() != g_on12D3D12Device.get() ||
		g_wrappedBuffers.size() != desc.BufferCount;

	if (recreateBuffers)
	{
		g_wrappedBuffers.clear();
		g_wrappedSwapChain = nullptr;
		g_wrappedDevice = nullptr;

		if (!CreateWrappedBuffers(swapChain))
			return;
	}

	const UINT index = swapChain->GetCurrentBackBufferIndex();

	if (index >= g_wrappedBuffers.size())
		return;

	auto& buffer = g_wrappedBuffers[index];

	if (!buffer.wrapped || !buffer.rtv)
		return;

	ID3D11Resource* wrapped = buffer.wrapped.get();

	g_d3d11on12Device->AcquireWrappedResources(&wrapped, 1);

	ID3D11RenderTargetView* oldRTV = nullptr;
	ID3D11DepthStencilView* oldDSV = nullptr;

	g_d3d11Context->OMGetRenderTargets(
		1,
		&oldRTV,
		&oldDSV
	);

	ID3D11RenderTargetView* view = buffer.rtv.get();

	g_d3d11Context->OMSetRenderTargets(1, &view, nullptr);

	ImGui_ImplDX11_NewFrame();
	ImGui_ImplWin32_NewFrame();

	ImGui::NewFrame();

	ImguiCalc();

	ImGui::Render();

	ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

	g_d3d11Context->OMSetRenderTargets(
		1,
		&oldRTV,
		oldDSV
	);

	if (oldRTV)
		oldRTV->Release();

	if (oldDSV)
		oldDSV->Release();

	g_d3d11on12Device->ReleaseWrappedResources(&wrapped, 1);

	g_d3d11Context->Flush();
}

static bool CreateNativeD3D11RTVs(IDXGISwapChain3* swapChain)
{
	if (!swapChain || !nativeD3D11)
		return false;

	DXGI_SWAP_CHAIN_DESC desc{};
	if (FAILED(swapChain->GetDesc(&desc)) || desc.BufferCount == 0)
		return false;

	if (g_nativeSwapChain == swapChain && g_nativeRTVDevice == nativeD3D11.get() && g_nativeRTVs.size() == desc.BufferCount)
		return true;

	std::vector<winrt::com_ptr<ID3D11RenderTargetView>> newRTVs(desc.BufferCount);
	for (UINT i = 0; i < desc.BufferCount; ++i) {
		winrt::com_ptr<ID3D11Texture2D> backBuffer;
		HRESULT hr = swapChain->GetBuffer(i, IID_PPV_ARGS(backBuffer.put()));
		if (FAILED(hr))
			return false;
		hr = nativeD3D11->CreateRenderTargetView(backBuffer.get(), nullptr, newRTVs[i].put());
		if (FAILED(hr))
			return false;
	}

	g_nativeRTVs.swap(newRTVs);
	g_nativeSwapChain = swapChain;
	g_nativeRTVDevice = nativeD3D11.get();
	return true;
}

static void ShutdownImGui()
{
    g_imguiInit.store(false);

    if (g_imguiDx11Backend)
    {
        ImGui_ImplDX11_Shutdown();
        g_imguiDx11Backend = false;
    }

    if (g_imguiWin32Backend)
    {
        ImGui_ImplWin32_Shutdown();
        g_imguiWin32Backend = false;
    }

    if (ImGui::GetCurrentContext())
        ImGui::DestroyContext();

    g_imguiDevice = nullptr;
    g_imguiBackendMode = ImGuiBackendMode::None;
}

bool ImGUIInit(bool isNativeD3D11)
{
	if (!window)
		return false;

	ID3D11Device* device =
		isNativeD3D11 ? nativeD3D11.get() : g_d3d11Device.get();

	ID3D11DeviceContext* deviceContext =
		isNativeD3D11 ? context.get() : g_d3d11Context.get();

	if (!device || !deviceContext)
		return false;

	const ImGuiBackendMode requestedMode =
		isNativeD3D11
		? ImGuiBackendMode::NativeD3D11
		: ImGuiBackendMode::D3D11On12;

	if (g_imguiInit.load())
	{
		if (g_imguiBackendMode == requestedMode &&
			g_imguiDevice.get() == device)
		{
			return true;
		}

		ShutdownImGui();
	}

	IMGUI_CHECKVERSION();

	ImGui::CreateContext();

	ImGuiIO& io = ImGui::GetIO();

	SetupImGuiStyle();

	io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
	io.MouseDrawCursor = false;
	io.ConfigFlags |= ImGuiConfigFlags_IsTouchScreen;

	io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
	io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;

	io.FontDefault = io.Fonts->AddFontFromMemoryCompressedTTF(
		JetBrainsMonoNL_compressed_data,
		JetBrainsMonoNL_compressed_size,
		18.0f
	);

	io.IniFilename = nullptr;

	if (!ImGui_ImplDX11_Init(device, deviceContext))
	{
		ImGui::DestroyContext();
		return false;
	}

	g_imguiDx11Backend = true;

	if (!ImGui_ImplWin32_Init(window))
	{
		ShutdownImGui();
		return false;
	}

	g_imguiWin32Backend = true;

	g_imguiDevice.copy_from(device);
	g_imguiBackendMode = requestedMode;
	g_imguiInit.store(true);

	return true;
}


HRESULT STDMETHODCALLTYPE D3D12_PresentDetour(
	IDXGISwapChain* pSwapChain,
	UINT syncInterval,
	UINT flags)
{
	{
		std::lock_guard<std::recursive_mutex> lock(g_renderMutex);

		if (pSwapChain)
		{
			winrt::com_ptr<IDXGISwapChain3> swapChain3;

			if (SUCCEEDED(pSwapChain->QueryInterface(
				IID_PPV_ARGS(swapChain3.put()))))
			{
				winrt::com_ptr<ID3D11Device> d3d11;

				if (SUCCEEDED(swapChain3->GetDevice(
					IID_PPV_ARGS(d3d11.put()))))
				{
					nativeD3D11 = d3d11;
					nativeD3D11->GetImmediateContext(context.put());

					if (context &&
						CreateNativeD3D11RTVs(swapChain3.get()) &&
						ImGUIInit(true))
					{
						const UINT index =
							swapChain3->GetCurrentBackBufferIndex();

						if (index < g_nativeRTVs.size() &&
							g_nativeRTVs[index])
						{
							ImGui_ImplDX11_NewFrame();
							ImGui_ImplWin32_NewFrame();

							ImGui::NewFrame();
							ImguiCalc();
							ImGui::Render();

							ID3D11RenderTargetView* view =
								g_nativeRTVs[index].get();

							context->OMSetRenderTargets(
								1, &view, nullptr);

							ImGui_ImplDX11_RenderDrawData(
								ImGui::GetDrawData());

							context->Flush();
						}
					}
				}
				else
				{
					winrt::com_ptr<ID3D12Device> device12;

					if (SUCCEEDED(swapChain3->GetDevice(
						IID_PPV_ARGS(device12.put()))))
					{
						if (g_on12D3D12Device &&
							g_on12D3D12Device.get() != device12.get())
						{
							ShutdownImGui();

							g_wrappedBuffers.clear();
							g_wrappedSwapChain = nullptr;
							g_wrappedDevice = nullptr;

							g_d3d11on12Device = nullptr;
							g_d3d11Device = nullptr;
							g_d3d11Context = nullptr;
							g_on12D3D12Device = nullptr;

							std::lock_guard<std::mutex> queueLock(
								g_queueMutex);

							g_d3d12CommandQueue = nullptr;
						}

						if (!g_d3d11on12Device)
							InitD3D11On12(swapChain3.get());

						if (g_d3d11on12Device &&
							(!g_imguiInit.load() ||
								g_imguiBackendMode !=
								ImGuiBackendMode::D3D11On12))
						{
							ImGUIInit(false);
						}

						if (g_d3d11on12Device &&
							g_imguiInit.load() &&
							g_imguiBackendMode ==
							ImGuiBackendMode::D3D11On12)
						{
							RenderD3D12(swapChain3.get());
						}
					}
				}
			}
		}
	}

	return Memory::CallFunc<HRESULT, IDXGISwapChain*, UINT, UINT>(
		reinterpret_cast<void*>(oPresent),
		pSwapChain,
		syncInterval,
		flags);
}

static void InvalidateBackBuffers()
{
	ImFX::CleanupFX();
	if (context)
		context->OMSetRenderTargets(0, nullptr, nullptr);
	if (g_d3d11Context)
		g_d3d11Context->OMSetRenderTargets(0, nullptr, nullptr);
	g_nativeRTVs.clear();
	g_nativeSwapChain = nullptr;
	g_wrappedBuffers.clear();
	if (context)
		context->Flush();
	if (g_d3d11Context)
		g_d3d11Context->Flush();
	g_nativeRTVDevice = nullptr;
	g_wrappedSwapChain = nullptr;
	g_wrappedDevice = nullptr;
	g_nativeRTVDevice = nullptr;
}

HRESULT __stdcall resizeBuffersCallback(
	IDXGISwapChain3* swapChain, UINT BufferCount, UINT Width, UINT Height,
	DXGI_FORMAT Format, UINT SwapChainFlags, const UINT* pCreationNodeMask,
	IUnknown* const* ppPresentQueue)
{
	std::lock_guard<std::recursive_mutex> lock(g_renderMutex);
	InvalidateBackBuffers();
	return Memory::CallFunc<HRESULT, IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT, const UINT*, IUnknown* const*>(
		oResize, swapChain, BufferCount, Width, Height, Format, SwapChainFlags,
		pCreationNodeMask, ppPresentQueue);
}

HRESULT STDMETHODCALLTYPE resizeBuffersCallbackStandard(
	IDXGISwapChain* swapChain, UINT BufferCount, UINT Width, UINT Height,
	DXGI_FORMAT Format, UINT SwapChainFlags)
{
	std::lock_guard<std::recursive_mutex> lock(g_renderMutex);
	InvalidateBackBuffers();
	return Memory::CallFunc<HRESULT, IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT>(
		oResizeBuffers, swapChain, BufferCount, Width, Height, Format, SwapChainFlags);
}

WNDPROC wndProcO = nullptr;
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
LRESULT wndProcHook(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	{
		std::lock_guard<std::recursive_mutex> lock(g_renderMutex);
		if (g_imguiInit.load() && ImGui::GetCurrentContext()) {
			if (ImGui_ImplWin32_WndProcHandler(hWnd, uMsg, wParam, lParam))
				return 1;
		}
	}
	if (wndProcO)
		return CallWindowProc(wndProcO, hWnd, uMsg, wParam, lParam);
	return DefWindowProc(hWnd, uMsg, wParam, lParam);
}

void executeCommandListsHook(ID3D12CommandQueue* queue,UINT NumCommandLists,ID3D12CommandList* const* ppCommandLists)
{
	if (queue &&
		queue->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_DIRECT)
	{
		winrt::com_ptr<ID3D12Device> newDevice;
		winrt::com_ptr<ID3D12Device> oldDevice;

		if (SUCCEEDED(queue->GetDevice(IID_PPV_ARGS(newDevice.put()))))
		{
			bool replaceQueue = false;

			{
				std::lock_guard<std::mutex> lock(g_queueMutex);
				if (!g_d3d12CommandQueue)
				{
					replaceQueue = true;
				}
				else if (FAILED(g_d3d12CommandQueue->GetDevice(IID_PPV_ARGS(oldDevice.put()))))
				{
					replaceQueue = true;
				}
				else if (oldDevice.get() != newDevice.get())
				{
					replaceQueue = true;
				}
				if (replaceQueue)
					g_d3d12CommandQueue.copy_from(queue);
			}
		}
	}
	Memory::CallFunc<void>(oCmd,queue,NumCommandLists,ppCommandLists);
}

class DirectXHook : public FuncHook {
public:
	bool Initialize() override {
		std::this_thread::sleep_for(std::chrono::seconds(1));
		window = FindWindowA("Bedrock", "Minecraft");
		if (!window) {
			std::cout << "Minecraft window not found\n";
			return false;
		}

		SetLastError(0);
		const LONG_PTR previousWndProc = SetWindowLongPtrA(
			window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&wndProcHook));
		if (previousWndProc == 0 && GetLastError() != 0) {
			std::cout << "WndProc hook failed\n";
			return false;
		}
		wndProcO = reinterpret_cast<WNDPROC>(previousWndProc);

		if (kiero::init(kiero::RenderType::Auto) != kiero::Status::Success) {
			std::cout << "Kiero initialization failed\n";
			if (wndProcO)
				SetWindowLongPtrA(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(wndProcO));
			return false;
		}

		const auto renderType = kiero::getRenderType();
		if (renderType == kiero::RenderType::D3D12) {
			if (kiero::bind<&ID3D12CommandQueue::ExecuteCommandLists, CommandQueueFn>(&oCmd, executeCommandListsHook) != kiero::Status::Success) {
				std::cout << "CommandQueue hook failed\n";
				return false;
			}
		}

		if (kiero::bind<&IDXGISwapChain::ResizeBuffers, ResizeBuffersFn>(&oResizeBuffers, resizeBuffersCallbackStandard) != kiero::Status::Success) {
			std::cout << "ResizeBuffers hook failed\n";
			return false;
		}

		if (renderType == kiero::RenderType::D3D12) {
			if (kiero::bind<&IDXGISwapChain3::ResizeBuffers1, ResizeBuffers1Fn>(&oResize, resizeBuffersCallback) != kiero::Status::Success) {
				std::cout << "ResizeBuffers1 hook failed\n";
				return false;
			}
		}

		if (kiero::bind<&IDXGISwapChain::Present, PresentFn>(&oPresent, D3D12_PresentDetour) != kiero::Status::Success) {
			std::cout << "Present hook failed\n";
			return false;
		}
		return true;
	}

	static DirectXHook& Instance() {
		static DirectXHook instance;
		return instance;
	}
};
