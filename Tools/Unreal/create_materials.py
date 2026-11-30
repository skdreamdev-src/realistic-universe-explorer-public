"""
Generates the project's material assets under /Game/Generated/Materials (Unreal editor Python).

Run headless:  Tools/Unreal/run_python.ps1 Tools/Unreal/create_materials.py
Assets are fully regenerated on every run (generated content, never hand-edited).

All materials are UNLIT: lighting is computed in the material from a per-body SunDirection
parameter, because rendering uses camera-relative, distance-compressed positions in which a
single scene light cannot light every body from the true direction of the Sun (ADR-016).
"""
import unreal

SCRIPT_VERSION = "1.1.0"  # 1.1.0 (M4): atmosphere + cloud shells, analytic ring shadow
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


def build_body():
    material, path = recreate("M_RueBody")
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    g = Graph(material)
    normal = g.node(unreal.MaterialExpressionVertexNormalWS)
    sun = g.vector("SunDirection", (1.0, 0.0, 0.0))
    n_dot_l = g.dot(normal, sun)
    lambert = g.saturate(n_dot_l)

    # Object-space direction on the unit sphere; local +Z is the body's north pole.
    local_dir = g.unary(unreal.MaterialExpressionNormalize, g.node(unreal.MaterialExpressionLocalPosition))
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

    albedo = g.lerp(g.vector("BaseColor", (0.5, 0.5, 0.5)), g.vector("SecondaryColor", (0.3, 0.3, 0.3)),
                    g.saturate(g.add(band_term, noise_term)))
    lit = g.mul(albedo, g.add(g.scalar("Ambient", 0.015), lambert))

    fresnel = g.node(unreal.MaterialExpressionFresnel, exponent=3.0, base_reflect_fraction=0.0)
    g.link(normal, fresnel, "Normal")
    day_side = g.saturate(g.add(n_dot_l, g.const(0.25)))
    rim = g.mul(g.mul(g.mul(fresnel, g.scalar("AtmosphereStrength", 0.0)), g.vector("AtmosphereColor", (0.43, 0.66, 1.0))), day_side)
    g.output(g.add(lit, rim), unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path, "unlit body, per-body SunDirection, procedural bands/noise, atmosphere rim")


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
    daylight = g.saturate(g.add(g.dot(normal, g.vector("SunDirection", (1.0, 0.0, 0.0))), g.const(0.25)))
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
    lambert = g.saturate(g.dot(g.node(unreal.MaterialExpressionVertexNormalWS), g.vector("SunDirection", (1.0, 0.0, 0.0))))
    g.output(g.mul(g.vector("CloudColor", (0.95, 0.96, 0.98)), g.add(g.scalar("Ambient", 0.01), lambert)), unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    finish(material, path, "translucent cloud shell from 3D noise, Lambert lit")


for builder in (build_body, build_star, build_ring, build_glow, build_starfield, build_atmosphere, build_clouds):
    builder()
unreal.log(f"RUE create_materials.py v{SCRIPT_VERSION} complete")
