# LVGL v9.4 GE/G2D Hardware Acceleration Capability Summary

## Scope

This document summarizes the actual hardware acceleration coverage implemented by `hc-porting/lv_hc_g2d.c` in `components/liblvgl-v9/source`.

Primary reference files:

- `components/liblvgl-v9/source/hc-porting/lv_hc_g2d.c`
- `components/liblvgl-v9/source/src/draw/lv_draw.c`
- `components/liblvgl-v9/source/src/draw/lv_draw_rect.c`
- `components/liblvgl-v9/source/src/draw/lv_draw_label.c`
- `components/liblvgl-v9/source/src/draw/lv_draw_mask.c`

This summary focuses on:

- What LVGL draw tasks are handled by the GE backend
- What operations are supported only under constraints
- What operations are not accelerated at all
- What capability gaps are most important for follow-up

## 1. High-Level Conclusion

The current `lv_hc_g2d.c` backend does not provide broad LVGL v9.4 draw coverage.

It only registers and executes these draw task types:

- `LV_DRAW_TASK_TYPE_FILL`
- `LV_DRAW_TASK_TYPE_IMAGE`
- `LV_DRAW_TASK_TYPE_LAYER`

All other LVGL draw task types are not handled by this GE backend and therefore fall back to software rendering.

## 2. Currently Accelerated Capabilities

### 2.1 Fill

GE acceleration is implemented for plain rectangle fill:

- Solid color fill
- Full opacity fill
- Partial opacity fill
- Transparent clear on alpha-capable destination formats

Supported destination color formats:

- `LV_COLOR_FORMAT_RGB565`
- `LV_COLOR_FORMAT_ARGB1555`
- `LV_COLOR_FORMAT_ARGB4444`
- `LV_COLOR_FORMAT_RGB888`
- `LV_COLOR_FORMAT_XRGB8888`
- `LV_COLOR_FORMAT_ARGB8888`

Implementation entry:

- `hc_g2d_fill()`
- `ge_rect_fill()`

### 2.2 Image Blit

GE acceleration is implemented for image draw tasks under a restricted subset:

- Normal image blit
- Cropped blit
- Tiled image draw through LVGL helper plus repeated GE blit
- Rotation-only image draw
- Scale-only image draw
- Flip
- Stretch blit
- Global opacity
- Alpha blending for supported source formats

Supported source color formats:

- `LV_COLOR_FORMAT_RGB565`
- `LV_COLOR_FORMAT_RGB565A8`
- `LV_COLOR_FORMAT_RGB888`
- `LV_COLOR_FORMAT_XRGB8888`
- `LV_COLOR_FORMAT_ARGB8888`
- `LV_COLOR_FORMAT_ARGB1555`
- `LV_COLOR_FORMAT_ARGB4444`

Important constraint:

- For normal image acceleration, source type must be `LV_IMAGE_SRC_VARIABLE`

Implementation entry:

- `hc_g2d_image()`
- `hc_g2d_image_core_cb()`
- `hc_g2d_blit()`
- `hc_g2d_blit_rgb565a8()`

### 2.3 Layer Blend

GE acceleration is implemented for layer-to-layer composition by converting the source layer draw buffer into an image source and reusing the image path.

Supported cases:

- Normal layer blend
- Opaque layer copy
- Alpha layer blend
- Rotation-only layer draw
- Scale-only layer draw

Important constraint:

- Source layer must not use `LV_COLOR_FORMAT_ARGB8888_PREMULTIPLIED`

Implementation entry:

- `hc_g2d_layer()`

## 3. Supported Draw Task Types vs LVGL v9.4 Task Set

LVGL v9.4 draw task types include at least:

- `FILL`
- `BORDER`
- `BOX_SHADOW`
- `LETTER`
- `LABEL`
- `IMAGE`
- `LAYER`
- `LINE`
- `ARC`
- `TRIANGLE`
- `MASK_RECTANGLE`
- `MASK_BITMAP`
- `VECTOR`
- `3D`

Current GE backend coverage:

