# Creates the two tiny materials used by the particle effects (no textures).
# Run with:  UnrealEditor-Cmd.exe <project> -run=pythonscript -script="<this file>"
import unreal

MEL = unreal.MaterialEditingLibrary
ASSETS = unreal.AssetToolsHelpers.get_asset_tools()
FOLDER = "/Game/FX"


def new_material(name):
    path = f"{FOLDER}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    return ASSETS.create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())


def expr(mat, cls, x, y):
    return MEL.create_material_expression(mat, cls, x, y)


def soft_edge(mat, power, x=-900, y=200):
    """saturate(dot(normal, camera)) ^ power : a sphere that fades out toward its silhouette."""
    n = expr(mat, unreal.MaterialExpressionVertexNormalWS, x, y)
    c = expr(mat, unreal.MaterialExpressionCameraVectorWS, x, y + 120)
    d = expr(mat, unreal.MaterialExpressionDotProduct, x + 200, y + 40)
    MEL.connect_material_expressions(n, "", d, "A")
    MEL.connect_material_expressions(c, "", d, "B")
    s = expr(mat, unreal.MaterialExpressionSaturate, x + 350, y + 40)
    MEL.connect_material_expressions(d, "", s, "")
    p = expr(mat, unreal.MaterialExpressionPower, x + 500, y + 40)
    p.set_editor_property("const_exponent", power)
    MEL.connect_material_expressions(s, "", p, "Base")
    return p


def instance_data(mat, x=-900, y=-200):
    rgb = expr(mat, unreal.MaterialExpressionPerInstanceCustomData3Vector, x, y)
    rgb.set_editor_property("data_index", 0)
    a = expr(mat, unreal.MaterialExpressionPerInstanceCustomData, x, y + 150)
    a.set_editor_property("data_index", 3)
    return rgb, a


def setup_common(mat, blend):
    mat.set_editor_property("blend_mode", blend)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    mat.set_editor_property("two_sided", False)


# Glow: additive fire / sparks / flashes. Emissive = rgb * intensity * soft edge.
glow = new_material("M_FX_Glow")
setup_common(glow, unreal.BlendMode.BLEND_ADDITIVE)
rgb, a = instance_data(glow)
edge = soft_edge(glow, 2.2)
m1 = expr(glow, unreal.MaterialExpressionMultiply, -200, -100)
MEL.connect_material_expressions(rgb, "", m1, "A")
MEL.connect_material_expressions(a, "", m1, "B")
m2 = expr(glow, unreal.MaterialExpressionMultiply, -50, 0)
MEL.connect_material_expressions(m1, "", m2, "A")
MEL.connect_material_expressions(edge, "", m2, "B")
MEL.connect_material_property(m2, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
MEL.recompile_material(glow)
unreal.EditorAssetLibrary.save_asset(glow.get_path_name())

# Smoke: translucent soft puffs. Color = rgb, opacity = alpha * soft edge, faded where it meets geometry.
smoke = new_material("M_FX_Smoke")
setup_common(smoke, unreal.BlendMode.BLEND_TRANSLUCENT)
rgb, a = instance_data(smoke)
edge = soft_edge(smoke, 1.6)
op = expr(smoke, unreal.MaterialExpressionMultiply, -200, 200)
MEL.connect_material_expressions(a, "", op, "A")
MEL.connect_material_expressions(edge, "", op, "B")
fade = expr(smoke, unreal.MaterialExpressionDepthFade, -50, 200)
fade.set_editor_property("fade_distance_default", 40.0)
MEL.connect_material_expressions(op, "", fade, "Opacity")
MEL.connect_material_property(rgb, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
MEL.connect_material_property(fade, "", unreal.MaterialProperty.MP_OPACITY)
MEL.recompile_material(smoke)
unreal.EditorAssetLibrary.save_asset(smoke.get_path_name())

unreal.log("FX materials created")
