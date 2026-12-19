#include "Engine/Core/pch.h"
#include "GraphicsDevice.h"

#include <Engine/Manager/RenderManager.h>

#include <Engine/Resource/GPU/Buffer/RenderTarget.h>
#include <Engine/Resource/GPU/Buffer/DepthStencilTarget.h>
#include <Engine/Resource/GPU/RenderTargetGroup.h>

#include <Engine/Core/EngineMain.h>
#include <Engine/Core/Constants.h>
#include <Engine/Core/Debug.h>
#include <Engine/Core/DX11.h>


namespace engine
{
	GraphicsDevice::GraphicsDevice()
	{
	}

	GraphicsDevice::~GraphicsDevice()
	{
		// 보고 전에 자기 소유 리소스를 먼저 해제 (멤버 소멸은 본문 이후라 그대로 두면 오탐)
		swap_chain_RT_.reset();
		swap_chain_.Reset();

#ifndef NDEBUG
		ComPtr<ID3D11Debug> debug = {};
		if (SUCCEEDED(device_.As(&debug)))
		{
			context_->ClearState();
			context_->Flush();
			debug->ReportLiveDeviceObjects(D3D11_RLDO_DETAIL | D3D11_RLDO_IGNORE_INTERNAL);
		}
#endif
	}

	bool GraphicsDevice::Init()
	{
		bool result = CreateDeviceAndContext();
		if (false == result)
		{
			CHECK(false);
			return false;
		}

		result = SetResolution(EngineMain::GetInst().GetScreenWidth(), EngineMain::GetInst().GetScreenHeight());
		if (false == result)
		{
			CHECK(false);
			return false;
		}

		return true;
	}

	bool GraphicsDevice::CreateDeviceAndContext()
	{
		UINT device_flags = 0;
#ifdef _DEBUG
		device_flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif // _DEBUG

		const D3D_FEATURE_LEVEL feature_levels[] =
		{
			D3D_FEATURE_LEVEL_11_1,
		};

		HRESULT result = D3D11CreateDevice(
			nullptr,
			D3D_DRIVER_TYPE_HARDWARE,
			nullptr,
			device_flags,
			feature_levels,
			static_cast<UINT>(std::size(feature_levels)),
			D3D11_SDK_VERSION,
			device_.GetAddressOf(),
			&feature_level_,
			context_.GetAddressOf());

		if (FAILED(result))
		{
			ERR_MSG_HRESULT(result);
			return false;
		}

		// 필수 기능: ROV (발광 등 순서 의존 효과). D3D11.3(Windows 10) 런타임 + 하드웨어 지원 필요
		D3D11_FEATURE_DATA_D3D11_OPTIONS2 options2 = {};
		result = device_->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS2, &options2, sizeof(options2));
		CHECK_F(SUCCEEDED(result), "D3D11.3 runtime (Windows 10+) is required.");
		CHECK_F(options2.ROVsSupported == TRUE, "Rasterizer Ordered Views are not supported on this GPU.");

