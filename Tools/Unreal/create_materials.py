"""
Generates the project's material assets under /Game/Generated/Materials (Unreal editor Python).

Run headless:  Tools/Unreal/run_python.ps1 Tools/Unreal/create_materials.py
Assets are fully regenerated on every run (generated content, never hand-edited).

All materials are UNLIT: lighting is computed in the material from a per-body SunDirection
parameter, because rendering uses camera-relative, distance-compressed positions in which a
single scene light cannot light every body from the true direction of the Sun (ADR-016).
"""
import unreal

SCRIPT_VERSION = "1.5.0"  # 1.5.0 (M13): terrain relief (slope maps) in M_RueBody; 1.4.0 (M12): mapped surface imagery in M_RueBody; 1.3.1 (M8): BoostSlope parameter (bright stars grow more); 1.1.0 (M4): shells, ring shadow; 1.2.0 (M7): galaxy point sprites; 1.2.1: sprite cap, invisible-sprite collapse; 1.2.2: one VS node, dust; 1.3.0 (M8): eclipse shadows
FOLDER = "/Game/Generated/Materials"
AT = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary
EAL = unreal.EditorAssetLibrary


def recreate(name):
    path = f"{FOLDER}/{name}"
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    material = AT.create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    if material is None:
        raise RuntimeError(f"could not create {path}")
    return material, path


class Graph:
    def __init__(self, material):
        self.m = material
        self.x = -1400

    def node(self, cls, y=0, **props):
        expression = MEL.create_material_expression(self.m, cls, self.x, y)
        self.x += 40
        for key, value in props.items():
            expression.set_editor_property(key, value)
        return expression

    def scalar(self, name, default, y=0):
        return self.node(unreal.MaterialExpressionScalarParameter, y, parameter_name=name, default_value=default)

    def vector(self, name, rgb, y=0):
        return self.node(unreal.MaterialExpressionVectorParameter, y, parameter_name=name,
                         default_value=unreal.LinearColor(rgb[0], rgb[1], rgb[2], 1.0))

    def const(self, value):
        return self.node(unreal.MaterialExpressionConstant, r=value)

    def link(self, src, dst, dst_input="", src_output=""):
        if not MEL.connect_material_expressions(src, src_output, dst, dst_input):
            raise RuntimeError(f"failed to connect {src.get_name()} -> {dst.get_name()}.{dst_input}")

    def op(self, cls, a, b, a_name="A", b_name="B"):
        expression = self.node(cls)
        self.link(a, expression, a_name)
        self.link(b, expression, b_name)
        return expression

    def mul(self, a, b):
        return self.op(unreal.MaterialExpressionMultiply, a, b)

    def add(self, a, b):
        return self.op(unreal.MaterialExpressionAdd, a, b)

    def sub(self, a, b):
        return self.op(unreal.MaterialExpressionSubtract, a, b)

    def dot(self, a, b):
        return self.op(unreal.MaterialExpressionDotProduct, a, b)

    def unary(self, cls, a, input_name=""):
        expression = self.node(cls)
        self.link(a, expression, input_name)
        return expression

    def saturate(self, a):
        return self.unary(unreal.MaterialExpressionSaturate, a)

    def lerp(self, a, b, alpha):
        expression = self.node(unreal.MaterialExpressionLinearInterpolate)
        self.link(a, expression, "A")
        self.link(b, expression, "B")
        self.link(alpha, expression, "Alpha")
        return expression

    def step(self, edge, value):
        # UE Step returns 1 when X >= Y.
        expression = self.node(unreal.MaterialExpressionStep)
        self.link(edge, expression, "Y")
        self.link(value, expression, "X")
        return expression

    def mask(self, a, r=False, g=False, b=False, alpha=False):
        expression = self.node(unreal.MaterialExpressionComponentMask, r=r, g=g, b=b, a=alpha)
        self.link(a, expression, "")
        return expression

    def output(self, expression, prop):
        if not MEL.connect_material_property(expression, "", prop):
            raise RuntimeError(f"failed to connect output {prop}")


def finish(material, path, notes):
    MEL.layout_material_expressions(material)
    MEL.recompile_material(material)
    EAL.save_asset(path, only_if_is_dirty=False)
    unreal.log(f"RUE generated {path} ({notes})")


