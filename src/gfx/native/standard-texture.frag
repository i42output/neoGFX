vec4 texel_at(vec2 texCoord, int sampleId)
{
    vec4 texel = vec4(0.0);
    if (uTextureMultisample < 5) // Scaled
    {
        texel = texture(tex, texCoord).rgba;
    }
    else
    {
        texel = texelFetch(texMS, ivec2(texCoord * uTextureExtents), sampleId).rgba;
    }
    switch(uTextureDataFormat)
    {
    case 1: // RGBA
    case 2: // BGRA
    default:
        break;
    case 3: // Red
        texel = vec4(1.0, 1.0, 1.0, texel.r);
        break;
    case 4: // SubPixel
        texel = vec4(1.0, 1.0, 1.0, (texel.r + texel.g + texel.b) / 3.0);
        break;
    }
    return texel;
}
vec4 texel_at(vec2 texCoord)
{
    return texel_at(texCoord, gl_SampleID);
}
// n.b. as texel_at but the base level, so without implicit derivatives (which are undefined in non-uniform control flow, and
// which Direct3D's shader compiler only allows in a loop it can unroll): for sampling in loops (the filters' source textures
// have no mipmaps)
vec4 base_texel_at(vec2 texCoord, int sampleId)
{
    vec4 texel = vec4(0.0);
    if (uTextureMultisample < 5) // Scaled
    {
        texel = textureLod(tex, texCoord, 0.0).rgba;
    }
    else
    {
        texel = texelFetch(texMS, ivec2(texCoord * uTextureExtents), sampleId).rgba;
    }
    switch(uTextureDataFormat)
    {
    case 1: // RGBA
    case 2: // BGRA
    default:
        break;
    case 3: // Red
        texel = vec4(1.0, 1.0, 1.0, texel.r);
        break;
    case 4: // SubPixel
        texel = vec4(1.0, 1.0, 1.0, (texel.r + texel.g + texel.b) / 3.0);
        break;
    }
    return texel;
}
// texture coordinates wrapped (0 clamp to edge, 1 repeat, 2 mirrored repeat)
float wrap_texture_coordinate(float c, int mode)
{
    if (mode == 1)
        return fract(c);
    if (mode == 2)
    {
        float m = mod(c, 2.0);
        return m > 1.0 ? 2.0 - m : m;
    }
    return clamp(c, 0.0, 1.0);
}
vec4 wrapped_texel_at(vec2 texCoord)
{
    // (first, the coordinates' own transform: e.g. a glTF texture transform)
    texCoord = texCoord * uTextureCoordinateTransform.xy + uTextureCoordinateTransform.zw;
    vec2 wrapped = vec2(wrap_texture_coordinate(texCoord.x, uTextureWrap.x), wrap_texture_coordinate(texCoord.y, uTextureWrap.y));
    // n.b. derivatives of the unwrapped coordinates (no seams where they wrap)
    vec2 unwrapped = texCoord * uTextureWrapTransform.xy;
    vec4 texel = textureGrad(tex, wrapped * uTextureWrapTransform.xy + uTextureWrapTransform.zw, dFdx(unwrapped), dFdy(unwrapped));
    switch(uTextureDataFormat)
    {
    case 3: // Red
        texel = vec4(1.0, 1.0, 1.0, texel.r);
        break;
    case 4: // SubPixel
        texel = vec4(1.0, 1.0, 1.0, (texel.r + texel.g + texel.b) / 3.0);
        break;
    }
    return texel;
}
vec4 combined_texel_at(vec2 texCoord)
{
    vec4 sum = vec4(0.0, 0.0, 0.0, 0.0);
    for (int i = 0; i < gl_NumSamples; ++i)
    {
        sum += base_texel_at(texCoord, i);
    }
    return sum / float(gl_NumSamples);
}
void standard_texture_shader(inout vec4 color, inout vec4 function0, inout vec4 function1, inout vec4 function2, inout vec4 function3, inout vec4 function4, inout vec4 function5, inout vec4 function6)
{
    if (uTextureEnabled && !uTexturePassThrough)
    {
        vec4 texel = uTextureWrap.z != 0 ? wrapped_texel_at(TexCoord) : texel_at(TexCoord);
        switch(uTextureEffect)
        {
        case SHADER_EFFECT_None:
            color = texel.rgba * color;
            break;
        case SHADER_EFFECT_Colorize: // ColorizeAverage
            {
                float avg = (texel.r + texel.g + texel.b) / 3.0;
                color = vec4(avg, avg, avg, texel.a) * color;
            }
            break;
        case SHADER_EFFECT_ColorizeMaximum:
            {
                float maxChannel = max(texel.r, max(texel.g, texel.b));
                color = vec4(maxChannel, maxChannel, maxChannel, texel.a) * color;
            }
            break;
        case SHADER_EFFECT_ColorizeSpot:
            color = vec4(1.0, 1.0, 1.0, texel.a) * color;
            break;
        case SHADER_EFFECT_ColorizeAlpha:
            {
                float avg = (texel.r + texel.g + texel.b) / 3.0;
                color = vec4(1.0, 1.0, 1.0, texel.a * avg) * color;
            }
            break;
        case SHADER_EFFECT_Monochrome:
            {
                float gray = dot(color.rgb * texel.rgb, vec3(0.299, 0.587, 0.114));
                color = vec4(gray, gray, gray, texel.a) * color;
            }
            break;
        case SHADER_EFFECT_MultiplyAlpha:
            {
                color = vec4(texel.rgb * color.rgb * color.a, texel.a * color.a) * uEffectGain;
                float m = max(color.r, max(color.g, color.b));
                if (m > 1.0)
                    color = vec4((color / m).rgb, color.a);
                color.a = min(color.a, 1.0);
            }
            break;
        case SHADER_EFFECT_Blit:
            color = texel.rgba;
            break;
        case SHADER_EFFECT_Filter:
            break;
        case SHADER_EFFECT_Ignore:
            break;
        }
    }
}
