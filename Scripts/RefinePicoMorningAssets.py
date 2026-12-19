"""Update the mobile-only sky, cabin master, and salt-flat mesh in Unreal Editor."""

import unreal as u

assets = u.EditorAssetLibrary
materials = u.MaterialEditingLibrary
meshes = u.get_default_object(u.StaticMeshEditorSubsystem)


def update_shader(path, description, code):
    material = assets.load_asset(path)
    assert material, path
    shader = next(node for node in u.ObjectIterator(u.MaterialExpressionCustom)
                  if node.get_outer() == material and node.get_editor_property("description") == description)
    shader.set_editor_property("code", code)
    materials.recompile_material(material)
    assert assets.save_loaded_asset(material, False), path
    print("PICO147_SHADER_SAVED", path)


update_shader(
    "/Game/CarConfigurator/VRWeather/M_PicoWeatherSky",
    "Mobile sky gradient and two bands of clouds",
    """
    // The directional light in the mobile showroom points away from this 08:00 sun.
    float3 direction = -Ray;
    float height = saturate(direction.z);
    float towardSun = saturate(dot(direction, float3(-0.25, 0.8660254, 0.4330127)));
    float elevation = smoothstep(0.0, 0.72, height);
    float horizon = 1.0 - smoothstep(0.0, 0.25, height);
    float3 sky = lerp(float3(0.54, 0.69, 0.80), float3(0.10, 0.28, 0.52), elevation);
    sky += horizon * float3(0.068, 0.066, 0.055);
    float sunHalo = towardSun * towardSun;
    sunHalo *= sunHalo;
    float sunDisc = smoothstep(0.99955, 0.99988, towardSun);
    float sunlight = 1.0 - saturate(Clouds + max(Fog, Dust));
    sky += sunlight * (sunHalo * float3(0.13, 0.10, 0.065) + sunDisc * float3(0.70, 0.60, 0.44));

    // Clear skies skip cloud noise. Coverage is uniform over the entire sky draw.
    [branch] if (Clouds > 0.005)
    {
        float2 p = direction.xy / (0.35 + height) * 2.5 + float2(Clock * 0.009, Clock * 0.002);
        float n = sin(p.x * 2.7 + sin(p.y * 2.35)) * 0.23
            + sin(p.y * 4.7 - p.x * 1.9) * 0.16
            + sin((p.x + p.y) * 8.3) * 0.08 + 0.50;
        float cloud = smoothstep(0.94 - Clouds * 0.8, 1.13 - Clouds * 0.8, n)
            * smoothstep(0.0, 0.11, height) * saturate(Clouds * 2.5);
        float3 cloudColor = lerp(float3(0.76, 0.80, 0.85), float3(0.26, 0.32, 0.41), Clouds);
        sky = lerp(sky * (1.0 - Clouds * 0.44), cloudColor, cloud);
    }
    float haze = saturate(max(Fog * 0.83, Dust * 0.70)) * lerp(1.0, 0.30, elevation);
    return lerp(sky, lerp(float3(0.48, 0.54, 0.62), float3(0.64, 0.39, 0.21), Dust), haze);
    """,
)

update_shader(
    "/Game/CarConfigurator/VRCabin/M_CabinOpaque",
    "Windshield daylight and cabin reflections",
    """
    float3 local = SurfacePosition - CabinOrigin;
    float side = dot(local, CabinSide);
    float forward = dot(local, CabinForward);
    float top = smoothstep(44.0, 59.0, local.z);
    float aperture = smoothstep(-63.0, -53.0, side + 0.34 * (forward + 76.0));
    float skyFacing = saturate(Normal.z);
    float windscreen = top * aperture * smoothstep(-139.0, -95.0, forward) * smoothstep(0.04, 0.58, skyFacing);
    float daytime = saturate(Daylight);
    float sun = windscreen * daytime;
    float3 shadowTint = lerp(float3(0.57, 0.62, 0.71), float3(0.76, 0.81, 0.88), daytime);
    float3 lit = Base * lerp(shadowTint, float3(1.12, 1.04, 0.95), sun);

    float fresnel = 1.0 - saturate(dot(Eye, Normal));
    float reflectionHeight = 2.0 * dot(Eye, Normal) * Normal.z - Eye.z;
    float strip = smoothstep(0.10, 0.92, reflectionHeight) * (0.25 + 0.75 * fresnel * fresnel);
    float gloss = 1.0 - saturate(Roughness);
    float3 sky = float3(0.078, 0.11, 0.17) * (0.26 + 0.74 * daytime);
    // Tint the indirect light with the surface color to retain the texture in sunlit areas.
    float3 bounce = Base * lerp(float3(0.05, 0.061, 0.087), float3(0.48, 0.39, 0.30), sun);
    bounce += sky * strip * gloss * gloss * (0.24 + 0.46 * sun);
    float screenBlend = saturate(Screen);
    TintedBase = lerp(lit, float3(0.003, 0.004, 0.009), screenBlend);
    return OldEmissive + lerp(bounce, sky * (0.038 + 0.20 * strip), screenBlend);
    """,
)

floor_path = "/Game/CarConfigurator/VRMeshes/SM_SaltFlatCracks_02"
floor = assets.load_asset(floor_path)
assert floor
previous = floor.get_num_triangles(1)
options = u.StaticMeshReductionOptions()
options.set_editor_property("auto_compute_lod_screen_size", False)
levels = []
for ratio, screen_size in [(1.0, 1.0), (0.035, 0.16)]:
    level = u.StaticMeshReductionSettings()
    level.set_editor_property("percent_triangles", ratio)
    level.set_editor_property("screen_size", screen_size)
    levels.append(level)
options.set_editor_property("reduction_settings", levels)
assert meshes.set_lods(floor, options) == 2
floor.set_minimum_lod_for_platform("Android", 1)
current = floor.get_num_triangles(1)
assert 0 < current < floor.get_num_triangles(0) * 0.05
assert assets.save_loaded_asset(floor, False), floor_path
print("PICO147_FLOOR_LOD", previous, current)
