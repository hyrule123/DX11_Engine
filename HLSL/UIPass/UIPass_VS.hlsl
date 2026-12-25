#include <Engine/HLSL/UIPass/UIPass.hlsli>

StructuredBuffer<UIQuad> g_ui_quads : register(REG_T_INSTANCE_BUFFER);

float4 UnpackColor(uint packed)
{
	return float4(
		packed & 0xFF,
		(packed >> 8) & 0xFF,
		(packed >> 16) & 0xFF,
		(packed >> 24) & 0xFF) / 255.0f;
}

UIVSOutput main(UIVSInput input)
{
	UIQuad quad = g_ui_quads[input.instance_id];

	// 픽셀 좌표(y 아래) → NDC(y 위)
	float2 pixel_pos = quad.dest_rect.xy + input.position * quad.dest_rect.zw;
	float2 ndc = pixel_pos / g_ui_pass.target_size * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f);

	UIVSOutput output;
	output.position = float4(ndc, 0.0f, 1.0f);
	output.texel_pos = quad.src_rect.xy + input.position * quad.src_rect.zw;
	output.color = UnpackColor(quad.color);
	output.user_data = quad.user_data;
	return output;
}
