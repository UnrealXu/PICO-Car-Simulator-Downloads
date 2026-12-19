"""Tune the mobile car reflections and avoid snow shading in clear and rainy weather."""

import unreal as u

assets = u.EditorAssetLibrary
ed = u.MaterialEditingLibrary
surface = "/Game/CarConfigurator/Configurator/Art/SaltFlats/Surface/"
paint_path = "/Game/References/AutomotiveMats/Masters/M_CarPaint_Master"
cabin_path = "/Game/CarConfigurator/VRCabin/M_CabinOpaque"
collection = assets.load_asset("/Game/UltraDynamicSky/Materials/Weather/UltraDynamicWeather_Parameters")


def shader(material, description):
    return next(node for node in u.ObjectIterator(u.MaterialExpressionCustom)
                if node.get_outer() == material and node.get_editor_property("description") == description)


def wire(source, output, target, pin):
    assert ed.connect_material_expressions(source, output, target, pin), pin


def save(material):
    ed.recompile_material(material)
    assert assets.save_loaded_asset(material, False), material.get_path_name()
    print("PICO_REFLECTION_SAVED", material.get_path_name())


def create(material, cls, x, y, name=None):
    existing = u.find_object(material, name) if name else None
    return existing or ed.create_material_expression(material, cls, x, y)


def inputs(expression, names):
    pins = []
    for name in names:
        pin = u.CustomInput()
        pin.set_editor_property("input_name", name)
        pins.append(pin)
    expression.set_editor_property("inputs", pins)


def fast_no_snow(material):
    snow = shader(material, "Snow settles on upward-facing surfaces")
    code = snow.get_editor_property("code")
    if "Snow <= 0.001" not in code:
        snow.set_editor_property("code", "[branch] if (Snow <= 0.001) { return 0.0; }\n" + code)


for name in ("M_IH_Floor", "M_IH_FloorCracks"):
    floor = assets.load_asset(surface + name)
    fast_no_snow(floor)
    save(floor)

paint = assets.load_asset(paint_path)
fast_no_snow(paint)
roughness = shader(paint, "Mobile weather roughness")
roughness.set_editor_property("code", """
    half dry = max(Original, 0.22);
    half wet = max(dry, 0.30);
    return lerp(lerp(dry, wet, saturate(Wet)), 0.81, Cover);
""")

finish_name = "Mobile automotive clearcoat reflection"
finish = next((node for node in u.ObjectIterator(u.MaterialExpressionCustom)
               if node.get_outer() == paint and node.get_editor_property("description") == finish_name), None)
if not finish:
    finish = create(paint, u.MaterialExpressionCustom, 2470, 2080)
    finish.set_editor_property("description", finish_name)
    finish.set_editor_property("output_type", u.CustomMaterialOutputType.CMOT_FLOAT3)
    sources = {
        "Base": (shader(paint, "Mobile wet, snow and dust color"), ""),
        "Roughness": (roughness, ""),
        "Cover": (shader(paint, "Snow settles on upward-facing surfaces"), ""),
        "Normal": (create(paint, u.MaterialExpressionVertexNormalWS, 2040, 2270), ""),
        "Eye": (create(paint, u.MaterialExpressionCameraVectorWS, 2040, 2360), ""),
    }
    clouds = create(paint, u.MaterialExpressionCollectionParameter, 2040, 2460)
    clouds.set_editor_property("collection", collection)
    # The UDW scalar already drives the mobile rain response.
    clouds.set_editor_property("parameter_name", "Raining")
    sources["Rain"] = (clouds, "")
    inputs(finish, sources)
    for pin, (source, output) in sources.items():
        wire(source, output, finish, pin)
    # This attributes node is the ES3.1 input of the existing feature-level switch.
    mobile = u.find_object(paint, "MaterialExpressionMakeMaterialAttributes_1")
    assert mobile
    wire(finish, "", mobile, "EmissiveColor")
    final = ed.get_material_property_input_node(paint, u.MaterialProperty.MP_BASE_COLOR)
    assert ed.connect_material_property(final, "EmissiveColor", u.MaterialProperty.MP_EMISSIVE_COLOR)

