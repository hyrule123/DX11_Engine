#pragma once

#include <Engine/Render/RenderPass/RenderPass.h>

#include <Engine/HLSL/UIPass/UIPass.hlsli>

#include <memory>
#include <vector>

namespace engine
{
	class ConstantBuffer;
	class Mesh;
	class PipelineState;
	class PixelShader;
	class ShaderResource;
	class Texture2D;

	// UIQuad::color용. 셰이더의 UnpackColor와 바이트 순서가 같아야 함
	constexpr uint32_t PackUIColor(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
	{
		return static_cast<uint32_t>(r)
			| (static_cast<uint32_t>(g) << 8)
			| (static_cast<uint32_t>(b) << 16)
			| (static_cast<uint32_t>(a) << 24);
	}

	// 화면 픽셀 좌표의 사각형 목록을 View 타깃에 그리는 범용 패스.
	// - 카메라·컬링·깊이를 사용하지 않는다. 제출한 순서가 곧 그리는 순서(나중 것이 위).
	// - 상태를 기억하지 않는다. 목록은 매 프레임 RenderManager::FrameEnd에서 비워지므로 매 프레임 다시 제출할 것.
	// - 텍스처나 PS가 바뀌는 지점에서만 드로우를 나눈다.
	// - 뷰포트는 항상 타깃 전체 (RenderViewDesc::viewport는 적용하지 않음).
	class UIPass
		: public RenderPass
	{
		ENTITY_INFO(UIPass, RenderPass);
	public:
		UIPass();
		virtual ~UIPass() override;

		virtual void Init() override;
		virtual void Execute(const RenderContext& ctx) override;

		// texture가 nullptr이면 1x1 흰색(= quad.color 단색), pixel_shader가 nullptr이면 기본 PS.
		// 기본 PS는 Texture2D<float4>만 받는다. 배열·정수 포맷 텍스처는 맞는 PS를 함께 넘길 것.
		void Push(const UIQuad& quad,
			const std::shared_ptr<ShaderResource>& texture = nullptr,
			const std::shared_ptr<PixelShader>& pixel_shader = nullptr);

		void Clear();

	private:
		// 텍스처와 PS가 같은 연속 구간
		struct DrawBatch
		{
			std::shared_ptr<ShaderResource> texture = {};
			std::shared_ptr<PixelShader> pixel_shader = {};
			uint32_t quad_begin = 0;
			uint32_t quad_count = 0;
		};

		void CreateQuadMesh();
		void CreatePipelineState();
		void CreateWhiteTexture();

		void UploadQuads(const RenderContext& ctx);
		void DrawBatches(const RenderContext& ctx);

	private:
		std::vector<UIQuad> quads_;
		std::vector<DrawBatch> batches_;
		InstanceDataAllocation quad_alloc_;		// Execute 안에서만 유효

		std::unique_ptr<Mesh> mesh_;
		std::unique_ptr<PipelineState> pipeline_state_;
		std::unique_ptr<ConstantBuffer> constant_buffer_;
		std::shared_ptr<PixelShader> default_pixel_shader_;
		std::shared_ptr<Texture2D> white_texture_;
	};
}