def radial_distance(g):
    """2 * distance(UV, 0.5): 0 at the quad centre, 1 at the middle of each edge."""
    uv = g.node(unreal.MaterialExpressionTextureCoordinate)
    centre = g.node(unreal.MaterialExpressionConstant2Vector, r=0.5, g=0.5)
    return g.mul(g.op(unreal.MaterialExpressionDistance, uv, centre), g.const(2.0))


# M8 eclipse shadows: the fraction of the Sun's disc visible from a surface point when one occluder
# sphere (a moon, or the planet for its moon) is near the Sun line. The geometry is the true one, set
# per frame by ARueSystemView in receiver radii (render positions are distance-compressed, ADR-016):
# OccDir = unit direction receiver -> occluder (Unreal axes); OccParams = (distance / R, occluder
# radius / R, Sun angular radius in rad); distance 0 disables the shadow. Uniform solar disc (no limb darkening); the overlap
# of two discs uses small-angle plane geometry. N is the outward unit normal of the point.
ECLIPSE_VISIBLE_SUN = """
if (OccParams.x <= 0.0) return 1.0;
float3 O = OccDir * OccParams.x - N;
float Dist = length(O);
float3 Od = O / max(Dist, 1e-6);
float CosT = dot(Od, SunDir);
if (CosT <= 0.0) return 1.0;
float Theta = atan2(length(cross(Od, SunDir)), CosT);
float A = asin(saturate(OccParams.y / max(Dist, 1e-6)));
float S = max(OccParams.z, 1e-7);
if (Theta >= A + S) return 1.0;
float Covered;
if (Theta <= abs(A - S))
{
    Covered = A >= S ? 1.0 : (A * A) / (S * S);
}
else
{
    float A2 = A * A, S2 = S * S, T2 = Theta * Theta;
    float PartS = S2 * acos(clamp((T2 + S2 - A2) / (2.0 * Theta * S), -1.0, 1.0));
    float PartA = A2 * acos(clamp((T2 + A2 - S2) / (2.0 * Theta * A), -1.0, 1.0));
    float Kite = 0.5 * sqrt(max(0.0, (-Theta + S + A) * (Theta + S - A) * (Theta - S + A) * (Theta + S + A)));
    Covered = (PartS + PartA - Kite) / (3.14159265 * S2);
}
return saturate(1.0 - Covered);
"""


def visible_sun(g, normal, sun):
    """Custom node: visible fraction of the Sun's disc (1 = no eclipse) for the per-body occluder parameters."""
    return custom(g, ECLIPSE_VISIBLE_SUN, unreal.CustomMaterialOutputType.CMOT_FLOAT1,
                  {"N": normal, "SunDir": sun, "OccDir": g.vector("OccluderDirection", (1.0, 0.0, 0.0)),
                   "OccParams": g.vector("OccluderParams", (0.0, 0.0, 0.0))},
                  "RUE eclipse: visible fraction of the solar disc")


# M12 surface imagery: an equirectangular map sampled by body-fixed longitude and latitude. The mesh's
# local frame is the body-fixed frame with Y mirrored (Unreal is left-handed: Rue::ScaledSpace), so
# B = (x, -y, z) and the east longitude is atan2(B.y, B.x). U runs from the map's left-edge longitude
# (MapLongitudeLeftRad) eastwards (MapEastToRight = 1) or westwards (-1). The derivatives come from
# whichever of two wrapped U coordinates is continuous at the pixel (Tarini 2012), so the 180-degree
# seam samples the right mip level instead of drawing a line.
SURFACE_MAP = """
float3 B = float3(LocalDir.x, -LocalDir.y, LocalDir.z);
float Lon = atan2(B.y, B.x);
float Lat = asin(clamp(B.z, -1.0, 1.0));
float U = (Lon - LonLeft) * EastToRight / 6.28318531;
float2 UV = float2(frac(U), 0.5 - Lat / 3.14159265);
float U2 = frac(U + 0.5) - 0.5;
float2 DX = ddx(UV);
float2 DY = ddy(UV);
float DX2 = ddx(U2);
float DY2 = ddy(U2);
if (abs(DX2) + abs(DY2) < abs(DX.x) + abs(DY.x))
{
    DX.x = DX2;
    DY.x = DY2;
}
return Texture2DSampleGrad(Tex, TexSampler, UV, DX, DY).rgb;
"""


