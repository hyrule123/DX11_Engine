#include "Engine/Core/pch.h"
#include "UIPass.h"

#include <Engine/Resource/GPU/Buffer/ConstantBuffer.h>
#include <Engine/Resource/GPU/Buffer/Texture2D.h>
#include <Engine/Resource/GPU/Mesh.h>
#include <Engine/Resource/GPU/PipelineState.h>
#include <Engine/Resource/GPU/RenderTargetGroup.h>
#include <Engine/Resource/GPU/Shader/PixelShader.h>
#include <Engine/Resource/GPU/State/BlendState.h>
#include <Engine/Resource/GPU/State/DepthStencilState.h>
#include <Engine/Resource/GPU/Vertex.h>

#include <Engine/Render/InstanceBufferPool.h>
#include <Engine/Render/RenderView.h>

#include <Engine/Core/Debug.h>

#include <array>

namespace engine
{
	namespace ui_pass
	{
		using Vertex = UIVSInput;

		constexpr auto kInputLayoutDescs = []()
			{
				std::array<D3D11_INPUT_ELEMENT_DESC, 2> descs = {};

				descs[0].SemanticName = "POSITION";
				descs[0].SemanticIndex = 0;
				descs[0].Format = DXGI_FORMAT_R32G32_FLOAT;
				descs[0].InputSlot = 0;
				descs[0].AlignedByteOffset = 0;
				descs[0].InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA;
				descs[0].InstanceDataStepRate = 0;

				descs[1] = vertex::instance_id::kInputLayoutDesc;

				return descs;
			}();
	}

	UIPass::UIPass()
		: Super(UIPass::kClassConcreteName, render_pass::ID::UI)
		, quads_()
		, batches_()
		, quad_alloc_()
		, mesh_()
		, pipeline_state_()
		, constant_buffer_()
		, default_pixel_shader_()
		, white_texture_()
	{}

	UIPass::~UIPass()
	{}

	void UIPass::Init()
	{
		Super::Init();

		CreateQuadMesh();
		CreatePipelineState();
		CreateWhiteTexture();

		constant_buffer_ = EntityManager::CreateEntity<ConstantBuffer>();
		CHECK(constant_buffer_->Create<UIPassData>());
	}

	void UIPass::Push(const UIQuad& quad, const std::shared_ptr<ShaderResource>& texture, const std::shared_ptr<PixelShader>& pixel_shader)
	{
		ASSERT_F(texture == nullptr || texture->GetSRV() != nullptr, "UIPass: SRV가 없는 텍스처입니다.");
		ASSERT_F(pixel_shader == nullptr || pixel_shader->IsReady(), "UIPass: 준비되지 않은 PS입니다.");

		const bool need_new_batch = batches_.empty()
			|| batches_.back().texture != texture
			|| batches_.back().pixel_shader != pixel_shader;

		if (need_new_batch)
		{
			DrawBatch& batch = batches_.emplace_back();
			batch.texture = texture;
			batch.pixel_shader = pixel_shader;
			batch.quad_begin = static_cast<uint32_t>(quads_.size());
		}

		quads_.push_back(quad);
		++batches_.back().quad_count;
	}

	void UIPass::Clear()
	{
		quads_.clear();
		batches_.clear();
	}

	void UIPass::Execute(const RenderContext& ctx)
	{
		if (quads_.empty())
		{
			return;
		}

		RenderTargetGroup* target = ctx.view.GetTarget();
		ASSERT_F(target != nullptr, "UIPass: View에 출력 대상이 설정되지 않았습니다.");
		if (target == nullptr)
		{
			return;
		}

		UploadQuads(ctx);

		const uint2 target_size = target->GetTargetSize();
		UIPassData pass_data = {};
		pass_data.target_size = float2(static_cast<float>(target_size.x), static_cast<float>(target_size.y));
		constant_buffer_->Upload(ctx.dc, pass_data);
		constant_buffer_->Bind(ctx.dc, ShaderStage::Vertex, REG_B_UI_PASS);

		target->BindOutputMerger(ctx.dc);	// RTV/DSV + 뷰포트(타깃 전체)

		pipeline_state_->Bind(ctx.dc);
		mesh_->Bind(ctx.dc);
		ctx.instance_buffers.Bind(ctx.dc, quad_alloc_, ShaderStage::Vertex, REG_T_INSTANCE_BUFFER);

		DrawBatches(ctx);

		quad_alloc_ = {};
	}

	void UIPass::UploadQuads(const RenderContext& ctx)
	{
		InstanceBufferPool& pool = ctx.instance_buffers;

		pool.BeginAllocation();
		quad_alloc_ = pool.Allocate(static_cast<uint32_t>(sizeof(UIQuad)), static_cast<uint32_t>(quads_.size()));

		pool.MapAll(ctx.dc);
		for (const UIQuad& quad : quads_)
		{
			pool.NextSlot(quad_alloc_).Write(quad);
		}
		pool.UnmapAll();
	}

