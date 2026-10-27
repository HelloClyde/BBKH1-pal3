"""Build compact RGB565 + 1-bit alpha PAL3 UI image packs."""

from __future__ import annotations

import hashlib
import io
import math
import struct

from PIL import Image, ImageOps

from pal3_formats import CvdFile, CvdNode, read_cvd

from pal3_pack import (
    MAGIC_IMAGE,
    SectionPayload,
    SectionType,
    build_pack,
)


IMAGE_INFO = struct.Struct("<6I")
IMAGE_PIXEL_FORMAT_RGB565 = 1
IMAGE_FLAG_ALPHA = 1


def _rgb565(red: int, green: int, blue: int) -> int:
    return (
        ((red & 0xF8) << 8)
        | ((green & 0xFC) << 3)
        | (blue >> 3)
    )


def _encode_rgba_image(
    image: Image.Image,
    source_sha256: bytes,
) -> bytes:
    if image.mode != "RGBA":
        image = image.convert("RGBA")
    width, height = image.size
    if not 1 <= width <= 320 or not 1 <= height <= 240:
        raise ValueError("invalid encoded UI image bounds")
    if len(source_sha256) != 32:
        raise ValueError("invalid UI image source digest")

    pixels = bytearray()
    alpha_row_bytes = (width + 7) // 8
    alpha = bytearray(alpha_row_bytes * height)
    for y in range(height):
        for x in range(width):
            red, green, blue, opacity = image.getpixel((x, y))
            pixels.extend(
                struct.pack("<H", _rgb565(red, green, blue))
            )
            if opacity >= 128:
                alpha[y * alpha_row_bytes + x // 8] |= (
                    1 << (7 - x % 8)
                )

    info = IMAGE_INFO.pack(
        width,
        height,
        width * 2,
        alpha_row_bytes,
        IMAGE_PIXEL_FORMAT_RGB565,
        IMAGE_FLAG_ALPHA,
    )
    return build_pack(
        MAGIC_IMAGE,
        [
            SectionPayload(
                SectionType.IMAGE_INFO,
                info,
                count=1,
                stride=IMAGE_INFO.size,
            ),
            SectionPayload(
                SectionType.IMAGE_PIXELS,
                bytes(pixels),
                count=width * height,
                stride=2,
            ),
            SectionPayload(
                SectionType.IMAGE_ALPHA,
                bytes(alpha),
                count=len(alpha),
                stride=1,
            ),
        ],
        source_sha256,
    )


def build_ui_image_pack(
    source: bytes,
    *,
    max_width: int = 64,
    max_height: int = 64,
) -> bytes:
    if not source:
        raise ValueError("UI image source is empty")
    if not 1 <= max_width <= 320 or not 1 <= max_height <= 240:
        raise ValueError("invalid UI image bounds")
    with Image.open(io.BytesIO(source)) as opened:
        image = opened.convert("RGBA")
    bounds = image.getchannel("A").getbbox()
    if bounds is None:
        raise ValueError("UI image has no visible pixels")
    image = image.crop(bounds)
    resampling = getattr(Image, "Resampling", Image).LANCZOS
    image.thumbnail((max_width, max_height), resampling)
    width, height = image.size
    if width == 0 or height == 0:
        raise ValueError("UI image became empty")
    return _encode_rgba_image(
        image, hashlib.sha256(source).digest()
    )


def build_ui_sprite_pack(
    source: bytes,
    *,
    expected_width: int,
    expected_height: int,
) -> bytes:
    image = _load_rgba(source, "UI sprite")
    if image.size != (expected_width, expected_height):
        raise ValueError(
            "UI sprite dimensions do not match "
            f"{expected_width}x{expected_height}"
        )
    return _encode_rgba_image(
        image, hashlib.sha256(source).digest()
    )