# M13 terrain relief: a slope map (Tools/Data/build_relief.py) sampled like the surface map (equirectangular,
# -180 deg east at the left edge, east to the right). R and G hold the east and north slopes dh/ds,
# signed-square encoded: slope = sign(c) c^2 MaxSlope with c = 2 v - 1. The perturbed normal is built in
# the body-fixed frame B (Y mirrored back to Unreal's local axes at the end): N = normalize(Up - E sE - N sN),
# with E the local east and N the local north unit vectors. Returned in mesh-local axes.
RELIEF_NORMAL = """
float3 B = float3(LocalDir.x, -LocalDir.y, LocalDir.z);
float Lon = atan2(B.y, B.x);
float Lat = asin(clamp(B.z, -1.0, 1.0));
float U = (Lon + 3.14159265) / 6.28318531;
float2 UV = float2(frac(U), 0.5 - Lat / 3.14159265);
float U2 = frac(U + 0.5) - 0.5;
float2 DX = ddx(UV);
float2 DY = ddy(UV);
float DX2 = ddx(U2);
float DY2 = ddy(U2);
if (abs(DX2) + abs(DY2) < abs(DX.x) + abs(DY.x))
{
    DX.x = DX2;
    DY.x = DY2;
}
float2 C = Texture2DSampleGrad(Tex, TexSampler, UV, DX, DY).rg * 2.0 - 1.0;
float2 S = sign(C) * C * C * MaxSlope;
float H = max(length(B.xy), 1e-5);
float3 East = float3(-B.y, B.x, 0.0) / H;
float3 North = float3(-B.z * B.x / H, -B.z * B.y / H, H);
float3 N = normalize(B - East * S.x - North * S.y);
return float3(N.x, -N.y, N.z);
"""


def build_body():
    material, path = recreate("M_RueBody")
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    g = Graph(material)
    normal = g.node(unreal.MaterialExpressionVertexNormalWS)
    sun = g.vector("SunDirection", (1.0, 0.0, 0.0))
    n_dot_l = g.dot(normal, sun)

    # Object-space direction on the unit sphere; local +Z is the body's north pole.
    local_dir = g.unary(unreal.MaterialExpressionNormalize, g.node(unreal.MaterialExpressionLocalPosition))

    # M13 relief (ReliefStrength 1 where a body has a slope map): Lambert on the perturbed normal, faded out
    # across the geometric terminator (|N.L| < 0.02) so that sunlit slopes do not light the night side.
    # ReliefStrength 0 gives exactly the M12 lighting. The local-to-world transform uses the mesh matrix; the
    # globes' triaxial scale (at most 0.6 %, Mars) bends the result by under 0.3 deg.
    relief_tex = g.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="ReliefMap",
                        texture=unreal.load_asset("/Engine/EngineMaterials/DefaultNormal.DefaultNormal"))
    relief_tex.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    relief_local = custom(g, RELIEF_NORMAL, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                          {"LocalDir": local_dir, "Tex": relief_tex, "MaxSlope": g.scalar("ReliefMaxSlope", 1.7320508)},
                          "RUE relief: perturbed normal from the slope map (body-fixed east/north slopes)")
    to_world = g.node(unreal.MaterialExpressionTransform,
                      transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL,
                      transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    g.link(relief_local, to_world)
    relief_normal = g.unary(unreal.MaterialExpressionNormalize, to_world)
    relief_strength = g.scalar("ReliefStrength", 0.0)
    relief_lambert = g.mul(g.saturate(g.dot(relief_normal, sun)), g.saturate(g.mul(g.add(n_dot_l, g.const(0.02)), g.const(25.0))))
    lambert = g.lerp(g.saturate(n_dot_l), relief_lambert, relief_strength)
    latitude = g.mask(local_dir, b=True)
    bands = g.unary(unreal.MaterialExpressionSine, g.mul(latitude, g.scalar("BandFrequency", 14.0)))
    band_term = g.mul(g.add(g.mul(bands, g.const(0.5)), g.const(0.5)), g.scalar("BandStrength", 0.0))

    noise = g.node(unreal.MaterialExpressionNoise, levels=4, output_min=-1.0, output_max=1.0, scale=1.0)
    g.link(g.mul(local_dir, g.scalar("NoiseScale", 3.0)), noise, "World Position")
    threshold = g.scalar("NoiseThreshold", 0.0)
    smooth = g.node(unreal.MaterialExpressionSmoothStep)
    g.link(g.sub(threshold, g.const(0.06)), smooth, "Min")
    g.link(g.add(threshold, g.const(0.06)), smooth, "Max")
    g.link(noise, smooth, "Value")
    noise_term = g.mul(smooth, g.scalar("NoiseStrength", 0.0))

    procedural = g.lerp(g.vector("BaseColor", (0.5, 0.5, 0.5)), g.vector("SecondaryColor", (0.3, 0.3, 0.3)),
                        g.saturate(g.add(band_term, noise_term)))
    # M12: mapped imagery where a body has a surface map (MapStrength 1), the procedural pattern elsewhere.
    texture = g.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="SurfaceMap",
                     texture=unreal.load_asset("/Engine/EngineResources/DefaultTexture.DefaultTexture"))
    mapped = custom(g, SURFACE_MAP, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                    {"LocalDir": local_dir, "Tex": texture, "LonLeft": g.scalar("MapLongitudeLeftRad", -3.14159265),
                     "EastToRight": g.scalar("MapEastToRight", 1.0)},
                    "RUE surface map: equirectangular sample by body-fixed longitude and latitude")
    albedo = g.lerp(procedural, mapped, g.scalar("MapStrength", 0.0))
    # Eclipse (M8): direct light scaled by the visible solar disc; ShadowTint adds the illustrative red
    # light refracted by the occluder's atmosphere into the umbra (a lunar eclipse's "blood moon").
    visible = visible_sun(g, normal, sun)
    hidden = g.unary(unreal.MaterialExpressionOneMinus, visible)
    direct = g.mul(lambert, g.add(visible, g.mul(hidden, g.vector("ShadowTint", (0.0, 0.0, 0.0)))))
    lit = g.mul(albedo, g.add(g.scalar("Ambient", 0.015), direct))

    fresnel = g.node(unreal.MaterialExpressionFresnel, exponent=3.0, base_reflect_fraction=0.0)
    g.link(normal, fresnel, "Normal")
    day_side = g.saturate(g.add(n_dot_l, g.const(0.25)))
    rim = g.mul(g.mul(g.mul(fresnel, g.scalar("AtmosphereStrength", 0.0)), g.vector("AtmosphereColor", (0.43, 0.66, 1.0))), day_side)
    g.output(g.add(lit, rim), unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path, "unlit body, per-body SunDirection, procedural bands/noise or a surface map, relief shading, atmosphere rim, eclipse shadow")


