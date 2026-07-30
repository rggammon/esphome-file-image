#pragma once

#include "esphome/components/runtime_image/runtime_image.h"
#include "esphome/core/automation.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"

#include <cstdio>
#include <memory>
#include <string>

namespace esphome::file_image {

/**
 * @brief Load an image from a file on a mounted filesystem (e.g. an SD card),
 * decode it, and store it in a buffer so it can be displayed like any other
 * `image::Image` (for example as an LVGL image `src`).
 *
 * The path is a plain VFS path such as `/sdcard/img/sanctuary.jpg`. This
 * component does not mount anything itself; pair it with a filesystem
 * component (for example the external `sd_mmc_card`) that mounts the card.
 *
 * If the path points to a directory, the component cycles through the files
 * in that directory on each `update()`, which makes a simple photo-frame
 * slideshow possible without any extra glue.
 */
class FileImage : public PollingComponent, public runtime_image::RuntimeImage {
 public:
  /**
   * @brief Construct a new FileImage object.
   *
   * @param path Path to the image file (or directory) on a mounted filesystem.
   * @param width Desired width of the target image area (0 for auto).
   * @param height Desired height of the target image area (0 for auto).
   * @param format Format that the image is encoded in (@see runtime_image::ImageFormat).
   * @param type The pixel format for the decoded image.
   * @param transparency The transparency type for the image.
   * @param placeholder Optional placeholder image to show while loading.
   * @param buffer_size Size of the chunk buffer used while reading the file.
   * @param is_big_endian Whether the image is stored in big-endian format.
   */
  FileImage(const std::string &path, int width, int height, runtime_image::ImageFormat format, image::ImageType type,
            image::Transparency transparency, image::Image *placeholder, uint32_t buffer_size,
            bool is_big_endian = false);
  ~FileImage();

  void setup() override;
  void update() override;
  void loop() override;
  void dump_config() override;

  /** Set the path to load the image from. Takes effect on the next `update()`. */
  void set_path(const std::string &path) { this->path_ = path; }
  const std::string &get_path() const { return this->path_; }

  /** Release the decoded image buffer. The image must be reloaded to be displayed again. */
  void release();

  template<typename F> void add_on_load_finished_callback(F &&callback) {
    this->load_finished_callback_.add(std::forward<F>(callback));
  }
  template<typename F> void add_on_error_callback(F &&callback) {
    this->load_error_callback_.add(std::forward<F>(callback));
  }

 protected:
  /** Abort any in-progress decode and close the file handle. */
  void close_file_();
  /** Resolve the path to an actual file, cycling through a directory if needed. */
  std::string resolve_file_();
  /** Pick the next file in a directory (sorted, wrapping). Empty string on failure. */
  std::string next_file_in_dir_(const std::string &dir);

  CallbackManager<void()> load_finished_callback_{};
  CallbackManager<void()> load_error_callback_{};

  std::string path_;
  FILE *file_{nullptr};

  RAMAllocator<uint8_t> allocator_{};
  uint8_t *read_buffer_{nullptr};
  /** Number of bytes currently allocated in read_buffer_. */
  size_t read_buffer_size_{0};
  /** Configured (initial) chunk buffer size. */
  size_t read_buffer_initial_size_;
  /** Number of valid unread bytes held at the front of read_buffer_. */
  size_t unread_{0};

  /** Index into a directory listing for slideshow cycling. */
  size_t dir_index_{0};

  bool pending_initial_load_{false};
  uint32_t start_time_{0};
};

template<typename... Ts> class FileImageSetPathAction final : public Action<Ts...> {
 public:
  FileImageSetPathAction(FileImage *parent) : parent_(parent) {}
  TEMPLATABLE_VALUE(std::string, path)
  TEMPLATABLE_VALUE(bool, update)
  void play(const Ts &...x) override {
    this->parent_->set_path(this->path_.value(x...));
    if (this->update_.value(x...)) {
      this->parent_->update();
    }
  }

 protected:
  FileImage *parent_;
};

template<typename... Ts> class FileImageReleaseAction final : public Action<Ts...> {
 public:
  FileImageReleaseAction(FileImage *parent) : parent_(parent) {}
  void play(const Ts &...x) override { this->parent_->release(); }

 protected:
  FileImage *parent_;
};

}  // namespace esphome::file_image
