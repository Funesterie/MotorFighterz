"""Author the one local Grenoble survey facade material; no external textures or dependencies."""
import unreal as u

FOLDER = "/Game/MotorFighterz/Art/NossenLook"
NAME = "M_GrenobleCitySkin"
HLSL = r"""
float family = floor(FacadeData.r * (255.0 / 32.0) + 0.5) - 1.0;
if (family < 0.0) return float4(0.255, 0.218, 0.198, 0.0);
float2 cell = float2(frac(FacadeUV.x) - 0.5, frac(FacadeUV.y));
float floorId = floor(FacadeUV.y);
float bayId = floor(FacadeUV.x);
float seed = FacadeData.b;
float hash = frac(frac(bayId * 0.618039 + floorId * 0.347293 + seed * 0.71817) *
                  (13.73 + floorId * 0.176 + seed * 41.5));
float2 pixelFootprint = fwidth(FacadeUV);
float2 aa = clamp(pixelFootprint, 0.002, 0.16);
float resolved = 1.0 - smoothstep(0.045, 0.29, max(pixelFootprint.x, pixelFootprint.y));
float3 wall = float3(0.34, 0.25, 0.18);
float3 stone = float3(0.54, 0.40, 0.27);
float opening = 0.248;
if (family == 1.0) { wall = float3(0.36,0.172,0.115); stone = float3(0.62,0.48,0.35); opening=0.25; }
else if (family == 2.0) { wall = float3(0.42,0.361,0.284); stone = float3(0.65,0.56,0.43); opening=0.23; }
else if (family == 3.0) { wall = float3(0.235,0.36,0.347); stone = float3(0.48,0.50,0.401); opening=0.26; }
else if (family == 4.0) { wall = float3(0.21,0.25,0.31); stone = float3(0.38,0.41,0.46); opening=0.38; }
else if (family == 5.0) { wall = float3(0.276,0.325,0.30); stone = float3(0.45,0.51,0.469); opening=0.34; }
float ground = 1.0 - step(1.0, floorId);
float industrial = step(4.5, family);
float office = step(3.5, family) * (1.0 - industrial);
float retail = ground * step(0.34, seed) * (1.0 - industrial) * (1.0 - office);
float deepDoor = ground * step(0.62, hash) * (1.0 - retail) * (1.0 - office);
float u = abs(cell.x);
float hi = 0.78;
float lo = lerp(0.26, 0.115, max(deepDoor, retail));
float width = lerp(opening, 0.395, retail);
width = lerp(width, 0.34, industrial * ground);
float arch = (1.0 - step(0.5,family)) * retail;
float xArc = saturate(u / max(width, 0.001));
hi -= arch * 0.14 * (1.0 - sqrt(saturate(1.0 - xArc*xArc)));
float salt = FacadeData.g * 0.9 + 0.60;
float frequency = lerp(7.0, 20.0, industrial);
float tile = abs(frac(cell.x * frequency + 0.52 * floor(cell.y*10.0)) - 0.5);
float mortar = (1.0-smoothstep(0.010,0.027 + aa.y, abs(frac(cell.y * 11.0) - 0.5))) * 0.22;
float brick = step(0.5,family) * (1.0 - step(1.5,family));
float seams = industrial * (1.0-smoothstep(0.026,0.105 + aa.x, tile)) * 0.14;
float3 color = wall * salt * (1.0 - resolved * (mortar * brick + seams));
float floorLine = 1.0 - smoothstep(0.008, 0.039 + aa.y, abs(cell.y - 0.955));
float lower = (1.0-smoothstep(0.08,0.135 + aa.y,cell.y)) * ground;
float crown = smoothstep(0.935, 0.995, cell.y) * 0.35;
color = lerp(color,stone * salt,(floorLine * (0.25 + 0.47 * (1.0-industrial)) + crown * 0.28) * 0.84);
color = lerp(color,stone * salt * 0.59,lower*0.68);
// Wide stone reveal and inset glass. Shadows remain readable in overcast / direct light.
float frame = (1.0-smoothstep(width+0.030-aa.x,width+0.030+aa.x,u))
    * smoothstep(lo-0.045-aa.y,lo-0.045+aa.y,cell.y) * (1.0-smoothstep(hi+0.047-aa.y,hi+0.047+aa.y,cell.y));
float pane = (1.0-smoothstep(width-aa.x,width+aa.x,u))
    * smoothstep(lo-aa.y,lo+aa.y,cell.y) * (1.0-smoothstep(hi-aa.y,hi+aa.y,cell.y));
float sill = (1.0-smoothstep(width+0.067-aa.x,width+0.067+aa.x,u))
    * (1.0-smoothstep(0.024,0.049+aa.y,abs(cell.y-(lo-0.047))));
float upperTrim = industrial * (1.0-smoothstep(0.012,0.04+aa.y,abs(cell.y-0.87)));
color = lerp(color,stone*salt * (0.69 + 0.22 * step(lo + 0.14,cell.y)),frame*0.92);
color = lerp(color,stone*salt,saturate(sill*0.75+upperTrim*0.28));
float steelDoor = industrial * ground * step(0.44,hash);
float3 opaqueWindow = lerp(float3(0.021,0.024,0.029),float3(0.049,0.055,0.064),cell.y);
opaqueWindow = lerp(opaqueWindow,float3(0.107,0.133,0.145)*(0.72+0.28*frac(cell.y*17.0)),steelDoor);
float mullion = (1.0-smoothstep(0.010,0.023+aa.x,u));
mullion = max(mullion, (1.0-smoothstep(0.007,0.026+aa.y,abs(cell.y-0.58))) * (1.0-steelDoor));
float slats = (1.0-smoothstep(0.01,0.038+aa.y,abs(frac(cell.y*16.0)-0.5))) * steelDoor;
float glass = pane * (1.0-resolved * max(mullion,slats));
color = lerp(color,float3(0.054,0.060,0.066),pane*0.93);
color = lerp(color,opaqueWindow,glass*0.96);
float lighting = smoothstep(0.71,0.78,hash) * (0.19 + hash * 0.46);
lighting *= glass * resolved * (1.0 - steelDoor) * (1.0 - 0.57 * industrial);
float graphite = dot(color,float3(0.299,0.587,0.114));
color = lerp(graphite * float3(0.97,1.00,1.07),color,0.54) * 0.76;
return float4(color,lighting);
"""