def build_star():
    material, path = recreate("M_RueStar")
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    g = Graph(material)
    mu = g.saturate(g.dot(g.node(unreal.MaterialExpressionVertexNormalWS), g.node(unreal.MaterialExpressionCameraVectorWS)))
    limb = g.sub(g.const(1.0), g.mul(g.scalar("LimbDarkening", 0.6), g.unary(unreal.MaterialExpressionOneMinus, mu)))
    emissive = g.mul(g.mul(g.vector("StarColor", (1.0, 0.95, 0.85)), g.scalar("StarIntensity", 8.0)), limb)
    g.output(emissive, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path, "unlit emissive star with linear limb darkening")


def build_ring():
    material, path = recreate("M_RueRing")
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property("two_sided", True)
    g = Graph(material)
    r = radial_distance(g)  # 1.0 = outer radius
    edges = g.vector("RingEdges", (0.672, 0.859, 0.894))          # C outer, B outer, A inner (fractions of outer radius)
    opacities = g.vector("RingOpacities", (0.25, 0.85, 0.08))     # C, B, Cassini division
    a_opacity = g.scalar("RingOpacityA", 0.55)
    c_op, b_op, cassini_op = g.mask(opacities, r=True), g.mask(opacities, g=True), g.mask(opacities, b=True)
    opacity = g.add(c_op, g.mul(g.sub(b_op, c_op), g.step(g.mask(edges, r=True), r)))
    opacity = g.add(opacity, g.mul(g.sub(cassini_op, b_op), g.step(g.mask(edges, g=True), r)))
    opacity = g.add(opacity, g.mul(g.sub(a_opacity, cassini_op), g.step(g.mask(edges, b=True), r)))
    inside = g.mul(g.step(g.scalar("InnerFraction", 0.546), r), g.step(r, g.const(1.0)))
    ripple = g.add(g.const(0.94), g.mul(g.unary(unreal.MaterialExpressionSine, g.mul(r, g.const(90.0))), g.const(0.06)))
    g.output(g.saturate(g.mul(g.mul(opacity, inside), ripple)), unreal.MaterialProperty.MP_OPACITY)
    # Planet shadow (M4): ring points behind the planet, within one planet radius of the sun line.
    # Camera-relative world position == world position here, because the camera sits at the origin (ADR-016).
    world = g.node(unreal.MaterialExpressionWorldPosition,
                   world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_CAMERA_RELATIVE)
    p = g.sub(world, g.vector("PlanetCenter", (0.0, 0.0, 0.0)))
    along = g.dot(p, g.vector("SunDirection", (1.0, 0.0, 0.0)))
    perp_sq = g.sub(g.dot(p, p), g.mul(along, along))
    radius = g.scalar("PlanetRadius", 1.0)
    behind = g.unary(unreal.MaterialExpressionOneMinus, g.step(g.const(0.0), along))
    inside = g.step(perp_sq, g.mul(radius, radius))
    lit = g.unary(unreal.MaterialExpressionOneMinus, g.mul(g.mul(behind, inside), g.const(0.92)))
    g.output(g.mul(g.mul(g.vector("RingColor", (0.85, 0.78, 0.62)), g.scalar("RingLight", 1.0)), lit), unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path, "translucent ring with C/B/Cassini/A band opacity and analytic planet shadow")