finish.set_editor_property("code", """
    // A broad, smooth horizon reflection follows the clearcoat; the original flake normal
    // and tire, glass and trim materials still supply their authored direct-light response.
    half nDotV = saturate(dot(Normal, Eye));
    half grazing = 1.0 - nDotV;
    half reflectZ = 2.0 * nDotV * Normal.z - Eye.z;
    half sky = saturate(reflectZ * 2.0 + 0.22);
    half horizon = saturate(1.0 - abs(reflectZ - 0.12) * (3.5 - Roughness * 2.0));
    half coat = (0.24 + 0.76 * grazing * grazing) * (1.0 - Roughness * 0.55);
    half luminance = dot(Base, half3(0.22, 0.69, 0.09));
    half3 skyTint = lerp(half3(0.082, 0.116, 0.172), half3(0.072, 0.085, 0.106), saturate(Rain));
    half3 reflected = skyTint * (0.38 + sky * 0.62) + horizon * half3(0.054, 0.063, 0.074);
    return reflected * coat * (1.0 - 0.48 * saturate(luminance)) * (1.0 - Cover);
""")
save(paint)

cabin = assets.load_asset(cabin_path)
interior = shader(cabin, "Windshield daylight and cabin reflections")
interior.set_editor_property("code", """
    // Keep the aperture fixed in vehicle space. Both eyes use the same sunlight and shadow.
    float3 local = SurfacePosition - CabinOrigin.xyz;
    half2 nose = CabinForward.xy;
    half side = dot(local.xy, half2(nose.y, -nose.x));
    half forward = dot(local.xy, nose);
    half daytime = saturate(Daylight);
    half nDotV = saturate(dot(Eye, Normal));
    half reflectionHeight = 2.0 * nDotV * Normal.z - Eye.z;
    half skyWeight = saturate(reflectionHeight * 1.55 + 0.19);
    half grazing = 1.0 - nDotV;
    half gloss = 1.0 - saturate(Roughness);
    half3 sky = half3(0.071, 0.100, 0.154) * (0.46 + 0.54 * daytime);

    TintedBase = Base;
    [branch] if (Mirror > 0.5)
    {
        // Environment-only mirror highlight. No second scene render is required.
        half3 lower = half3(0.042, 0.049, 0.057);
        half3 upper = half3(0.131, 0.174, 0.234);
        half skyline = saturate(1.0 - abs(reflectionHeight - 0.03) * 7.0);
        return OldEmissive + lerp(lower, upper, skyWeight) * (0.66 + 0.34 * daytime)
            + skyline * sky * 0.17;
    }
    [branch] if (Screen > 0.5)
    {
        TintedBase = half3(0.003, 0.004, 0.009);
        return OldEmissive + sky * (0.028 + 0.13 * skyWeight * grazing);
    }

    half top = saturate((local.z - 43.0) * 0.061);
    half aperture = saturate((side + 63.0 + 0.34 * (forward + 76.0)) * 0.093);
    half facing = saturate((Normal.z - 0.06) * 1.72);
    half sun = daytime * top * aperture * saturate((forward + 139.0) * 0.0227) * facing;
    half3 shadowTint = half3(0.77, 0.82, 0.90) + daytime * half3(0.11, 0.10, 0.06);
    TintedBase = Base * lerp(shadowTint, half3(1.10, 1.04, 0.97), sun);

    // Albedo-colored bounce keeps leather grain and wood tones in the shaded materials.
    half bounce = 0.22 + 0.12 * saturate((local.z + 24.0) * 0.0087) + 0.31 * sun;
    half luminance = dot(Base, half3(0.23, 0.63, 0.14));
    half3 diffuse = Base * (bounce * half3(1.0, 0.95, 0.91) + half3(0.046, 0.053, 0.065));
    diffuse += sun * (0.030 + 0.12 * saturate(luminance * 8.0)) * half3(1.0, 0.83, 0.68);
    half edge = (0.20 + 0.80 * grazing * grazing) * gloss * gloss;
    return OldEmissive + diffuse + sky * skyWeight * edge * (0.43 + 0.51 * sun);
""")
save(cabin)