| Draw task type | GE support status | Notes |
| --- | --- | --- |
| `FILL` | Supported with restrictions | No radius, no gradient |
| `IMAGE` | Supported with restrictions | Only selected image descriptors and formats |
| `LAYER` | Supported with restrictions | Reuses image path |
| `BORDER` | Not supported | Always software |
| `BOX_SHADOW` | Not supported | Always software |
| `LETTER` | Not supported | Always software |
| `LABEL` | Not supported | Always software |
| `LINE` | Not supported | Always software |
| `ARC` | Not supported | Always software |
| `TRIANGLE` | Not supported | Always software |
| `MASK_RECTANGLE` | Not supported | Always software |
| `MASK_BITMAP` | Not supported | Always software |
| `VECTOR` | Not supported | Always software |
| `3D` | Not supported | Always software |

## 4. Operations Not Using GE at All

The following LVGL operations are currently outside GE coverage because their draw task types are not implemented in `hc_g2d_evaluate_cb()` and `hc_g2d_execute()`.

### 4.1 Rectangle-Related Effects

- Border drawing
- Outline drawing
- Box shadow drawing

Impact:

- Even when rectangle background fill is accelerated, border and shadow still consume CPU
- Rounded widgets often still have significant software rendering cost

### 4.2 Text and Glyph Rendering

- Label rendering
- Single letter rendering
- Font glyph blending
- Symbol font rendering

Impact:

- Text-heavy UI remains primarily software rendered
- Any scene dominated by labels, menus, list items, clocks, subtitles, or scrolling text gets limited benefit from GE

### 4.3 Primitive Geometry

- Line drawing
- Arc drawing
- Triangle drawing

Impact:

- Gauges, charts, arcs, indicators, custom vector-like widgets remain software rendered

### 4.4 Mask Tasks

- Rectangle mask task
- Bitmap mask task

Impact:

- Mask-based clipping and alpha shaping are not accelerated by this backend

### 4.5 Vector and 3D Tasks

- Vector graphic tasks
- 3D texture tasks

Impact:

- No GE participation in these advanced rendering paths

## 5. Operations That Exist in GE Path but Are Rejected and Fall Back to Software

This section covers cases where the task type is nominally supported by GE, but the specific descriptor or format is rejected.

### 5.1 Fill Rejections

The following fill operations do not use GE:

- Rounded fill: `radius != 0`
- Gradient fill: `grad.dir != LV_GRAD_DIR_NONE`

Practical meaning:

- Rounded rectangle background fill is not hardware accelerated
- Gradient backgrounds are not hardware accelerated

### 5.2 Image Descriptor Rejections

The following image descriptor features are rejected:

- Blend mode other than `LV_BLEND_MODE_NORMAL`
- `bitmap_mask_src != NULL`
- `clip_radius != 0`
- `skew_x != 0`
- `skew_y != 0`
- `recolor_opa > 0`
- Rotation combined with scaling
- Tile combined with rotation
- Tile combined with scaling

Practical meaning:

- Recolor images are not accelerated
- Rounded-corner clipped images are not accelerated
- Skewed images are not accelerated
- Complex transformed images are not accelerated

### 5.3 Image Source Type Rejections

Normal image acceleration only accepts:

- `LV_IMAGE_SRC_VARIABLE`

Therefore these do not use GE in this backend:

- `LV_IMAGE_SRC_FILE`
- Other non-variable source types

Practical meaning:

- File-backed images may decode correctly in LVGL but still miss this GE path

### 5.4 Source and Destination Format Rejections

The following cases are rejected from GE:

- Destination using `LV_COLOR_FORMAT_ARGB8888_PREMULTIPLIED`
- Source image using `LV_COLOR_FORMAT_ARGB8888_PREMULTIPLIED`
- Source layer using `LV_COLOR_FORMAT_ARGB8888_PREMULTIPLIED`
- Source image color format beyond `LV_COLOR_FORMAT_PROPRIETARY_START`
- Any unsupported source format outside the explicit allowlist

Practical meaning:

- Premultiplied-alpha pipelines are not integrated into this backend
- Proprietary or custom LVGL color formats are not integrated

### 5.5 RGB565A8 Special-Case Limitations

`LV_COLOR_FORMAT_RGB565A8` has dedicated handling, but only for a narrow subset.

Rejected cases:

- Rotation
- Scaling
- Recolor
- Colorkey