	void UIPass::DrawBatches(const RenderContext& ctx)
	{
		const PixelShader* bound_pixel_shader = default_pixel_shader_.get();	// PipelineState::Bind가 바인딩한 상태

		for (const DrawBatch& batch : batches_)
		{
			const PixelShader* pixel_shader = batch.pixel_shader ? batch.pixel_shader.get() : default_pixel_shader_.get();
			if (bound_pixel_shader != pixel_shader)
			{
				pixel_shader->Bind(ctx.dc);
				bound_pixel_shader = pixel_shader;
			}

			ID3D11ShaderResourceView* srv = batch.texture ? batch.texture->GetSRV() : white_texture_->GetRawSRV();
			ctx.dc->PSSetShaderResources(REG_T_UI_TEXTURE.Get(), 1, &srv);

			mesh_->Draw(ctx.dc,
				{
					.instance_start = quad_alloc_.start + batch.quad_begin,
					.instance_count = batch.quad_count,
					.submesh_index = 0
				});
		}

		ID3D11ShaderResourceView* null_srv = nullptr;
		ctx.dc->PSSetShaderResources(REG_T_UI_TEXTURE.Get(), 1, &null_srv);
	}

	void UIPass::CreateQuadMesh()
	{
		// 단위 사각형. VS가 y를 뒤집으므로 화면에서는 왼쪽 위부터 시계 방향(앞면)
		std::vector<ui_pass::Vertex> vertices(4);
		vertices[0].position = float2(0.0f, 0.0f);
		vertices[1].position = float2(1.0f, 0.0f);
		vertices[2].position = float2(1.0f, 1.0f);
		vertices[3].position = float2(0.0f, 1.0f);

		AABB3D bounds;
		for (const ui_pass::Vertex& vertex : vertices)
		{
			bounds.Encapsulate(float3(vertex.position.x, vertex.position.y, 0.0f));
		}

		mesh_ = EntityManager::CreateEntity<Mesh>();
		CHECK(mesh_->CreateVertexBuffer<ui_pass::Vertex>(vertices, bounds));

		const std::vector<uint16_t> indices = { 0, 1, 2, 0, 2, 3 };
		CHECK(mesh_->CreateIndexBuffer(indices, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST));
	}

	void UIPass::CreatePipelineState()
	{
		pipeline_state_ = EntityManager::CreateEntity<PipelineState>();

		CHECK(pipeline_state_->SetVertexShader("Shader/UIPass_VS.cso"));
		CHECK(pipeline_state_->CreateInputLayout(ui_pass::kInputLayoutDescs));
		CHECK(pipeline_state_->SetPixelShader("Shader/UIPass_PS.cso"));
		default_pixel_shader_ = pipeline_state_->GetPixelShader();

		CHECK(pipeline_state_->SetRasterizerState("RSS_Solid_Back"));

		// 깊이 테스트/쓰기 없음: 제출 순서가 곧 앞뒤 순서
		std::shared_ptr<DepthStencilState> depth_stencil_state = EntityManager::CreateEntity<DepthStencilState>();
		{
			D3D11_DEPTH_STENCIL_DESC desc = {};
			desc.DepthEnable = FALSE;
			desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
			desc.DepthFunc = D3D11_COMPARISON_ALWAYS;
			desc.StencilEnable = FALSE;
			CHECK(depth_stencil_state->Create(desc));
		}
		pipeline_state_->SetDepthStencilState(depth_stencil_state);

		// 일반 알파 블렌딩 (straight alpha)
		std::shared_ptr<BlendState> blend_state = EntityManager::CreateEntity<BlendState>();
		{
			D3D11_BLEND_DESC desc = {};
			D3D11_RENDER_TARGET_BLEND_DESC& rt = desc.RenderTarget[0];
			rt.BlendEnable = TRUE;
			rt.SrcBlend = D3D11_BLEND_SRC_ALPHA;
			rt.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
			rt.BlendOp = D3D11_BLEND_OP_ADD;
			rt.SrcBlendAlpha = D3D11_BLEND_ONE;
			rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
			rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
			rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
			CHECK(blend_state->Create(desc));
		}
		pipeline_state_->SetBlendState(blend_state);
	}

	void UIPass::CreateWhiteTexture()
	{
		const uint32_t white = PackUIColor(255, 255, 255);

		D3D11_TEXTURE2D_DESC desc = {};
		desc.Width = 1;
		desc.Height = 1;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_IMMUTABLE;
		desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

		D3D11_SUBRESOURCE_DATA init_data = {};
		init_data.pSysMem = &white;
		init_data.SysMemPitch = sizeof(white);

		white_texture_ = EntityManager::CreateEntity<Texture2D>();
		CHECK(white_texture_->CreateTexture2D(&desc, &init_data));
		CHECK(white_texture_->GetRawSRV() != nullptr);
	}
}