def build_glow():
    material, path = recreate("M_RueGlow")
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    material.set_editor_property("two_sided", True)
    g = Graph(material)
    falloff = g.op(unreal.MaterialExpressionPower, g.saturate(g.unary(unreal.MaterialExpressionOneMinus, radial_distance(g))),
                   g.scalar("GlowFalloff", 3.0), "Base", "Exp")
    g.output(g.mul(g.mul(g.vector("GlowColor", (1.0, 0.85, 0.6)), g.scalar("GlowIntensity", 2.0)), falloff),
             unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path, "additive radial glow quad")


def build_starfield():
    material, path = recreate("M_RueStarfield")
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    g = Graph(material)
    color = g.mask(g.node(unreal.MaterialExpressionVertexColor), r=True, g=True, b=True)
    g.output(g.mul(color, g.scalar("Brightness", 1.0)), unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path, "unlit vertex-colour points")


def build_atmosphere():
    """Additive shell slightly larger than the planet: limb halo on the lit side (M4)."""
    material, path = recreate("M_RueAtmosphere")
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    g = Graph(material)
    normal = g.node(unreal.MaterialExpressionVertexNormalWS)
    facing = g.saturate(g.dot(normal, g.node(unreal.MaterialExpressionCameraVectorWS)))
    rim = g.op(unreal.MaterialExpressionPower, g.unary(unreal.MaterialExpressionOneMinus, facing), g.scalar("RimExponent", 4.0), "Base", "Exp")
    sun = g.vector("SunDirection", (1.0, 0.0, 0.0))
    daylight = g.mul(g.saturate(g.add(g.dot(normal, sun), g.const(0.25))), visible_sun(g, normal, sun))
    emissive = g.mul(g.mul(g.mul(rim, daylight), g.vector("AtmosphereColor", (0.43, 0.66, 1.0))), g.scalar("AtmosphereStrength", 1.0))
    g.output(emissive, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path, "additive atmosphere shell, lit-side limb halo")


def build_clouds():
    """Translucent procedural cloud shell rotating with the body (illustrative, M4)."""
    material, path = recreate("M_RueClouds")
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    g = Graph(material)
    local_dir = g.unary(unreal.MaterialExpressionNormalize, g.node(unreal.MaterialExpressionLocalPosition))
    noise = g.node(unreal.MaterialExpressionNoise, levels=5, output_min=-1.0, output_max=1.0, scale=1.0)
    g.link(g.mul(local_dir, g.scalar("CloudScale", 7.0)), noise, "World Position")
    coverage = g.scalar("CloudCoverage", 0.28)
    smooth = g.node(unreal.MaterialExpressionSmoothStep)
    g.link(g.sub(coverage, g.const(0.15)), smooth, "Min")
    g.link(g.add(coverage, g.const(0.15)), smooth, "Max")
    g.link(noise, smooth, "Value")
    g.output(g.mul(smooth, g.scalar("CloudOpacity", 0.8)), unreal.MaterialProperty.MP_OPACITY)
    normal = g.node(unreal.MaterialExpressionVertexNormalWS)
    sun = g.vector("SunDirection", (1.0, 0.0, 0.0))
    lambert = g.mul(g.saturate(g.dot(normal, sun)), visible_sun(g, normal, sun))
    g.output(g.mul(g.vector("CloudColor", (0.95, 0.96, 0.98)), g.add(g.scalar("Ambient", 0.01), lambert)), unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path, "translucent cloud shell from 3D noise, Lambert lit")


