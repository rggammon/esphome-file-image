# ESPHome `file_image` component

An [ESPHome](https://esphome.io) external component that decodes an image **from a
mounted filesystem** (for example a microSD card) into an `image::Image` that can be
drawn on a display or shown in an LVGL `image` widget.

It builds on ESPHome's built-in `runtime_image` decoders, so it supports the same
formats (JPEG, PNG, BMP) and reads the file incrementally so large images can be
streamed from slow storage without blocking the main loop.

## Features

- Load a **single image** from a file path, or run a **slideshow** by pointing at a
  directory (files are cycled in sorted order on each `update_interval`).
- Decodes JPEG / PNG / BMP via the standard `runtime_image` decoders.
- Reads the file in bounded chunks per loop iteration, so a multi-megabyte JPEG on a
  slow SD card does not stall other components or trip the task watchdog.
- Large buffers are allocated from PSRAM when available.
- `on_load_finished` / `on_error` automations, plus `set_path` / `release` actions.

## Installation

Reference the component from your ESPHome configuration:

```yaml
external_components:
  - source: github://rggammon/esphome-file-image@main
    components: [file_image]
```

You also need a component that mounts a filesystem (so `fopen()` works), such as an
SD-card component that mounts at `/sdcard`. On ESP-IDF you must re-enable the `fatfs`
built-in component and VFS directory support, which ESPHome strips by default:

```yaml
esp32:
  framework:
    type: esp-idf
    advanced:
      include_builtin_idf_components: ["fatfs"]
      disable_vfs_support_dir: false
```

## Configuration

```yaml
# A single static image loaded from the SD card at boot.
file_image:
  - id: sanctuary
    path: /sdcard/img/sanctuary.jpg
    format: JPEG
    type: RGB565
    resize: 360x360

  # A photo-frame slideshow: point at a directory and cycle every 15s.
  - id: slideshow
    path: /sdcard/photos
    format: JPEG
    type: RGB565
    resize: 360x360
    update_interval: 15s
    on_load_finished:
      - logger.log: "Slideshow advanced"
    on_error:
      - logger.log: "Slideshow image failed to load"
```

### Options

| Option             | Required | Description                                                                                   |
| ------------------ | -------- | --------------------------------------------------------------------------------------------- |
| `id`               | yes      | The ID this image is referenced by.                                                           |
| `path`             | yes      | Path to an image file, or a directory to run as a slideshow.                                  |
| `format`           | yes      | `JPEG` (`JPG`), `PNG`, or `BMP`.                                                               |
| `type`             | yes      | Target image type, e.g. `RGB565`, `RGB`, `GRAYSCALE`, `BINARY`.                               |
| `resize`           | no       | `WIDTHxHEIGHT` to scale the decoded image, preserving aspect ratio.                           |
| `byte_order`       | no       | `BIG_ENDIAN` or `LITTLE_ENDIAN` (for `RGB565`). Toggle if colors look swapped.                |
| `transparency`     | no       | `OPAQUE` (default), `CHROMA_KEY`, or `ALPHA_CHANNEL`.                                          |
| `placeholder`      | no       | ID of another image to draw while no image is loaded.                                         |
| `buffer_size`      | no       | Read-chunk size in bytes (256–65536, default 8192). JPEGs are fully buffered before decoding. |
| `update_interval`  | no       | How often to (re)load. Default `never`; a directory `path` advances the slideshow.            |
| `on_load_finished` | no       | Automation run after an image successfully decodes.                                           |
| `on_error`         | no       | Automation run when a file cannot be opened or decoded.                                       |

## Actions

### `file_image.set_path`

Change the source path and (by default) immediately reload.

```yaml
- file_image.set_path:
    id: sanctuary
    path: /sdcard/img/other.jpg
    update: true
```

### `file_image.release`

Free the decoded image buffer.

```yaml
- file_image.release: sanctuary
```

## Examples

- [`esp-vocat-test.yaml`](esp-vocat-test.yaml) — minimal, secrets-free repro that
  decodes an SD-card JPEG (no display), for flashing and reading the decode over
  USB serial.
- [`esp-vocat-lvgl.yaml`](esp-vocat-lvgl.yaml) — shows the decoded photo in a
  **circular LVGL image widget** with a ring around it, on a round display.

### Displaying in LVGL

Point an LVGL `image` widget at the `file_image` id, and refresh it from
`on_load_finished` (the widget's buffer is empty until the decode completes).
Use `radius` + `clip_corner` to crop a square photo to a circle:

```yaml
file_image:
  - id: sd_photo
    path: /sdcard/photo.jpg
    format: JPEG
    type: RGB565
    resize: 300x300
    on_load_finished:
      - lvgl.image.update:
          id: photo_img
          src: sd_photo

lvgl:
  pages:
    - id: photo_page
      widgets:
        - image:
            id: photo_img
            align: CENTER
            src: sd_photo
            radius: 150
            clip_corner: true
```

## License

MIT — see [LICENSE](LICENSE).
