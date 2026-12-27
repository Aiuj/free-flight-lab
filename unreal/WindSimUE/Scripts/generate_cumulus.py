"""Build the volumetric cumulus material in the cooked equipment directory.

The game draws the clouds of the day into a map: height of the cloud top above its base, altitude of
the base, growth and slope (UWindSimCloudscapeComponent). This material turns the map into volumes
and carves billows into them with a noise volume that the game also makes.
"""

import unreal

FOLDER = "/Game/Generated/Equipment"
NAME = "M_CumulusVolume"
PATH = f"{FOLDER}/{NAME}"
MAP_SPAN_M = 64000.0  # UWindSimCloudscapeComponent::MapSpanM

# Cheap test of every sample: is there a cloud, and where in it are we? x = 0 skips the rest.
COVER = f"""
float2 uv = P.xy * 0.01 / {MAP_SPAN_M} + 0.5;
if (any(uv < 0.0) || any(uv > 1.0)) return 0.0;
float4 m = CloudMap.SampleLevel(CloudMapSampler, uv, 0);
float h = P.z * 0.01 - m.g;
if (m.r < 6.0 || h < 0.0 || h > m.r) return 0.0;
return float4(max(m.a, 0.05), h, m.r, m.b);
"""

# Extinction per metre. Everything in it is in metres.
DENSITY = """
float slope = Cover.x, h = Cover.y, top = Cover.z, grown = Cover.w;
float3 q = P * 0.01 - DriftM.xyz;
float3 wide = Billows.SampleLevel(BillowsSampler, q / 1300.0, 0).rgb;
float3 fine = Billows.SampleLevel(BillowsSampler, (q + wide * 25.0) / 370.0, 0).rgb;
// Valleys between the heads cut into the smooth lobes. Small clouds get smaller heads.
float size = saturate(top / 260.0);
float cut = size * ((1.0 - wide.r) * 95.0 + (1.0 - wide.g) * 75.0) + (1.0 - fine.r) * 36.0;
cut += (1.0 - fine.g) * 18.0 + (1.0 - fine.b) * 6.0;
// A cloud that dissolves is eaten away.
cut *= lerp(1.5, 1.0, saturate(grown * 1.4));
float side = (top - h) * slope - cut;
// The base is flat, with a little ragged mist.
float base = h - 14.0 * (1.0 - fine.r) - 6.0 * (1.0 - fine.g);
float d = saturate(side / 28.0) * saturate(base / 45.0);
return 0.075 * d * lerp(0.6, 1.0, saturate(h / 160.0));
"""

assets = unreal.EditorAssetLibrary
graph = unreal.MaterialEditingLibrary
# A second advanced output node would stay in a reused asset and break it. Nothing refers to it.
if assets.does_asset_exist(PATH) and not assets.delete_asset(PATH):
    raise RuntimeError(f"Unable to replace {PATH}")
mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
    NAME, FOLDER, unreal.Material, unreal.MaterialFactoryNew()
)
mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_VOLUME)
mat.set_editor_property("used_with_volumetric_cloud", True)


def node(kind, x, y, **settings):
    expr = graph.create_material_expression(mat, kind, x, y)
    for key, value in settings.items():
        expr.set_editor_property(key, value)
    return expr


def connect(src, dest, pin, output=""):
    if not graph.connect_material_expressions(src, output, dest, pin):
        raise RuntimeError(f"Unable to connect {pin}")


def custom(name, code, output_type, inputs, x, y):
    pins = []
    for pin in inputs:
        entry = unreal.CustomInput()
        entry.set_editor_property("input_name", pin)
        pins.append(entry)
    expr = node(
        unreal.MaterialExpressionCustom,
        x,
        y,
        description=name,
        code=code,
        output_type=output_type,
        inputs=pins,
    )
    for pin, (src, output) in inputs.items():
        connect(src, expr, pin, output)
    return expr


position = node(unreal.MaterialExpressionWorldPosition, -900, -200)
cloud_map = node(
    unreal.MaterialExpressionTextureObjectParameter,
    -900,
    -50,
    parameter_name="CloudMap",
    texture=assets.load_asset("/Engine/EngineResources/Black"),
    sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
)
billows = node(
    unreal.MaterialExpressionTextureObjectParameter,
    -900,
    300,
    parameter_name="Billows",
    texture=assets.load_asset("/Engine/EngineSky/VolumetricClouds/T_VolumeNoiseErosion32"),
    sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS,
)
drift = node(
    unreal.MaterialExpressionVectorParameter,
    -900,
    150,
    parameter_name="DriftM",
    default_value=unreal.LinearColor(0.0, 0.0, 0.0, 0.0),
)
output = node(
    unreal.MaterialExpressionVolumetricAdvancedMaterialOutput,
    300,
    -200,
    const_phase_g=0.75,
    const_phase_g2=-0.15,
    const_phase_blend=0.45,
    multi_scattering_approximation_octave_count=1,
    const_multi_scattering_contribution=0.7,
    const_multi_scattering_occlusion=0.2,
    const_multi_scattering_eccentricity=0.4,
    ground_contribution=True,
    gray_scale_material=True,
    ray_march_volume_shadow=True,
)
cover = custom(
    "CloudCover",
    COVER,
    unreal.CustomMaterialOutputType.CMOT_FLOAT4,
    {"P": (position, ""), "CloudMap": (cloud_map, "")},
    -500,
    -200,
)
connect(cover, output, "ConservativeDensity")
known = node(unreal.MaterialExpressionVolumetricAdvancedMaterialInput, -500, 0)
density = custom(
    "CloudDensity",
    DENSITY,
    unreal.CustomMaterialOutputType.CMOT_FLOAT1,
    {
        "P": (position, ""),
        "Cover": (known, "ConservativeDensity as Float4"),
        "DriftM": (drift, ""),
        "Billows": (billows, ""),
    },
    -200,
    100,
)
albedo = node(unreal.MaterialExpressionConstant, 0, -50, r=0.99)
for src, target in [
    (albedo, unreal.MaterialProperty.MP_BASE_COLOR),
    (density, unreal.MaterialProperty.MP_SUBSURFACE_COLOR),
]:
    if not graph.connect_material_property(src, "", target):
        raise RuntimeError(f"Unable to connect {target}")
graph.recompile_material(mat)
if not assets.save_asset(PATH, only_if_is_dirty=False):
    raise RuntimeError("Save failed")
unreal.log("Successfully generated the cloud material")
