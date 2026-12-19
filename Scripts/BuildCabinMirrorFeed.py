"""Build the material shared by the Audi's three rear-facing scene captures."""
import unreal


folder = "/Game/CarConfigurator/VRCabin"
name = "M_CabinMirrorFeed"
path = f"{folder}/{name}"
assets = unreal.EditorAssetLibrary
editor = unreal.MaterialEditingLibrary
if assets.does_asset_exist(path):
    material = assets.load_asset(path)
else:
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    material = tools.create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())

editor.delete_all_material_expressions(material)
material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)


def expression(kind, x, y, **properties):
    result = editor.create_material_expression(material, kind, x, y)
    for key, value in properties.items():
        result.set_editor_property(key, value)
    return result


position = expression(unreal.MaterialExpressionPreSkinnedPosition, -800, 0)
local = expression(unreal.MaterialExpressionVertexInterpolator, -600, 0)
assert editor.connect_material_expressions(position, "", local, "")

rect = expression(unreal.MaterialExpressionVectorParameter, -600, 160,
                  parameter_name="Mirror Rect", default_value=unreal.LinearColor(0, 0, 1, 1))
# The default vector output exposes RGB. The alpha channel stores the vertical scale.
rgba = expression(unreal.MaterialExpressionAppendVector, -440, 160)
assert editor.connect_material_expressions(rect, "RGB", rgba, "A")
assert editor.connect_material_expressions(rect, "A", rgba, "B")
feed = expression(unreal.MaterialExpressionTextureObjectParameter, -600, 280,
                  parameter_name="Rearview Capture", texture=assets.load_asset("/Engine/EngineResources/DefaultTexture"))

sources = {"LocalPos": local, "Rect": rgba, "Feed": feed}
inputs = []
for label in sources:
    pin = unreal.CustomInput()
    pin.set_editor_property("input_name", label)
    inputs.append(pin)

# Positive mesh Y points to vehicle left, so this mapping reverses the camera image.
shader = expression(
    unreal.MaterialExpressionCustom, -300, 0, inputs=inputs,
    output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3,
    code="float2 uv = saturate(float2(0.5,0.5) + (LocalPos.yz - Rect.xy) * Rect.zw); "
         "return Texture2DSample(Feed,FeedSampler,uv).rgb * float3(0.78,0.81,0.84);",
)
for label, source in sources.items():
    assert editor.connect_material_expressions(source, "", shader, label)
assert editor.connect_material_property(shader, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
editor.recompile_material(material)
assert assets.save_loaded_asset(material, False)
print("CABIN_MIRROR_READY")
