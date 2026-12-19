"""Calibrate the PICO sky and precipitation against the Windows weather presets."""

import unreal as u

assets = u.EditorAssetLibrary
ed = u.MaterialEditingLibrary
root = "/Game/CarConfigurator/VRWeather/"
collection = assets.load_asset("/Game/UltraDynamicSky/Materials/Weather/UltraDynamicWeather_Parameters")


def find_shader(material, description):
    return next(node for node in u.ObjectIterator(u.MaterialExpressionCustom)
                if node.get_outer() == material and node.get_editor_property("description") == description)


def connect_inputs(material, shader, sources):
    pins = list(shader.get_editor_property("inputs"))
    existing = {str(pin.get_editor_property("input_name")) for pin in pins}
    for name in sources:
        if name not in existing:
            pin = u.CustomInput()
            pin.set_editor_property("input_name", name)
            pins.append(pin)
    shader.set_editor_property("inputs", pins)
    for name, (source, output) in sources.items():
        assert ed.connect_material_expressions(source, output, shader, name), name


def collection_node(material, parameter, position):
    for source in u.ObjectIterator(u.MaterialExpressionCollectionParameter):
        if source.get_outer() == material and str(source.get_editor_property("parameter_name")) == parameter:
            return source
    source = ed.create_material_expression(material, u.MaterialExpressionCollectionParameter, -880, position)
    source.set_editor_property("collection", collection)
    source.set_editor_property("parameter_name", parameter)
    return source


def save(material):
    ed.recompile_material(material)
    assert assets.save_loaded_asset(material, False), material.get_path_name()
    print("PICO_WEATHER_SHADER", material.get_path_name())


sky = assets.load_asset(root + "M_PicoWeatherSky")
sky_shader = find_shader(sky, "Mobile sky gradient and two bands of clouds")
texture = assets.load_asset("/Game/UltraDynamicSky/Textures/Clouds/CloudsAlpha")
assert texture
cloud_texture = next((node for node in u.ObjectIterator(u.MaterialExpressionTextureObject)
                      if node.get_outer() == sky and node.get_editor_property("texture") == texture), None)
if not cloud_texture:
    cloud_texture = ed.create_material_expression(sky, u.MaterialExpressionTextureObject, -880, 510)
    cloud_texture.set_editor_property("texture", texture)
    cloud_texture.set_editor_property("sampler_type", u.MaterialSamplerType.SAMPLERTYPE_ALPHA)
connect_inputs(sky, sky_shader, {
    "Rain": (collection_node(sky, "Raining", 320), ""),
    "Snow": (collection_node(sky, "Snowing", 400), ""),
    "Lightning": (collection_node(sky, "Lightning Color", 475), ""),
    "CloudTexture": (cloud_texture, ""),
})
sky_shader.set_editor_property("code", """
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

    [branch] if (Clouds > 0.005)
    {
        float morning = smoothstep(0.04, 0.92, towardSun);
        float overcast = smoothstep(0.40, 0.76, Clouds);
        float storm = saturate(max(Rain, Snow * 1.65));
        float3 blue = lerp(float3(0.045, 0.105, 0.225), float3(0.53, 0.63, 0.73), morning);
        blue += horizon * float3(0.035, 0.049, 0.064);
        float3 lid = lerp(float3(0.105, 0.161, 0.30), float3(0.32, 0.48, 0.64), morning);
        float3 rainLid = lerp(float3(0.145, 0.219, 0.365), float3(0.43, 0.57, 0.72), morning);
        float3 snowLid = lerp(float3(0.143, 0.200, 0.327), float3(0.44, 0.57, 0.70), morning);
        float3 stormLid = lerp(snowLid, rainLid, step(Snow, Rain));
        lid = lerp(lid, stormLid, storm);

        // Sample the project's cloud mask at two scales on the projected cloud layer.
        float2 drift = float2(Clock * 0.0032, Clock * 0.0014);
        float2 p = direction.xy * (0.15 / (0.085 + height));
        float billows = Texture2DSample(CloudTexture, CloudTextureSampler, p + drift).r;
        float detail = Texture2DSample(CloudTexture, CloudTextureSampler, p * 3.1 - drift + float2(0.29, 0.42)).r;
        float shape = billows * 0.72 + detail * 0.28;
        float coverage = smoothstep(0.66 - Clouds * 0.32, 0.82 - Clouds * 0.32, shape);
        float cloudBody = smoothstep(0.30, 0.88, shape + detail * 0.2);
        float3 cloudLit = lerp(float3(0.12, 0.19, 0.30), float3(0.48, 0.54, 0.62), cloudBody);
        cloudLit *= lerp(0.83, 1.25, morning);
        cloudLit = lerp(cloudLit, lid + (shape - 0.4) * 0.15, overcast);
        sky = lerp(lerp(blue, lid, overcast), cloudLit, coverage * (0.93 - 0.32 * overcast));
        sky += horizon * overcast * float3(0.025, 0.035, 0.05);
    }
    float haze = saturate(max(Fog * 0.48, Dust * 0.72)) * lerp(1.0, 0.28, elevation);
    float3 hazeColor = lerp(float3(0.27, 0.39, 0.58), float3(0.64, 0.39, 0.21), Dust);
    return lerp(sky, hazeColor, haze) + Lightning.rgb * (0.52 + 0.48 * sunHalo);
""")
save(sky)