def custom(g, code, output_type, inputs, description, extra_outputs=()):
    """HLSL Custom node; inputs maps input name -> source expression (connected by name).
    extra_outputs: (name, CustomMaterialOutputType) pairs written as out-parameters by the code."""
    expression = g.node(unreal.MaterialExpressionCustom)
    expression.set_editor_property("code", code)
    expression.set_editor_property("output_type", output_type)
    expression.set_editor_property("description", description)
    outputs = []
    for name, kind in extra_outputs:
        out = unreal.CustomOutput()
        out.set_editor_property("output_name", name)
        out.set_editor_property("output_type", kind)
        outputs.append(out)
    if outputs:
        expression.set_editor_property("additional_outputs", outputs)
    pins = []
    for name in inputs:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        pins.append(pin)
    expression.set_editor_property("inputs", pins)
    for name, source in inputs.items():
        g.link(source, expression, name)
    return expression


# Shared by the vertex-shader Custom nodes of M_RueGalaxyPoints. Units: parsecs, Unreal axes.
# Rel = particle position relative to the camera. The particle is placed at the same scaled-space
# distance as Rue::ScaledSpace::CompressDistanceM (linear to 1e8 m, then R (1 + ln(d / R))), so its
# screen position and angular size are true (ADR-016). Brightness: flux = L / d^2 (Lsun / pc^2);
# bright points grow slightly and the per-pixel intensity drops by the area, conserving flux.
GALAXY_COMMON = """
float3 Rel = Anchor + Offset;
float D2 = max(dot(Rel, Rel), 1e-30);
float D = sqrt(D2);
float Flux = exp(LogL * 2.302585093) / D2;
float Boost = 1.0 + BoostSlope * log10(max(1.0, Flux * Exposure / 0.5));
float MinAngle = min(MinPixels * Boost, MaxPixels) * PixelAngle;
float Angle = clamp(max(Radius / D, MinAngle), 1e-9, 1.0);
float AreaRatio = (MinAngle * MinAngle) / (Angle * Angle);
float NearFade = Radius > 0.0 ? saturate(D / (3.0 * Radius) - 1.0) : 1.0;
float LayerFade = FadeNearPc > 0.0 ? saturate(D / FadeNearPc - 1.0) : 1.0;
float Dust = exp(-D * DustPerPc);
Intensity = Exposure * Flux * AreaRatio * NearFade * LayerFade * Dust;
"""

# One vertex-shader node computes both outputs: the offset (return value) and the per-sprite
# intensity (additional output "Intensity"). Invisible sprites (faded, dimmed or far below the display
# floor) collapse to a point: no overdraw. Large sprites are truncated at MaxAngle; their per-pixel
# brightness keeps the true surface brightness. DustPerPc dims the Milky Way's own light seen from
# inside its disc (interstellar extinction, set per frame).
GALAXY_WPO = GALAXY_COMMON + """
float3 Dir = Rel / D;
float DistanceM = D * 3.0856775814913673e16;
float CompressedM = DistanceM <= 1.0e8 ? DistanceM : 1.0e8 * (1.0 + log(DistanceM / 1.0e8));
float DistanceUU = CompressedM * 100.0;
float DrawAngle = Intensity < 1e-4 ? 0.0 : min(Angle, MaxAngle);
float SpriteUU = DistanceUU * tan(DrawAngle);
float3 Up0 = abs(Dir.z) < 0.99 ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0);
float3 Right = normalize(cross(Up0, Dir));
float3 Up = cross(Dir, Right);
float3 Target = Dir * DistanceUU + (Right * Corner.x + Up * Corner.y) * SpriteUU;
return Target - LocalPos;
"""

