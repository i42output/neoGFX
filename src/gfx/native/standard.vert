void standard_vertex_shader(inout vec3 coord, inout vec4 color, inout vec3 worldNormal)
{
    vec4 position = vec4(coord, 1.0);
    // GPU model transformation (see game::model_transformation): the model table maps an entity id to the
    // index of its model matrix in the model matrices; any skin joint matrices (or, instanced, its other instances'
    // model matrices) follow it
    if (VertexModel > 0.0)
    {
        uint first = bModelTable[uModelTableBase + uint(VertexModel + 0.5)];
        vec3 normal = VertexNormal;
        if (any(greaterThan(VertexWeights, vec4(0.0))))
        {
            vec4 skinned = vec4(0.0);
            vec3 skinnedNormal = vec3(0.0);
            for (int i = 0; i < 4; ++i)
                if (VertexWeights[i] > 0.0)
                {
                    mat4 joint = bModelMatrices[first + 1u + uint(VertexJoints[i] + 0.5)];
                    skinned += VertexWeights[i] * (joint * position);
                    skinnedNormal += VertexWeights[i] * (mat3(joint) * normal);
                }
            position = skinned;
            normal = skinnedNormal;
        }
        // (instanced (see game::model_transformation::instances): each instance's model matrix follows the one before it)
        mat4 model = bModelMatrices[first + uint(gl_InstanceID)];
        position = model * position;
        coord = position.xyz / position.w;
        // a directional light in world space (uSceneLight.xyz towards the light; w is the scene_lighting: 0 unlit,
        // 1 per vertex (ambient plus diffuse), 2 physically based (per pixel, by the PBR fragment shader))
        if (uSceneLight.w > 0.0 && dot(normal, normal) > 0.0)
        {
            // the normal matrix: the cofactor matrix of the model's upper 3x3 (the transpose of its inverse scaled by
            // its determinant, so the determinant's sign keeps mirrored normals facing out)
            mat3 m = mat3(model);
            mat3 cofactor = mat3(cross(m[1], m[2]), cross(m[2], m[0]), cross(m[0], m[1]));
            worldNormal = normalize(cofactor * normal) * sign(dot(m[0], cross(m[1], m[2])));
            if (uSceneLight.w < 1.5)
            {
                vec3 light = vec3(0.35 + 0.65 * max(dot(worldNormal, uSceneLight.xyz), 0.0));
                // point lights (see i_standard_shader_program::scene_lights): radiance on the PBR scale (on which the
                // directional light's is 2.8)
                for (uint i = 0u; i < uSceneLightCount; ++i)
                {
                    vec4 lightPosition = bLights[uSceneLightBase + i * 2u];
                    vec4 lightRadiance = bLights[uSceneLightBase + i * 2u + 1u];
                    vec3 toLight = lightPosition.xyz - coord;
                    float distance2 = max(dot(toLight, toLight), 1e-4);
                    float window = 1.0;
                    if (lightRadiance.w > 0.0)
                    {
                        float ratio = distance2 / (lightRadiance.w * lightRadiance.w);
                        window = clamp(1.0 - ratio * ratio, 0.0, 1.0);
                        window *= window;
                    }
                    light += (0.65 / 2.8) * lightRadiance.rgb * max(dot(worldNormal, toLight * inversesqrt(distance2)), 0.0) * window / distance2;
                }
                color.rgb *= light;
            }
        }
    }
    // n.b. w is kept so that a projective transformation matrix gets its perspective divide; for the
    // usual orthographic projection and affine transformation w is 1 regardless
    gl_Position = uProjectionMatrix * (uTransformationMatrix * position);
    color.a *= uOpacity;
}
