"""Regenerate Content/M_Chroma with UE's PythonScript commandlet."""
import unreal as ue

tools = ue.AssetToolsHelpers.get_asset_tools()
mat = ue.load_asset("/Game/M_Chroma") or tools.create_asset(
    "M_Chroma", "/Game", ue.Material, ue.MaterialFactoryNew()
)
mat.set_editor_property("shading_model", ue.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property("two_sided", True)
edit = ue.MaterialEditingLibrary
edit.delete_all_material_expressions(mat)

def node(cls, x, y, **props):
    expr = edit.create_material_expression(mat, cls, x, y)
    for key, value in props.items():
        expr.set_editor_property(key, value)
    return expr

color = node(ue.MaterialExpressionVectorParameter, -500, 0,
             parameter_name="Chroma", default_value=ue.LinearColor(0, 1, 0, 1))
rect = node(ue.MaterialExpressionVectorParameter, -500, 140,
            parameter_name="ImageRect", default_value=ue.LinearColor(1, 1, 0, 0))
rect4 = node(ue.MaterialExpressionAppendVector, -300, 140)
assert edit.connect_material_expressions(rect, "", rect4, "A")
assert edit.connect_material_expressions(rect, "A", rect4, "B")
photo = node(ue.MaterialExpressionTextureObjectParameter, -500, 300, parameter_name="Photo",
             texture=ue.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
use = node(ue.MaterialExpressionScalarParameter, -500, 460,
           parameter_name="UseImage", default_value=0.0)
uv = node(ue.MaterialExpressionScreenPosition, -500, 580)
names = ("BaseColor", "Rect", "Photo", "UseImage", "ScreenUV")
inputs = []
for name in names:
    entry = ue.CustomInput()
    entry.set_editor_property("input_name", name)
    inputs.append(entry)
blend = node(ue.MaterialExpressionCustom, -150, 0,
             description="Compose static background in output space",
             output_type=ue.CustomMaterialOutputType.CMOT_FLOAT3,
             inputs=inputs,
             code="""
float2 uv = (ScreenUV - 0.5 - Rect.zw) / max(Rect.xy, 0.0001) + 0.5;
float inside = all(uv >= 0.0) && all(uv <= 1.0);
float4 pixel = Texture2DSample(Photo, PhotoSampler, saturate(uv));
return lerp(BaseColor.rgb, pixel.rgb, UseImage * inside * pixel.a);
""")
for source, output, name in zip((color, rect4, photo, use, uv), ("", "", "", "", "ViewportUV"), names):
    assert edit.connect_material_expressions(source, output, blend, name), name
assert edit.connect_material_property(blend, "", ue.MaterialProperty.MP_EMISSIVE_COLOR)
edit.recompile_material(mat)
assert ue.EditorAssetLibrary.save_loaded_asset(mat)