GALAXY_PIXEL = """
float2 C = UV * 2.0 - 1.0;
float R2 = dot(C, C);
float Shape = exp(-4.0 * R2) * saturate(1.0 - R2);
return Color * (min(Intensity, MaxIntensity) * Shape);
"""


def build_galaxy_points():
    """M7: GPU-placed point sprites for stars, integrated galaxy light and deep-sky particles.

    Drawn as an instanced quad (SM_RueSprite) whose instances all sit at the origin; per-instance
    custom data holds the particle: [0..2] offset from the layer anchor (pc, Unreal axes),
    [3] log10 luminosity (Lsun), [4] physical radius (pc, 0 = point), [5..7] linear colour.
    The Anchor parameter (layer anchor minus camera, pc) is set per component each frame.
    """
    material, path = recreate("M_RueGalaxyPoints")
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    material.set_editor_property("two_sided", True)
    material.set_editor_property("used_with_instanced_static_meshes", True)
    g = Graph(material)
    anchor = g.mask(g.vector("Anchor", (0.0, 0.0, 0.0)), r=True, g=True, b=True)
    offset = g.node(unreal.MaterialExpressionPerInstanceCustomData3Vector, data_index=0)
    log_l = g.node(unreal.MaterialExpressionPerInstanceCustomData, data_index=3)
    radius = g.node(unreal.MaterialExpressionPerInstanceCustomData, data_index=4)
    color = g.node(unreal.MaterialExpressionPerInstanceCustomData3Vector, data_index=5)
    uv = g.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=0)
    corner = g.sub(g.mul(uv, g.const(2.0)), g.const(1.0))
    local = g.node(unreal.MaterialExpressionLocalPosition)
    params = {
        "PixelAngle": g.scalar("PixelAngle", 0.0008),
        "MinPixels": g.scalar("MinPixels", 1.3),
        "MaxPixels": g.scalar("MaxPixels", 5.0),
        "BoostSlope": g.scalar("BoostSlope", 0.35),
        "Exposure": g.scalar("Exposure", 20.0),
        "FadeNearPc": g.scalar("FadeNearPc", 0.0),
        "DustPerPc": g.scalar("DustPerPc", 0.0),
    }
    common = {"Anchor": anchor, "Offset": offset, "LogL": log_l, "Radius": radius}
    wpo = custom(g, GALAXY_WPO, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                 {**common, **params, "Corner": corner, "LocalPos": local, "MaxAngle": g.scalar("MaxAngle", 0.03)}, "RueGalaxyWPO",
                 extra_outputs=(("Intensity", unreal.CustomMaterialOutputType.CMOT_FLOAT1),))
    g.output(wpo, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    # Vertex-shader values reach the pixel shader through interpolators.
    intensity = g.node(unreal.MaterialExpressionVertexInterpolator)
    g.link(wpo, intensity, "", "Intensity")
    color_ps = g.unary(unreal.MaterialExpressionVertexInterpolator, color)
    emissive = custom(g, GALAXY_PIXEL, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                      {"UV": g.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=0), "Intensity": intensity,
                       "Color": color_ps, "MaxIntensity": g.scalar("MaxIntensity", 40.0)}, "RueGalaxyPixel")
    g.output(emissive, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path, "additive GPU-placed point sprites (instanced, scaled-space distance, flux-conserving)")


def build_sprite_mesh():
    """SM_RueSprite: the engine plane with bounds that always contain the camera (instances are moved by WPO)."""
    folder = "/Game/Generated/Meshes"
    path = f"{folder}/SM_RueSprite"
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mesh = EAL.duplicate_asset("/Engine/BasicShapes/Plane", path)
    if mesh is None:
        raise RuntimeError(f"could not create {path}")
    extent = unreal.Vector(1.0e12, 1.0e12, 1.0e12)
    mesh.set_editor_property("positive_bounds_extension", extent)
    mesh.set_editor_property("negative_bounds_extension", extent)
    EAL.save_asset(path, only_if_is_dirty=False)
    unreal.log(f"RUE generated {path} (sprite quad, bounds extended to 1e12 uu)")


for builder in (build_body, build_star, build_ring, build_glow, build_starfield, build_atmosphere, build_clouds,
                build_galaxy_points, build_sprite_mesh):
    builder()
unreal.log(f"RUE create_materials.py v{SCRIPT_VERSION} complete")