def build_game_over_image_pack(source: bytes) -> bytes:
    """Extract PAL3's completed 256x256 Game Over plate.

    The retail ``ui/gameover/di.tga`` is a vertical strip of four 256x256
    reveal frames.  The last frame contains the complete calligraphy.  Keep
    its original placement and alpha while fitting it beside the landscape
    load/exit controls.
    """
    image = _load_rgba(source, "Game Over")
    if image.size != (256, 1024):
        raise ValueError("Game Over sprite dimensions do not match 256x1024")
    image = image.crop((0, 768, 256, 1024))
    if image.getchannel("A").getbbox() is None:
        raise ValueError("Game Over final frame has no visible pixels")
    resampling = getattr(Image, "Resampling", Image).LANCZOS
    image = image.resize((120, 120), resampling)
    return _encode_rgba_image(
        image, hashlib.sha256(source).digest()
    )


def build_combat_result_image_pack(
    win_source: bytes,
    lose_source: bytes,
    background_source: bytes,
    level_up_source: bytes,
    get_item_source: bytes,
) -> bytes:
    """Build the landscape combat-result atlas from PAL3 UI art.

    The retail win/lose textures are two vertical 256x256 reveal frames;
    the second frame is the completed calligraphy.  The remaining three
    textures are the original result background and centered level/item
    banners.  Packing the five adapted sprites into one 320x240 image keeps
    the device result screen to a single on-demand allocation.
    """
    named_sources = (
        ("bigwin", win_source),
        ("biglose", lose_source),
        ("back", background_source),
        ("levelup", level_up_source),
        ("getitem", get_item_source),
    )
    win = _load_rgba(win_source, "combat result win")
    lose = _load_rgba(lose_source, "combat result lose")
    background = _load_rgba(
        background_source, "combat result background"
    )
    level_up = _load_rgba(
        level_up_source, "combat result level up"
    )
    get_item = _load_rgba(
        get_item_source, "combat result get item"
    )
    expected_sizes = (
        (win, (256, 512), "win"),
        (lose, (256, 512), "lose"),
        (background, (256, 256), "background"),
        (level_up, (256, 64), "level up"),
        (get_item, (512, 128), "get item"),
    )
    for image, expected, label in expected_sizes:
        if image.size != expected:
            raise ValueError(
                f"combat result {label} dimensions do not match "
                f"{expected[0]}x{expected[1]}"
            )

    resampling = getattr(Image, "Resampling", Image).LANCZOS

    def fit_visible(
        image: Image.Image, size: tuple[int, int], label: str
    ) -> Image.Image:
        bounds = image.getchannel("A").getbbox()
        if bounds is None:
            raise ValueError(f"combat result {label} has no visible pixels")
        return ImageOps.contain(
            image.crop(bounds), size, method=resampling
        )

    # Atlas layout is consumed verbatim by renderer.c.
    # 0,0   : completed win calligraphy, 76x128
    # 76,0  : completed lose calligraphy, 76x128
    # 0,128 : first win reveal frame, 76x72
    # 76,128: first lose reveal frame, 76x72
    # 152,0 : result background border, 150x200
    # 0,200 : level-up banner, 150x40
    # 150,200: item banner, 150x40
    atlas = Image.new("RGBA", (320, 240), (0, 0, 0, 0))
    for source, x in ((win, 0), (lose, 76)):
        final_frame = source.crop((0, 256, 256, 512))
        sprite = fit_visible(
            final_frame, (76, 128), "calligraphy"
        )
        atlas.paste(
            sprite,
            (x + (76 - sprite.width) // 2,
             (128 - sprite.height) // 2),
            sprite,
        )
        reveal = fit_visible(
            source.crop((0, 0, 256, 256)),
            (76, 72),
            "calligraphy reveal",
        )
        atlas.paste(
            reveal,
            (x + (76 - reveal.width) // 2,
             128 + (72 - reveal.height)),
            reveal,
        )

    result_back = fit_visible(
        background, (150, 200), "background"
    )
    # Keep the original frame and sword ornament, but clear the label area;
    # the 320x240 result page supplies its own dynamic values there.
    result_back = result_back.copy()
    result_alpha = result_back.getchannel("A")
    for y in range(14, min(186, result_back.height)):
        for x in range(12, min(120, result_back.width)):
            result_alpha.putpixel((x, y), 0)
    result_back.putalpha(result_alpha)
    atlas.paste(
        result_back,
        (152 + (150 - result_back.width) // 2,
         (200 - result_back.height) // 2),
        result_back,
    )
    for source, x, label in (
        (level_up, 0, "level up"),
        (get_item, 150, "get item"),
    ):
        sprite = fit_visible(source, (150, 40), label)
        atlas.paste(
            sprite,
            (x + (150 - sprite.width) // 2,
             200 + (40 - sprite.height) // 2),
            sprite,
        )

    return _encode_rgba_image(
        atlas, _combined_source_digest(named_sources)
    )


COMBAT_COMMAND_ICON_NAMES = (
    "attack",
    "magic",
    "skill",
    "item",
    "defence",
    "flee",
    "lineup",
    "protect",
    "ai",
)


def _rotate_vector(
    vector: tuple[float, float, float],
    quaternion: tuple[float, float, float, float],
) -> tuple[float, float, float]:
    """Rotate one vector by a normalized PAL3 CVD quaternion."""
    vx, vy, vz = vector
    qx, qy, qz, qw = quaternion
    tx = 2.0 * (qy * vz - qz * vy)
    ty = 2.0 * (qz * vx - qx * vz)
    tz = 2.0 * (qx * vy - qy * vx)
    return (
        vx + qw * tx + qy * tz - qz * ty,
        vy + qw * ty + qz * tx - qx * tz,
        vz + qw * tz + qx * ty - qy * tx,
    )


def _inverse_quaternion(
    quaternion: tuple[float, float, float, float],
) -> tuple[float, float, float, float]:
    return (
        -quaternion[0],
        -quaternion[1],
        -quaternion[2],
        quaternion[3],
    )


def _key_at_time(keys: tuple[object, ...], time: float) -> object:
    selected = keys[0]
    for key in keys[1:]:
        if key.time > time:
            break
        selected = key
    return selected


def _combat_pointer_node(cvd: CvdFile) -> CvdNode:
    nodes: list[CvdNode] = []

    def visit(node: CvdNode) -> None:
        if node.mesh is not None:
            nodes.append(node)
        for child in node.children:
            visit(child)

    for model in cvd.models:
        visit(model)
    if len(nodes) != 1:
        raise ValueError("combat pointer CVD needs exactly one mesh node")
    node = nodes[0]
    if (
        node.mesh is None
        or len(node.mesh.frames) != 1
        or len(node.mesh.materials) != 1
        or not node.mesh.materials[0].triangles
    ):
        raise ValueError("combat pointer CVD mesh layout is unsupported")
    if node.mesh.materials[0].texture_name.lower() != "01.tga":
        raise ValueError("combat pointer CVD does not reference 01.tga")
    if len(node.rotation_keys) < 2 or len(node.rotation_keys) > 24:
        raise ValueError("combat pointer rotation key count is unsupported")
    return node


def render_combat_pointer_frames(
    cvd: CvdFile,
    texture: Image.Image,
) -> tuple[Image.Image, ...]:
    """Bake PAL3's rotating target CVD into small transparent sprites.

    This applies the authored CVD position, oriented scale and rotation keys,
    then texture-rasterizes its triangles with a depth buffer.  The retail
    final key duplicates the first key to close the loop, so it is omitted
    from the stored sprite sequence.
    """
    node = _combat_pointer_node(cvd)
    mesh = node.mesh
    assert mesh is not None
    if texture.mode != "RGBA":
        texture = texture.convert("RGBA")
    if texture.size != (64, 64):
        raise ValueError(
            "combat pointer texture dimensions do not match 64x64"
        )

    rotation_keys = node.rotation_keys
    first = rotation_keys[0].value
    last = rotation_keys[-1].value
    closing_dot = abs(sum(a * b for a, b in zip(first, last, strict=True)))
    if closing_dot > 0.9999 and rotation_keys[-1].time > rotation_keys[0].time:
        rotation_keys = rotation_keys[:-1]
    if not rotation_keys:
        raise ValueError("combat pointer has no distinct rotation frames")

    source_vertices = mesh.frames[0]
    transformed_frames: list[
        list[tuple[float, float, float, float, float]]
    ] = []
    for rotation_key in rotation_keys:
        position_key = _key_at_time(
            node.position_keys, rotation_key.time
        )
        scale_key = _key_at_time(node.scale_keys, rotation_key.time)
        orientation = scale_key.orientation
        inverse_orientation = _inverse_quaternion(orientation)
        frame_vertices = []
        for x, y, z, u, v in source_vertices:
            oriented = _rotate_vector(
                (x, y, z), inverse_orientation
            )
            scaled = (
                oriented[0] * scale_key.scale[0] * node.scale_factor,
                oriented[1] * scale_key.scale[1] * node.scale_factor,
                oriented[2] * scale_key.scale[2] * node.scale_factor,
            )
            scaled = _rotate_vector(scaled, orientation)
            rotated = _rotate_vector(scaled, rotation_key.value)
            frame_vertices.append(
                (
                    rotated[0] + position_key.value[0],
                    rotated[1] + position_key.value[1],
                    rotated[2] + position_key.value[2],
                    u,
                    v,
                )
            )
        transformed_frames.append(frame_vertices)

    min_x = min(vertex[0] for frame in transformed_frames for vertex in frame)
    max_x = max(vertex[0] for frame in transformed_frames for vertex in frame)
    min_y = min(vertex[1] for frame in transformed_frames for vertex in frame)
    max_y = max(vertex[1] for frame in transformed_frames for vertex in frame)
    if max_x - min_x < 1.0e-6 or max_y - min_y < 1.0e-6:
        raise ValueError("combat pointer CVD has degenerate bounds")

    cell_width = 24
    cell_height = 32
    scale = min(
        (cell_width - 4) / (max_x - min_x),
        (cell_height - 4) / (max_y - min_y),
    )
    center_x = (min_x + max_x) * 0.5
    center_y = (min_y + max_y) * 0.5
    texture_width, texture_height = texture.size
    frames: list[Image.Image] = []
    triangles = mesh.materials[0].triangles
    for vertices in transformed_frames:
        projected = [
            (
                (vertex[0] - center_x) * scale + cell_width * 0.5,
                (center_y - vertex[1]) * scale + cell_height * 0.5,
                vertex[2],
                vertex[3],
                vertex[4],
            )
            for vertex in vertices
        ]
        frame = Image.new(
            "RGBA", (cell_width, cell_height), (0, 0, 0, 0)
        )
        depth = [-math.inf] * (cell_width * cell_height)
        for first_index, second_index, third_index in triangles:
            first_vertex = projected[first_index]
            second_vertex = projected[second_index]
            third_vertex = projected[third_index]
            denominator = (
                (second_vertex[1] - third_vertex[1]) *
                (first_vertex[0] - third_vertex[0]) +
                (third_vertex[0] - second_vertex[0]) *
                (first_vertex[1] - third_vertex[1])
            )
            if abs(denominator) < 1.0e-8:
                continue
            left = max(
                0,
                int(math.floor(min(
                    first_vertex[0], second_vertex[0], third_vertex[0]
                ))),
            )
            right = min(
                cell_width - 1,
                int(math.ceil(max(
                    first_vertex[0], second_vertex[0], third_vertex[0]
                ))),
            )
            top = max(
                0,
                int(math.floor(min(
                    first_vertex[1], second_vertex[1], third_vertex[1]
                ))),
            )
            bottom = min(
                cell_height - 1,
                int(math.ceil(max(
                    first_vertex[1], second_vertex[1], third_vertex[1]
                ))),
            )
            for pixel_y in range(top, bottom + 1):
                sample_y = pixel_y + 0.5
                for pixel_x in range(left, right + 1):
                    sample_x = pixel_x + 0.5
                    weight_first = (
                        (second_vertex[1] - third_vertex[1]) *
                        (sample_x - third_vertex[0]) +
                        (third_vertex[0] - second_vertex[0]) *
                        (sample_y - third_vertex[1])
                    ) / denominator
                    weight_second = (
                        (third_vertex[1] - first_vertex[1]) *
                        (sample_x - third_vertex[0]) +
                        (first_vertex[0] - third_vertex[0]) *
                        (sample_y - third_vertex[1])
                    ) / denominator
                    weight_third = 1.0 - weight_first - weight_second
                    if min(weight_first, weight_second, weight_third) < -1.0e-5:
                        continue
                    pixel_depth = (
                        weight_first * first_vertex[2] +
                        weight_second * second_vertex[2] +
                        weight_third * third_vertex[2]
                    )
                    offset = pixel_y * cell_width + pixel_x
                    if pixel_depth < depth[offset]:
                        continue
                    u = (
                        weight_first * first_vertex[3] +
                        weight_second * second_vertex[3] +
                        weight_third * third_vertex[3]
                    )
                    v = (
                        weight_first * first_vertex[4] +
                        weight_second * second_vertex[4] +
                        weight_third * third_vertex[4]
                    )
                    texture_x = min(
                        texture_width - 1,
                        max(0, int(u * (texture_width - 1) + 0.5)),
                    )
                    texture_y = min(
                        texture_height - 1,
                        max(0, int(v * (texture_height - 1) + 0.5)),
                    )
                    color = texture.getpixel((texture_x, texture_y))
                    if color[3] < 128:
                        continue
                    depth[offset] = pixel_depth
                    frame.putpixel((pixel_x, pixel_y), color)
        if frame.getchannel("A").getbbox() is None:
            raise ValueError("combat pointer frame has no visible pixels")
        frames.append(frame)
    return tuple(frames)


def build_combat_list_image_pack(
    magic_panel_source: bytes,
    skill_panel_source: bytes,
    item_panel_source: bytes,
    selection_source: bytes,
    pointer_cvd_source: bytes,
    pointer_texture_source: bytes,
) -> bytes:
    """Build landscape spell/skill/item panels plus the retail pointer."""
    named_sources = (
        ("magicpanel", magic_panel_source),
        ("skillpanel", skill_panel_source),
        ("itempanel", item_panel_source),
        ("selection", selection_source),
        ("pointer-cvd", pointer_cvd_source),
        ("pointer-texture", pointer_texture_source),
    )
    panels = []
    for label, source in named_sources[:3]:
        panel = _load_rgba(source, f"combat {label}")
        if panel.size != (256, 256):
            raise ValueError(
                f"combat {label} dimensions do not match 256x256"
            )
        bounds = panel.getchannel("A").getbbox()
        if bounds is None:
            raise ValueError(f"combat {label} has no visible pixels")
        panels.append(panel.crop(bounds))
    selection = _load_rgba(selection_source, "combat list selection")
    if selection.size != (256, 32):
        raise ValueError(
            "combat list selection dimensions do not match 256x32"
        )
    pointer_texture = _load_rgba(
        pointer_texture_source, "combat pointer texture"
    )
    if not pointer_cvd_source:
        raise ValueError("combat pointer CVD source is empty")
    pointer_frames = render_combat_pointer_frames(
        read_cvd(pointer_cvd_source), pointer_texture
    )
    if len(pointer_frames) > 12:
        raise ValueError("combat pointer has too many stored frames")

    resampling = getattr(Image, "Resampling", Image).LANCZOS
    atlas = Image.new("RGBA", (320, 240), (0, 0, 0, 0))
    for panel, position in zip(
        panels, ((0, 0), (150, 0), (0, 120)), strict=True
    ):
        adapted = panel.resize((150, 120), resampling)
        atlas.paste(adapted, position, adapted)
    selection = selection.resize((120, 12), resampling)
    atlas.paste(selection, (150, 120), selection)
    for index, frame in enumerate(pointer_frames):
        atlas.paste(
            frame,
            (150 + (index % 6) * 24, 136 + (index // 6) * 32),
            frame,
        )
    return _encode_rgba_image(
        atlas, _combined_source_digest(named_sources)
    )


def build_combat_ai_image_pack(
    background_source: bytes,
    mode_sources: tuple[bytes, bytes],
    policy_sources: tuple[bytes, bytes],
    action_sources: tuple[tuple[bytes, bytes], ...],
    ok_sources: tuple[bytes, bytes, bytes],
    name_sources: tuple[bytes, bytes, bytes, bytes, bytes],
) -> bytes:
    """Build the licensed PAL3 AI strategy panel for 320x240."""
    if len(action_sources) != 4:
        raise ValueError("combat AI panel needs four action pairs")
    named_sources: list[tuple[str, bytes]] = [
        ("back", background_source)
    ]
    background = _load_rgba(
        background_source, "combat AI background"
    )
    if background.size != (256, 256):
        raise ValueError(
            "combat AI background dimensions do not match 256x256"
        )

    state_groups = (
        ("mode", mode_sources),
        ("policy", policy_sources),
        *((f"action-{index}", sources)
          for index, sources in enumerate(action_sources)),
    )
    loaded_groups: list[tuple[Image.Image, Image.Image]] = []
    for label, sources in state_groups:
        if len(sources) != 2:
            raise ValueError(
                f"combat AI {label} needs two states"
            )
        images = []
        for state, source in enumerate(sources):
            image = _load_rgba(
                source, f"combat AI {label} state {state}"
            )
            if image.size != (128, 32):
                raise ValueError(
                    f"combat AI {label} dimensions do not match 128x32"
                )
            images.append(image)
            named_sources.append((f"{label}-{state}", source))
        loaded_groups.append((images[0], images[1]))

    loaded_ok = []
    for state, source in enumerate(ok_sources):
        image = _load_rgba(source, f"combat AI OK state {state}")
        if image.size != (128, 32):
            raise ValueError(
                "combat AI OK dimensions do not match 128x32"
            )
        loaded_ok.append(image)
        named_sources.append((f"ok-{state}", source))

    loaded_names = []
    for index, source in enumerate(name_sources):
        image = _load_rgba(source, f"combat AI name {index}")
        if image.size != (64, 16):
            raise ValueError(
                "combat AI name dimensions do not match 64x16"
            )
        loaded_names.append(image)
        named_sources.append((f"name-{index}", source))

    resampling = getattr(Image, "Resampling", Image).LANCZOS
    atlas = Image.new("RGBA", (320, 191), (0, 0, 0, 0))
    bounds = background.getchannel("A").getbbox()
    if bounds is None:
        raise ValueError("combat AI background has no visible pixels")
    panel = background.crop(bounds).resize((150, 149), resampling)
    atlas.paste(panel, (0, 0), panel)

    for row, images in enumerate(loaded_groups):
        for state, image in enumerate(images):
            bounds = image.getchannel("A").getbbox()
            if bounds is None:
                raise ValueError("combat AI state has no visible pixels")
            sprite = image.crop(bounds).resize((72, 25), resampling)
            atlas.paste(sprite, (150 + state * 72, row * 25), sprite)
    for state, image in enumerate(loaded_ok):
        bounds = image.getchannel("A").getbbox()
        if bounds is None:
            raise ValueError("combat AI OK state has no visible pixels")
        sprite = image.crop(bounds).resize((90, 25), resampling)
        atlas.paste(sprite, (state * 90, 150), sprite)
    for index, image in enumerate(loaded_names):
        bounds = image.getchannel("A").getbbox()
        if bounds is None:
            raise ValueError("combat AI name has no visible pixels")
        sprite = image.crop(bounds)
        if sprite.width > 58:
            sprite = sprite.resize((58, sprite.height), resampling)
        atlas.paste(
            sprite,
            (index * 60 + (60 - sprite.width) // 2,
             175 + (16 - sprite.height) // 2),
            sprite,
        )
    return _encode_rgba_image(
        atlas, _combined_source_digest(named_sources)
    )


def build_combat_command_image_pack(
    background_source: bytes,
    selected_sources: tuple[bytes, ...],
    disabled_sources: tuple[bytes, ...],
) -> bytes:
    """Build the retail eight-command wheel and explicit disabled AI.

    The 256x256 retail background already contains every normal command
    icon.  Only state 1 (selected) and state 3 (disabled) need separate
    overlays.  The compact 320x136 atlas keeps the exact nine-icon order
    shared with renderer.c while avoiding 36 redundant 64x64 frames.
    """
    icon_count = len(COMBAT_COMMAND_ICON_NAMES)
    if (
        len(selected_sources) != icon_count
        or len(disabled_sources) != icon_count
    ):
        raise ValueError(
            "combat command UI needs nine selected and disabled icons"
        )
    background = _load_rgba(
        background_source, "combat command background"
    )
    if background.size != (256, 256):
        raise ValueError(
            "combat command background dimensions do not match 256x256"
        )
    named_sources: list[tuple[str, bytes]] = [
        ("back", background_source)
    ]
    selected_images: list[Image.Image] = []
    disabled_images: list[Image.Image] = []
    for state_name, sources, images in (
        ("selected", selected_sources, selected_images),
        ("disabled", disabled_sources, disabled_images),
    ):
        for icon_name, source in zip(
            COMBAT_COMMAND_ICON_NAMES, sources, strict=True
        ):
            image = _load_rgba(
                source, f"combat command {icon_name} {state_name}"
            )
            if image.size != (64, 64):
                raise ValueError(
                    f"combat command {icon_name} {state_name} "
                    "dimensions do not match 64x64"
                )
            images.append(image)
            named_sources.append(
                (f"{icon_name}-{state_name}", source)
            )

    # Retail TGA canvases use lower-left anchors: the wheel occupies only
    # (0,103)-(151,256), while icon pixels occupy the lower-left portion of
    # each 64x64 image.  Crop those authored transparent margins and apply
    # the wheel's exact x/y scale to every overlay before centering it in a
    # fixed cell.  This preserves the original anchor relationship.
    background_bounds = background.getchannel("A").getbbox()
    if background_bounds is None:
        raise ValueError("combat command background has no visible pixels")
    source_width = background_bounds[2] - background_bounds[0]
    source_height = background_bounds[3] - background_bounds[1]

    # Atlas layout is consumed verbatim by renderer.c:
    # 0,0,136,136 : complete normal-state command wheel
    # 136,0       : selected icons, four per 40x40 row
    # 136,120     : disabled icons, four per 40x40 row
    resampling = getattr(Image, "Resampling", Image).LANCZOS
    atlas = Image.new("RGBA", (320, 240), (0, 0, 0, 0))
    wheel = background.crop(background_bounds).resize(
        (136, 136), resampling
    )
    atlas.paste(wheel, (0, 0), wheel)
    for state_row, images in enumerate(
        (selected_images, disabled_images)
    ):
        row_base = state_row * 120
        for index, image in enumerate(images):
            bounds = image.getchannel("A").getbbox()
            if bounds is None:
                raise ValueError(
                    "combat command icon has no visible pixels"
                )
            cropped = image.crop(bounds)
            sprite_width = max(
                1,
                (cropped.width * 136 + source_width // 2) //
                source_width,
            )
            sprite_height = max(
                1,
                (cropped.height * 136 + source_height // 2) //
                source_height,
            )
            if sprite_width > 40 or sprite_height > 40:
                fitted = ImageOps.contain(
                    cropped, (40, 40), method=resampling
                )
                sprite_width, sprite_height = fitted.size
            else:
                fitted = cropped.resize(
                    (sprite_width, sprite_height), resampling
                )
            sprite = fitted
            cell_x = 136 + (index % 4) * 40
            cell_y = row_base + (index // 4) * 40
            atlas.paste(
                sprite,
                (
                    cell_x + (40 - sprite_width) // 2,
                    cell_y + (40 - sprite_height) // 2,
                ),
                sprite,
            )
    return _encode_rgba_image(
        atlas, _combined_source_digest(tuple(named_sources))
    )


def _load_rgba(source: bytes, label: str) -> Image.Image:
    if not source:
        raise ValueError(f"{label} source is empty")
    with Image.open(io.BytesIO(source)) as opened:
        return opened.convert("RGBA")


def _combined_source_digest(
    named_sources: tuple[tuple[str, bytes], ...],
) -> bytes:
    digest = hashlib.sha256()
    for name, source in named_sources:
        encoded_name = name.encode("ascii")
        digest.update(struct.pack("<I", len(encoded_name)))
        digest.update(encoded_name)
        digest.update(struct.pack("<I", len(source)))
        digest.update(source)
    return digest.digest()


def build_encamp_image_packs(
    background_source: bytes,
    turntable_source: bytes,
    head_sources: tuple[bytes, bytes, bytes, bytes, bytes],
) -> tuple[bytes, bytes]:
    """Build the 320x240 campsite plate and five-head sprite strip."""
    if len(head_sources) != 5:
        raise ValueError("encamp needs exactly five head images")
    resampling = getattr(Image, "Resampling", Image).LANCZOS

    background = ImageOps.fit(
        _load_rgba(background_source, "encamp background"),
        (320, 240),
        method=resampling,
    )
    turntable = _load_rgba(
        turntable_source, "encamp turntable"
    )
    turntable.thumbnail((160, 160), resampling)
    wheel_layer = Image.new("RGBA", (320, 240), (0, 0, 0, 0))
    wheel_layer.paste(turntable, (156, 32), turntable)
    background = Image.alpha_composite(background, wheel_layer)

    head_strip = Image.new("RGBA", (120, 24), (0, 0, 0, 0))
    for index, source in enumerate(head_sources):
        head = _load_rgba(source, f"encamp head {index}")
        bounds = head.getchannel("A").getbbox()
        if bounds is None:
            raise ValueError(
                f"encamp head {index} has no visible pixels"
            )
        head = head.crop(bounds)
        head.thumbnail((24, 24), resampling)
        x = index * 24 + (24 - head.width) // 2
        y = (24 - head.height) // 2
        head_strip.paste(head, (x, y), head)

    background_digest = _combined_source_digest(
        (
            ("background", background_source),
            ("turntable", turntable_source),
        )
    )
    heads_digest = _combined_source_digest(
        tuple(
            (f"head{index}", source)
            for index, source in enumerate(head_sources)
        )
    )
    return (
        _encode_rgba_image(background, background_digest),
        _encode_rgba_image(head_strip, heads_digest),
    )


def build_kill_fly_image_pack(
    net_source: bytes,
    net_hit_source: bytes,
    normal_fly_source: bytes,
    gold_fly_source: bytes,
    dead_fly_source: bytes,
) -> bytes:
    """Build one deterministic atlas from PAL3's five fly-game sprites."""
    sources = (
        ("kill", net_source, (128, 128), (0, 0)),
        ("kill_pa", net_hit_source, (128, 128), (128, 0)),
        ("flyer_nor", normal_fly_source, (32, 32), (0, 128)),
        ("flyer_gold", gold_fly_source, (32, 32), (32, 128)),
        ("flyerdie", dead_fly_source, (32, 32), (64, 128)),
    )
    atlas = Image.new("RGBA", (256, 160), (0, 0, 0, 0))
    digest_sources: list[tuple[str, bytes]] = []
    for name, source, expected_size, position in sources:
        image = _load_rgba(source, f"kill fly {name}")
        if image.size != expected_size:
            raise ValueError(
                f"kill fly {name} dimensions do not match "
                f"{expected_size[0]}x{expected_size[1]}"
            )
        atlas.paste(image, position, image)
        digest_sources.append((name, source))
    return _encode_rgba_image(
        atlas, _combined_source_digest(tuple(digest_sources))
    )