Practical meaning:

- RGB565A8 images are accelerated only in 1:1 masked blit form

### 5.6 Layer-Specific Rejections

The following layer operations do not use GE:

- Layer source buffer is `NULL`
- Source layer uses premultiplied alpha
- Layer tile draw

Practical meaning:

- Not all off-screen layer compositions benefit from GE

### 5.7 Runtime Fallback Cases

Even for otherwise accepted tasks, software fallback still happens if:

- Decoded image buffer is `NULL`
- Decoded source format is unsupported
- Pixel size cannot be derived
- Physical address check fails
- GE blit/fill path returns failure

Practical meaning:

- Actual runtime acceleration rate can be lower than descriptor-level support suggests

## 6. What Common UI Features Are Only Partially Accelerated

### 6.1 Rectangle Widgets

Partially accelerated:

- Flat solid rectangle background

Not accelerated:

- Rounded corners
- Gradient background
- Border
- Outline
- Shadow

Result:

- Typical styled button/card/panel rendering is only partially accelerated

### 6.2 Image Widgets

Accelerated subset:

- Plain image draw
- Opaque or alpha image blend
- Tile without transform
- Rotation-only
- Scale-only

Not accelerated:

- Recolor image
- Clip-radius image
- Skew image
- Rotation + scale combination
- File-source-only path in this backend
- Some premultiplied-alpha cases

### 6.3 Text Widgets

Not accelerated:

- Labels
- Glyphs
- Symbol fonts

Result:

- Text remains a major CPU rendering path

### 6.4 Complex Widgets

Mostly not accelerated or only partially accelerated:

- Chart
- Arc-based widgets
- Meter/gauge visuals
- Shadow-heavy cards
- Mask-based widgets
- Vector graphic scenes

## 7. Capability Assessment of Current GE Backend

### 7.1 What the Backend Is Good At

- Memory-to-memory color blit
- Alpha blend for supported packed pixel formats
- Plain fill rectangle
- Some image transform cases
- Some layer composition cases
- RGB565A8 masked image copy in a limited form

### 7.2 What the Backend Is Not Yet Covering

- Text rendering
- Primitive geometry
- Rectangle decoration effects
- Rounded and gradient fill
- General mask acceleration
- File-image-oriented fast path integration
- Premultiplied-alpha pipeline support
- More complete transform combinations

### 7.3 Overall Position

Current GE integration is best described as:

- A partial blit/fill acceleration backend
- Not yet a broad LVGL draw-coverage backend

It improves selected image and flat-fill workloads, but does not yet offload many visually important LVGL operations.

## 8. Recommended Priority for Closing Gaps

Suggested implementation priority based on likely UI value:

### Priority 1

- `LABEL` / `LETTER` acceleration or dedicated glyph blend path
- `BORDER` acceleration
- Rounded `FILL` acceleration

Reason:

- Text and rounded bordered rectangles dominate many real UI screens

### Priority 2

- `BOX_SHADOW` acceleration
- Gradient `FILL` acceleration
- Image recolor support
- `clip_radius` image support

Reason:

- These features strongly affect modern styled UI cost

### Priority 3

- `LINE`
- `ARC`
- `TRIANGLE`
- Mask acceleration

Reason:

- Important for gauges, charts, and custom widgets

### Priority 4

- File image fast path integration
- Premultiplied-alpha compatibility
- Combined rotation + scaling path
- Proprietary format integration if needed by product

Reason:

- Improves completeness and compatibility of the backend

## 9. Short Summary for Management / Review

The current GE backend already supports:

- Flat rectangle fill
- Basic image blit and blend
- Limited image transform
- Limited layer composition
- Limited RGB565A8 masked image copy

The current GE backend does not yet support:

- Text rendering
- Border, outline, box shadow
- Rounded fill
- Gradient fill
- Line, arc, triangle
- Rectangle/bitmap mask tasks
- Vector and 3D tasks
- Image recolor, skew, clip-radius, rotation+scale combination
- General file-image acceleration path
- Premultiplied-alpha path

In practical UI terms, this means:

- Image-heavy flat scenes can benefit from GE
- Text-heavy, style-heavy, rounded, shadowed, or chart-like scenes still depend heavily on software rendering

