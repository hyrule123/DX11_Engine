#ifndef HLSL_UI_PASS
#define HLSL_UI_PASS

#include <Engine/HLSL/Core/CoreMinimal.hlsli>
#include <Engine/HLSL/RenderPass.hlsli>

#define REG_B_UI_PASS		REG_B_PER_PASS_1
#define REG_T_UI_TEXTURE	REG_T_PER_MATERIAL_0

// 사각형 하나 (인스턴스 데이터)
// 좌표는 전부 픽셀 단위, 왼쪽 위 원점, y는 아래로 증가
struct UIQuad
{
	float4 dest_rect;	// 화면: x, y, width, height
	float4 src_rect;	// 텍스처: x, y, width, height (0~1 UV가 아니라 텍셀 단위)
	uint color;			// 곱할 색 RGBA8 (R이 최하위 바이트). engine::PackUIColor로 만들 것
	uint user_data;		// 엔진은 해석하지 않고 PS에 그대로 전달
};

struct alignas(16) UIPassData
{
	float2 target_size;	// 출력 대상 크기(픽셀)
	float2 padding_0;
};

struct UIVSInput
{
	float2 position SEMANTIC(POSITION);	// 단위 사각형 (0,0) ~ (1,1)

#ifdef __HLSL
	uint instance_id : INSTANCE_ID;
#endif //__HLSL
};

#ifdef __HLSL

// 커스텀 PS도 이 구조체를 입력으로 받음
// 출력은 알파를 미리 곱하지 않은 색(straight alpha)
struct UIVSOutput
{
	float4 position : SV_Position;
	float2 texel_pos : TEXCOORD;						// 텍셀 좌표. Load에는 floor해서 사용
	nointerpolation float4 color : COLOR;
	nointerpolation uint user_data : USER_DATA;
};

cbuffer CB_UIPass : register(REG_B_UI_PASS)
{
	UIPassData g_ui_pass;
}

#endif //__HLSL

#endif//HLSL_UI_PASS
