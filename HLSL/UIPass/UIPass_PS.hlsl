#include <Engine/HLSL/UIPass/UIPass.hlsli>

#include <Engine/HLSL/CommonSampler.hlsli>

Texture2D g_ui_texture : register(REG_T_UI_TEXTURE);

float4 main(UIVSOutput input) : SV_TARGET
{
	float2 texture_size;
	g_ui_texture.GetDimensions(texture_size.x, texture_size.y);

	return g_ui_texture.Sample(g_point_clamp_sampler, input.texel_pos / texture_size) * input.color;
}
