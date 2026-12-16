"""Run via UE's PythonScript commandlet, only when regenerating Content/M_Chroma."""
import unreal as ue

tools = ue.AssetToolsHelpers.get_asset_tools()
mat = tools.create_asset("M_Chroma", "/Game", ue.Material, ue.MaterialFactoryNew())
mat.set_editor_property("shading_model", ue.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property("two_sided", True)
edit = ue.MaterialEditingLibrary
color = edit.create_material_expression(mat, ue.MaterialExpressionVectorParameter, -300, 0)
color.set_editor_property("parameter_name", "Chroma")
color.set_editor_property("default_value", ue.LinearColor(0, 1, 0, 1))
edit.connect_material_property(color, "", ue.MaterialProperty.MP_EMISSIVE_COLOR)
edit.recompile_material(mat)
assert ue.EditorAssetLibrary.save_loaded_asset(mat)