		return true;
	}

	void GraphicsDevice::ClearContextStates()
	{
		context_->ClearState();
		RenderManager::GetInst().OnClearContextStates();
	}
	void GraphicsDevice::OnScreenSizeChange(uint32_t width, uint32_t height)
	{
		bool result = SetResolution(width, height);
		ASSERT(result);
		RenderManager::GetInst().OnScreenSizeChange(width, height);
	}
	bool GraphicsDevice::SetResolution(uint32_t resolution_width, uint32_t resolution_height)
	{
		HRESULT hr = E_FAIL;

		//변경 전 초기화
		ClearContextStates();
		if (swap_chain_RT_) { swap_chain_RT_->Reset(); }
		else { swap_chain_RT_ = EntityManager::CreateEntity<RenderTargetGroup>(); }
		
		if (nullptr == swap_chain_)
		{
			HWND hwnd = EngineMain::GetInst().GetHWND();

			//스왑체인 새로 생성
			swap_chain_ = CreateSwapChain(hwnd, resolution_width, resolution_height);
			if (nullptr == swap_chain_)
			{
				CHECK_F(false, "Failed to create Swap Chain!");
				return false;
			}
		}
		else
		{
			//이미 생성된 경우 스왑체인 크기만 조절
			hr = swap_chain_->ResizeBuffers(0, resolution_width, resolution_height, DXGI_FORMAT_UNKNOWN, 0);
			if (FAILED(hr))
			{
				ERR_MSG_HRESULT(hr);
				return false;
			}
		}

#pragma region RTV
		//RTV 생성
		std::shared_ptr<RenderTarget> rt = EntityManager::CreateEntity<RenderTarget>();

		bool result = rt->CreateForSwapchain(swap_chain_);
		if (!result)
		{
			CHECK_F(false, "Failed to create Render Target");
			return false;
		}
		swap_chain_RT_->SetRenderTargets({ rt, });
#pragma endregion RTV

#pragma region DSV
		//DSV 생성
		std::shared_ptr<DepthStencilTarget> dsv = EntityManager::CreateEntity<DepthStencilTarget>();
		D3D11_TEXTURE2D_DESC depth_buffer_desc = {};
		depth_buffer_desc.Width = resolution_width;            // RTV의 가로 크기와 완전히 일치해야 합니다.
		depth_buffer_desc.Height = resolution_height;          // RTV의 세로 크기와 완전히 일치해야 합니다.
		depth_buffer_desc.MipLevels = 1;               // 깊이 버퍼는 밉맵이 필요 없으므로 1 고정입니다.
		depth_buffer_desc.ArraySize = 1;

		depth_buffer_desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
		// 멀티샘플링 설정 (RTV 생성할 때 넣은 Count, Quality 값과 무조건 일치해야 에러가 안 납니다)
		depth_buffer_desc.SampleDesc.Count = 1;
		depth_buffer_desc.SampleDesc.Quality = 0;

		depth_buffer_desc.Usage = D3D11_USAGE_DEFAULT;          // GPU가 매 프레임 읽고 쓸 것이므로 DEFAULT
		depth_buffer_desc.BindFlags = D3D11_BIND_DEPTH_STENCIL; // 이 텍스처의 용도는 깊이/스텐실 도화지임을 명시
		depth_buffer_desc.CPUAccessFlags = 0;
		depth_buffer_desc.MiscFlags = 0;

		result = dsv->CreateTexture2D(&depth_buffer_desc);
		CHECK(result);

		result = dsv->CreateDSV(nullptr);
		CHECK(result);
#pragma endregion DSV

		swap_chain_RT_->SetDepthStencilTarget(dsv);

		resolution_width_ = resolution_width;
		resolution_height_ = resolution_height;

		return true;
	}

	void GraphicsDevice::BindSwapChainRTV()
	{
		swap_chain_RT_->BindOutputMerger(context_.Get());
	}

	void GraphicsDevice::Present()
	{ 
		swap_chain_->Present(1, 0);
	}

	void GraphicsDevice::FrameEnd()
	{
		//View 영역으로 대체됨

		//// 1. 렌더 타겟 배경색으로 지우기
		//constexpr std::array<float, 4> color = { 0.1f, 0.1f, 0.1f, 1.0f };
		//swap_chain_RT_->ClearRenderTargetView(context_.Get(), color);

		//// 2. 깊이/스텐실 버퍼 초기화
		//swap_chain_RT_->ClearDepthStencilView(context_.Get(), 1.0f, 0);
	}

	ComPtr<IDXGISwapChain> GraphicsDevice::CreateSwapChain(HWND hwnd, uint32_t width, uint32_t height)
	{
		if (nullptr == device_ || NULL == hwnd)
		{
			ERR_MSG("D3D11 Device is not created yet!");
			return nullptr;
		}

		HRESULT hr = E_FAIL;

		// 1. D3D11 디바이스에서 DXGI 디바이스 인터페이스를 얻어옵니다.
		ComPtr<IDXGIDevice> pDXGIDevice = {};
		hr = device_->QueryInterface(__uuidof(IDXGIDevice), (void**)pDXGIDevice.GetAddressOf());
		if (FAILED(hr)) 
		{
			ERR_MSG_HRESULT(hr);
			return nullptr; 
		}

		// 2. DXGI 디바이스에서 그래픽 카드(어댑터) 정보를 얻어옵니다.
		ComPtr<IDXGIAdapter> pDXGIAdapter = {};
		hr = pDXGIDevice->GetAdapter(pDXGIAdapter.GetAddressOf());
		if (FAILED(hr))
		{
			ERR_MSG_HRESULT(hr);
			return nullptr;
		}

		// 3. 어댑터에서 최종적으로 DXGI 팩토리를 얻어옵니다.
		ComPtr<IDXGIFactory> pDXGIFactory = {};
		hr = pDXGIAdapter->GetParent(__uuidof(IDXGIFactory), (void**)pDXGIFactory.GetAddressOf());
		if (FAILED(hr))
		{
			ERR_MSG_HRESULT(hr);
			return nullptr;
		}

		// 4. 스왑 체인 설정
		DXGI_SWAP_CHAIN_DESC sd = {};
		sd.BufferCount = 2;                         // 후면 버퍼 2개
		sd.BufferDesc.Width = width;                // 해상도 너비
		sd.BufferDesc.Height = height;              // 해상도 높이
		sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; // 픽셀 포맷
		sd.BufferDesc.RefreshRate.Numerator = 60;
		sd.BufferDesc.RefreshRate.Denominator = 1;
		sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
		sd.OutputWindow = hwnd;                     // 출력할 윈도우 핸들!
		sd.SampleDesc.Count = 1;
		sd.SampleDesc.Quality = 0;
		sd.Windowed = TRUE;                         // 창 모드

		//DXGI WARNING: IDXGIFactory::CreateSwapChain: Blt-model swap effects (DXGI_SWAP_EFFECT_DISCARD and DXGI_SWAP_EFFECT_SEQUENTIAL) are legacy swap effects that are predominantly superceded by their flip-model counterparts (DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL and DXGI_SWAP_EFFECT_FLIP_DISCARD)
		sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

		// 5. 얻어낸 DXGI 팩토리를 이용해 스왑 체인 생성
		// 첫 번째 인자로 팩토리가 아니라 D3D11 디바이스를 넘겨주는 것에 주의하세요.
		ComPtr<IDXGISwapChain> swap_chain = {};
		hr = pDXGIFactory->CreateSwapChain(device_.Get(), &sd, swap_chain.ReleaseAndGetAddressOf());
		if (FAILED(hr))
		{
			ERR_MSG_HRESULT(hr);
			return nullptr;
		}
		
		return swap_chain;
	}
}