particles = assets.load_asset(root + "M_PicoPrecipitation")
motion = find_shader(particles, "GPU-animated precipitation without a particle simulation")
mask = find_shader(particles, "Rain streak or snowflake silhouette")
uv = next(node for node in u.ObjectIterator(u.MaterialExpressionTextureCoordinate) if node.get_outer() == particles)
depth = next((node for node in u.ObjectIterator(u.MaterialExpressionPixelDepth)
              if node.get_outer() == particles), None)
if not depth:
    depth = ed.create_material_expression(particles, u.MaterialExpressionPixelDepth, -650, 710)
connect_inputs(particles, motion, {"UV": (uv, "")})
connect_inputs(particles, mask, {"ViewDepth": (depth, "")})
motion.set_editor_property("code", """
    float rain = step(max(Snow, Dust), Rain);
    float phase = frac(Seed - Clock * lerp(0.23, 1.60, rain));
    float snowDrift = sin(Seed * 41 + Clock * 2.4) * (40 + Dust * 100);
    float wind = phase * lerp(80.0, 155.0, rain);
    float lean = (UV.x - 0.5) * lerp(1.4, 8.0, rain);
    return float3(wind + lean + snowDrift * (1.0 - rain), wind * 0.35, (phase - 0.5) * 1040.0);
""")
mask.set_editor_property("code", """
    float rain = step(max(Snow, Dust), Rain);
    float columns = lerp(2.0, 3.0, rain);
    float x = UV.x - 0.5;
    float strip = min(UV.y * columns, columns - 0.0001);
    float y = frac(strip) - 0.5;
    float random = frac(Seed * 37.2 + floor(strip) * 0.618);
    float2 p = float2(x - (random - 0.5) * 0.34, y + (random - 0.5) * 0.15);
    float circle = 1.0 - dot(p, p) * 9.0;
    float streak = min(0.40 - abs(p.x) * (1.10 + random * 0.55), 0.19 - abs(p.y)) * 8.0;
    float nearFade = smoothstep(115.0, 255.0, ViewDepth);
    return lerp(circle, streak, rain) * nearFade * step(random, saturate(max(Rain, max(Snow, Dust))));
""")
color = find_shader(particles, "Precipitation color")
color.set_editor_property("code", """
    float3 cold = lerp(float3(0.75, 0.82, 0.92), float3(0.42, 0.53, 0.70), step(Snow, Rain));
    return lerp(cold, float3(0.51, 0.36, 0.22), Dust * 0.85);
""")
save(particles)

shadow_name = "M_PicoWeatherContactShadow"
shadow = assets.load_asset(root + shadow_name) if assets.does_asset_exist(root + shadow_name) else None
if not shadow:
    shadow = u.AssetToolsHelpers.get_asset_tools().create_asset(
        shadow_name, root.rstrip("/"), u.Material, u.MaterialFactoryNew())
    assert shadow
    shadow.set_editor_property("shading_model", u.MaterialShadingModel.MSM_UNLIT)
    shadow.set_editor_property("blend_mode", u.BlendMode.BLEND_TRANSLUCENT)
    texcoord = ed.create_material_expression(shadow, u.MaterialExpressionTextureCoordinate, -450, 150)
    opacity = ed.create_material_expression(shadow, u.MaterialExpressionCustom, -220, 150)
    opacity.set_editor_property("output_type", u.CustomMaterialOutputType.CMOT_FLOAT1)
    opacity.set_editor_property("code", """
        float2 p = (UV - 0.5) * 2.0;
        return (1.0 - smoothstep(0.11, 1.0, dot(p, p))) * 0.43;
    """)
    connect_inputs(shadow, opacity, {"UV": (texcoord, "")})
    assert ed.connect_material_property(opacity, "", u.MaterialProperty.MP_OPACITY)
    save(shadow)

cabin = assets.load_asset("/Game/CarConfigurator/VRCabin/M_CabinOpaque")
cabin_shader = find_shader(cabin, "Windshield daylight and cabin reflections")
code = cabin_shader.get_editor_property("code")
before = "float3(0.57, 0.62, 0.71)"
after = "float3(0.52, 0.62, 0.85)"
assert before in code or after in code
cabin_shader.set_editor_property("code", code.replace(before, after))
save(cabin)