assets = u.EditorAssetLibrary
mt = u.MaterialEditingLibrary
factory = u.AssetToolsHelpers.get_asset_tools()
path = FOLDER + "/" + NAME
material = assets.load_asset(path) if assets.does_asset_exist(path) else factory.create_asset(NAME, FOLDER, u.Material, u.MaterialFactoryNew())
if not material:
    raise RuntimeError("Unable to create " + path)
mt.delete_all_material_expressions(material)

def node(kind, x, y):
    value = mt.create_material_expression(material, kind, x, y)
    if not value:
        raise RuntimeError(str(kind))
    return value

def connect(a, output, b, input_name):
    if not mt.connect_material_expressions(a, output, b, input_name):
        raise RuntimeError("Connection refused: " + output + " -> " + input_name)

def property_(src, output, target):
    if not mt.connect_material_property(src, output, target):
        raise RuntimeError("Material property refused: " + str(target))

uv = node(u.MaterialExpressionTextureCoordinate, -1220, -250)
vertex = node(u.MaterialExpressionVertexColor, -1220, -20)
shader = node(u.MaterialExpressionCustom, -890, -260)
shader.set_editor_property("description", "Grenoble | six city-scale architectural facade families")
shader.set_editor_property("output_type", u.CustomMaterialOutputType.CMOT_FLOAT4)
shader.set_editor_property("code", HLSL)
inputs = []
for name in ("FacadeUV", "FacadeData"):
    entry = u.CustomInput()
    entry.set_editor_property("input_name", name)
    inputs.append(entry)
shader.set_editor_property("inputs", inputs)
connect(uv, "", shader, "FacadeUV")
connect(vertex, "", shader, "FacadeData")

rgb = node(u.MaterialExpressionComponentMask, -450, -250)
for channel in ("r", "g", "b", "a"):
    rgb.set_editor_property(channel, channel != "a")
connect(shader, "", rgb, "Input")
glow = node(u.MaterialExpressionComponentMask, -450, 160)
for channel in ("r", "g", "b", "a"):
    glow.set_editor_property(channel, channel == "a")
connect(shader, "", glow, "Input")
amber = node(u.MaterialExpressionConstant3Vector, -450, 340)
amber.set_editor_property("constant", u.LinearColor(0.70, 0.53, 0.34, 1.0))
lights = node(u.MaterialExpressionMultiply, -250, 150)
connect(glow, "", lights, "A")
connect(amber, "", lights, "B")

fill = node(u.MaterialExpressionMultiply, -240, 40)
fill.set_editor_property("const_b", 0.048)
connect(rgb, "", fill, "A")
emission = node(u.MaterialExpressionAdd, -45, 70)
connect(fill, "", emission, "A")
connect(lights, "", emission, "B")
rough = node(u.MaterialExpressionConstant, -260, 440)
rough.set_editor_property("r", 0.69)
property_(rgb, "", u.MaterialProperty.MP_BASE_COLOR)
property_(emission, "", u.MaterialProperty.MP_EMISSIVE_COLOR)
property_(rough, "", u.MaterialProperty.MP_ROUGHNESS)
mt.recompile_material(material)
if not assets.save_loaded_asset(material, False):
    raise RuntimeError("Cannot save " + path)
u.log("GRENOBLE_CITY_SKIN_READY " + path)
